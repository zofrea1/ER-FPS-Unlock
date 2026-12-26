// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "product.h"
#include "overlay12.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>

#include <cstdio>
#include <cstring>
#include <vector>

#include "shaders/overlay12_ps.h"
#include "shaders/overlay12_vs.h"

namespace overlay12 {
namespace {

template <class T>
void release(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

// The frames that may be in the graphics card's hands at once. The game keeps two or three; a slot is waited for (a
// moment) only when all are out.
constexpr int kFrames = 8;
constexpr DWORD kWaitMs = 50;
constexpr ULONGLONG kRetryMs = 10000;

struct Frame {
    ID3D12CommandAllocator* alloc = nullptr;
    ID3D12Resource* upload = nullptr;  // the pictures' new pixels on their way to the textures; grows
    UINT64 upload_size = 0;
    UINT64 fence = 0;  // reached: the card is done with this frame
};

struct Tex {
    ID3D12Resource* res = nullptr;
    int w = 0, h = 0;
    unsigned version = 0;
    const uint32_t* bits = nullptr;
    bool filled = false;  // has been a copy's target, so its state is "pixel shader resource"
};

struct Pso {
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    ID3D12PipelineState* pso = nullptr;
};

struct Dying {
    IUnknown* what;
    UINT64 fence;
};

struct State {
    ID3D12Device* dev = nullptr;  // held by us: another device can never have the same address while this stands
    ID3D12CommandQueue* queue = nullptr;  // only compared
    ID3D12RootSignature* root = nullptr;
    ID3D12GraphicsCommandList* list = nullptr;
    ID3D12Fence* fence = nullptr;
    HANDLE event = nullptr;
    UINT64 value = 0;  // the last one signalled
    ID3D12DescriptorHeap* srv = nullptr;  // kFrames * kSlots: a frame's own part is written only when the card is done with it
    ID3D12DescriptorHeap* rtv = nullptr;
    UINT srv_step = 0;
    Frame frames[kFrames];
    int next = 0;
    Tex tex[kSlots];
    Pso psos[3];
    std::vector<Dying> dying;
};
State g;

char g_error[200] = "";
const void* g_failed_on = nullptr;  // the queue it failed on (compared, never used)
ULONGLONG g_failed_at = 0;

bool fail(const char* what, HRESULT hr) {
    const HRESULT gone = g.dev ? g.dev->GetDeviceRemovedReason() : S_OK;
    if (gone != S_OK) {
        std::snprintf(g_error, sizeof(g_error), "%s: 0x%08lX, device removed: 0x%08lX", what, static_cast<unsigned long>(hr),
                      static_cast<unsigned long>(gone));
    } else {
        std::snprintf(g_error, sizeof(g_error), "%s: 0x%08lX", what, static_cast<unsigned long>(hr));
    }
    return false;
}

// True when the card has reached VALUE (a removed device has reached every value).
bool wait(UINT64 value, DWORD ms) {
    if (g.fence->GetCompletedValue() >= value) return true;
    if (FAILED(g.fence->SetEventOnCompletion(value, g.event))) return false;
    WaitForSingleObject(g.event, ms);
    return g.fence->GetCompletedValue() >= value;
}

void later(IUnknown* what) {
    if (what) g.dying.push_back({what, g.value});
}

void bury() {
    const UINT64 done = g.fence->GetCompletedValue();
    size_t keep = 0;
    for (const Dying& d : g.dying) {
        if (d.fence <= done) {
            d.what->Release();
        } else {
            g.dying[keep++] = d;
        }
    }
    g.dying.resize(keep);
}

bool make(ID3D12CommandQueue* queue) {
    if (g.list && g.queue == queue) return true;
    drop();
    HRESULT hr = queue->GetDevice(IID_PPV_ARGS(&g.dev));
    if (FAILED(hr)) return fail("the queue's GetDevice", hr);
    ID3D12Device* const dev = g.dev;
    // The root signature lies in the vertex shader (overlay12.hlsl).
    hr = dev->CreateRootSignature(0, kOverlay12Vs, sizeof(kOverlay12Vs), IID_PPV_ARGS(&g.root));
    if (FAILED(hr)) return fail("CreateRootSignature", hr);
    for (Frame& f : g.frames) {
        hr = dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&f.alloc));
        if (FAILED(hr)) return fail("CreateCommandAllocator", hr);
    }
    hr = dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g.fence));
    if (FAILED(hr)) return fail("CreateFence", hr);
    g.event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!g.event) return fail("CreateEvent", HRESULT_FROM_WIN32(GetLastError()));
    D3D12_DESCRIPTOR_HEAP_DESC hd{};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    hd.NumDescriptors = kFrames * kSlots;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    hr = dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g.srv));
    if (FAILED(hr)) return fail("CreateDescriptorHeap (textures)", hr);
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    hd.NumDescriptors = 1;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    hr = dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g.rtv));
    if (FAILED(hr)) return fail("CreateDescriptorHeap (target)", hr);
    g.srv_step = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    ID3D12GraphicsCommandList* list = nullptr;
    hr = dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, g.frames[0].alloc, nullptr, IID_PPV_ARGS(&list));
    if (FAILED(hr)) return fail("CreateCommandList", hr);
    list->Close();
    list->SetName(PRODUCT_NAME_W L" overlay");
    g.list = list;
    g.queue = queue;
    return true;
}

// The back buffer's format as a render target. A flip-model swap chain is never sRGB itself.
DXGI_FORMAT view_format(DXGI_FORMAT f) {
    switch (f) {
        case DXGI_FORMAT_R8G8B8A8_TYPELESS:
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return DXGI_FORMAT_R8G8B8A8_UNORM;
        case DXGI_FORMAT_B8G8R8A8_TYPELESS:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return DXGI_FORMAT_B8G8R8A8_UNORM;
        case DXGI_FORMAT_R10G10B10A2_TYPELESS: return DXGI_FORMAT_R10G10B10A2_UNORM;
        case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
        default: return f;
    }
}

ID3D12PipelineState* pipeline(DXGI_FORMAT format) {
    Pso* place = nullptr;
    for (Pso& p : g.psos) {
        if (p.pso && p.format == format) return p.pso;
        if (!p.pso && !place) place = &p;
    }
    if (!place) {
        place = &g.psos[0];
        later(place->pso);
        place->pso = nullptr;
    }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.pRootSignature = g.root;
    d.VS = {kOverlay12Vs, sizeof(kOverlay12Vs)};
    d.PS = {kOverlay12Ps, sizeof(kOverlay12Ps)};
    D3D12_RENDER_TARGET_BLEND_DESC& b = d.BlendState.RenderTarget[0];
    b.BlendEnable = TRUE;
    b.SrcBlend = D3D12_BLEND_SRC_ALPHA;
    b.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    b.BlendOp = D3D12_BLEND_OP_ADD;
    b.SrcBlendAlpha = D3D12_BLEND_ONE;
    b.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    b.LogicOp = D3D12_LOGIC_OP_NOOP;
    b.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    d.SampleMask = 0xFFFFFFFF;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.RasterizerState.DepthClipEnable = TRUE;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1;
    d.RTVFormats[0] = format;
    d.SampleDesc.Count = 1;
    const HRESULT hr = g.dev->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&place->pso));
    if (FAILED(hr)) {
        place->pso = nullptr;
        fail("CreateGraphicsPipelineState", hr);
        return nullptr;
    }
    place->format = format;
    return place->pso;
}

ID3D12Resource* buffer(D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state, UINT64 size, HRESULT* hr) {
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = heap;
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rd.Width = size;
    rd.Height = 1;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.SampleDesc.Count = 1;
    rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ID3D12Resource* res = nullptr;
    *hr = g.dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, state, nullptr, IID_PPV_ARGS(&res));
    return SUCCEEDED(*hr) ? res : nullptr;
}

void barrier(ID3D12Resource* res, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = res;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = from;
    b.Transition.StateAfter = to;
    g.list->ResourceBarrier(1, &b);
}

UINT64 row_pitch(int w) {
    return (static_cast<UINT64>(w) * 4 + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) &
           ~static_cast<UINT64>(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1);
}
UINT64 upload_bytes(const SettingsPageImage& img) {
    const UINT64 n = row_pitch(img.w) * static_cast<UINT64>(img.h), a = D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT;
    return (n + a - 1) & ~(a - 1);
}

bool usable(const Picture& p) {
    return p.img && p.img->bits && p.img->w > 0 && p.img->h > 0 && p.img->w <= 16384 && p.img->h <= 16384 && p.slot >= 0 &&
           p.slot < kSlots;
}
bool stale(const Picture& p) {
    const Tex& t = g.tex[p.slot];
    return !t.res || !t.filled || t.w != p.img->w || t.h != p.img->h || t.version != p.img->version || t.bits != p.img->bits;
}

// The slot's texture made to fit, and its new pixels on their way (into the frame's upload buffer at OFFSET, mapped at MAP).
bool fill(const Frame& f, const Picture& p, uint8_t* map, UINT64 offset) {
    Tex& t = g.tex[p.slot];
    if (t.res && (t.w != p.img->w || t.h != p.img->h)) {
        later(t.res);
        t = Tex{};
    }
    if (!t.res) {
        D3D12_HEAP_PROPERTIES hp{};
        hp.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC rd{};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        rd.Width = static_cast<UINT64>(p.img->w);
        rd.Height = static_cast<UINT>(p.img->h);
        rd.DepthOrArraySize = 1;
        rd.MipLevels = 1;
        rd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        rd.SampleDesc.Count = 1;
        const HRESULT hr = g.dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                          IID_PPV_ARGS(&t.res));
        if (FAILED(hr)) {
            t.res = nullptr;
            return fail("CreateCommittedResource (texture)", hr);
        }
        t.w = p.img->w;
        t.h = p.img->h;
    } else {
        barrier(t.res, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    }
    const UINT64 pitch = row_pitch(p.img->w);
    for (int y = 0; y < p.img->h; ++y) {
        std::memcpy(map + offset + pitch * static_cast<UINT64>(y), p.img->bits + static_cast<size_t>(y) * p.img->w,
                    static_cast<size_t>(p.img->w) * 4);
    }
    D3D12_TEXTURE_COPY_LOCATION to{}, from{};
    to.pResource = t.res;
    to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    from.pResource = f.upload;
    from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    from.PlacedFootprint.Offset = offset;
    from.PlacedFootprint.Footprint = {DXGI_FORMAT_B8G8R8A8_UNORM, static_cast<UINT>(p.img->w), static_cast<UINT>(p.img->h), 1,
                                      static_cast<UINT>(pitch)};
    g.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    barrier(t.res, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    t.version = p.img->version;
    t.bits = p.img->bits;
    t.filled = true;
    return true;
}

bool fill_all(Frame& f, const Picture* list, int count) {
    UINT64 need = 0;
    for (int i = 0; i < count; ++i) {
        if (usable(list[i]) && stale(list[i])) need += upload_bytes(*list[i].img);
    }
    if (!need) return true;
    if (f.upload_size < need) {
        release(f.upload);  // the card is done with this frame's
        f.upload_size = 0;
        const UINT64 size = need + need / 4;
        HRESULT hr = S_OK;
        f.upload = buffer(D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, size, &hr);
        if (!f.upload) return fail("CreateCommittedResource (upload)", hr);
        f.upload_size = size;
    }
    void* map = nullptr;
    const D3D12_RANGE none{0, 0};
    const HRESULT hr = f.upload->Map(0, &none, &map);
    if (FAILED(hr) || !map) return fail("Map (upload)", hr);
    bool ok = true;
    UINT64 offset = 0;
    for (int i = 0; ok && i < count; ++i) {
        // (Two pictures of one slot in a frame: the later one's pixels would be in both. No caller does that.)
        if (!usable(list[i]) || !stale(list[i])) continue;
        const UINT64 bytes = upload_bytes(*list[i].img);
        if (offset + bytes > f.upload_size) break;
        ok = fill(f, list[i], static_cast<uint8_t*>(map), offset);
        offset += bytes;
    }
    f.upload->Unmap(0, nullptr);
    return ok;
}

void draw(int at, const Picture* list, int count, ID3D12PipelineState* pso, int W, int H, bool hdr, float white) {
    ID3D12GraphicsCommandList* const c = g.list;
    const D3D12_CPU_DESCRIPTOR_HANDLE rtv = g.rtv->GetCPUDescriptorHandleForHeapStart();
    c->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    c->SetGraphicsRootSignature(g.root);
    c->SetPipelineState(pso);
    c->SetDescriptorHeaps(1, &g.srv);
    c->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    const D3D12_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(W), static_cast<float>(H), 0.0f, 1.0f};
    const D3D12_RECT all{0, 0, W, H};
    c->RSSetViewports(1, &vp);
    c->RSSetScissorRects(1, &all);
    for (int i = 0; i < count; ++i) {
        const Picture& p = list[i];
        if (!usable(p) || !g.tex[p.slot].filled) continue;
        const UINT n = static_cast<UINT>(at * kSlots + p.slot) * g.srv_step;
        D3D12_CPU_DESCRIPTOR_HANDLE cpu = g.srv->GetCPUDescriptorHandleForHeapStart();
        D3D12_GPU_DESCRIPTOR_HANDLE gpu = g.srv->GetGPUDescriptorHandleForHeapStart();
        cpu.ptr += n;
        gpu.ptr += n;
        g.dev->CreateShaderResourceView(g.tex[p.slot].res, nullptr, cpu);
        const float constants[8] = {p.x * 2.0f / W - 1.0f,
                                    1.0f - p.y * 2.0f / H,
                                    (p.x + p.img->w) * 2.0f / W - 1.0f,
                                    1.0f - (p.y + p.img->h) * 2.0f / H,
                                    hdr ? 1.0f : 0.0f,
                                    white,
                                    0.0f,
                                    0.0f};
        c->SetGraphicsRoot32BitConstants(0, 8, constants, 0);
        c->SetGraphicsRootDescriptorTable(1, gpu);
        c->DrawInstanced(4, 1, 0, 0);
    }
}

bool write_bmp(const wchar_t* file, const uint8_t* px, UINT pitch, int w, int h, DXGI_FORMAT f) {
    FILE* out = _wfopen(file, L"wb");
    if (!out) return false;
    BITMAPFILEHEADER fh{};
    BITMAPINFOHEADER ih{};
    ih.biSize = sizeof(ih);
    ih.biWidth = w;
    ih.biHeight = -h;
    ih.biPlanes = 1;
    ih.biBitCount = 32;
    ih.biCompression = BI_RGB;
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(fh) + sizeof(ih);
    fh.bfSize = fh.bfOffBits + static_cast<DWORD>(w) * static_cast<DWORD>(h) * 4;
    std::fwrite(&fh, sizeof(fh), 1, out);
    std::fwrite(&ih, sizeof(ih), 1, out);
    std::vector<uint32_t> line(static_cast<size_t>(w));
    for (int y = 0; y < h; ++y) {
        const auto* src = reinterpret_cast<const uint32_t*>(px + static_cast<size_t>(y) * pitch);
        for (int x = 0; x < w; ++x) {
            const uint32_t p = src[x];
            if (f == DXGI_FORMAT_B8G8R8A8_UNORM) {
                line[static_cast<size_t>(x)] = p;
            } else if (f == DXGI_FORMAT_R8G8B8A8_UNORM) {
                line[static_cast<size_t>(x)] = (p & 0xFF00FF00u) | ((p & 0xFF) << 16) | ((p >> 16) & 0xFF);
            } else {  // R10G10B10A2 (HDR: the PQ values as they are, so the picture looks pale)
                const uint32_t r = (p >> 2) & 0xFF, gr = (p >> 12) & 0xFF, b = (p >> 22) & 0xFF;
                line[static_cast<size_t>(x)] = 0xFF000000u | (r << 16) | (gr << 8) | b;
            }
        }
        std::fwrite(line.data(), 4, line.size(), out);
    }
    return std::fclose(out) == 0;
}

struct Shot {
    ID3D12Resource* buf = nullptr;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT at{};
    UINT64 size = 0;
};

// The back buffer (state: copy source) into a buffer the processor can read.
bool take(ID3D12Resource* bb, const D3D12_RESOURCE_DESC& bd, Shot* s) {
    g.dev->GetCopyableFootprints(&bd, 0, 1, 0, &s->at, nullptr, nullptr, &s->size);
    HRESULT hr = S_OK;
    s->buf = buffer(D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, s->size, &hr);
    if (!s->buf) return fail("CreateCommittedResource (shot)", hr);
    D3D12_TEXTURE_COPY_LOCATION to{}, from{};
    to.pResource = s->buf;
    to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    to.PlacedFootprint = s->at;
    from.pResource = bb;
    from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    g.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    return true;
}

bool save(const Shot& s, const wchar_t* file, DXGI_FORMAT format, int w, int h) {
    void* map = nullptr;
    const D3D12_RANGE all{0, static_cast<SIZE_T>(s.size)};
    if (FAILED(s.buf->Map(0, &all, &map)) || !map) return false;
    const bool ok = write_bmp(file, static_cast<const uint8_t*>(map) + s.at.Offset, s.at.Footprint.RowPitch, w, h, format);
    const D3D12_RANGE none{0, 0};
    s.buf->Unmap(0, &none);
    return ok;
}

bool run(ID3D12Resource* bb, ID3D12CommandQueue* queue, bool hdr, float white, const Picture* list, int count,
         const wchar_t* shot, bool* shot_written, bool* skipped) {
    if (!make(queue)) return false;
    bury();
    Frame& f = g.frames[g.next];
    if (!wait(f.fence, kWaitMs)) {
        *skipped = true;
        return true;
    }
    const int at = g.next;
    const D3D12_RESOURCE_DESC bd = bb->GetDesc();
    const DXGI_FORMAT format = view_format(bd.Format);
    ID3D12PipelineState* const pso = count > 0 ? pipeline(format) : nullptr;
    if (count > 0 && !pso) return false;
    HRESULT hr = f.alloc->Reset();
    if (FAILED(hr)) return fail("the allocator's Reset", hr);
    hr = g.list->Reset(f.alloc, nullptr);
    if (FAILED(hr)) return fail("the list's Reset", hr);
    Shot s;
    bool ok = fill_all(f, list, count);
    if (ok) {
        D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_PRESENT;
        if (count > 0) {
            barrier(bb, state, D3D12_RESOURCE_STATE_RENDER_TARGET);
            state = D3D12_RESOURCE_STATE_RENDER_TARGET;
            D3D12_RENDER_TARGET_VIEW_DESC vd{};
            vd.Format = format;
            vd.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
            g.dev->CreateRenderTargetView(bb, &vd, g.rtv->GetCPUDescriptorHandleForHeapStart());
            draw(at, list, count, pso, static_cast<int>(bd.Width), static_cast<int>(bd.Height), hdr, white);
        }
        if (shot) {
            barrier(bb, state, D3D12_RESOURCE_STATE_COPY_SOURCE);
            state = D3D12_RESOURCE_STATE_COPY_SOURCE;
            ok = take(bb, bd, &s);
        }
        barrier(bb, state, D3D12_RESOURCE_STATE_PRESENT);
    }
    hr = g.list->Close();
    if (FAILED(hr)) ok = fail("the list's Close", hr);
    if (!ok) {
        release(s.buf);
        return false;  // nothing has gone to the queue: the frame is the game's alone
    }
    ID3D12CommandList* const lists[1] = {g.list};
    queue->ExecuteCommandLists(1, lists);
    hr = queue->Signal(g.fence, g.value + 1);
    if (FAILED(hr)) {
        later(s.buf);  // (a removed device: every value counts as reached)
        return fail("Signal", hr);
    }
    f.fence = ++g.value;
    g.next = (g.next + 1) % kFrames;
    if (s.buf) {
        const bool simple = format == DXGI_FORMAT_R8G8B8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM ||
                            format == DXGI_FORMAT_R10G10B10A2_UNORM;
        const bool there = wait(f.fence, 5000);
        const bool saved = there && simple && save(s, shot, format, static_cast<int>(bd.Width), static_cast<int>(bd.Height));
        if (shot_written) *shot_written = saved;
        if (there) {
            release(s.buf);
        } else {
            later(s.buf);
        }
    }
    return true;
}

}  // namespace

const char* error() { return g_error; }

void drop() {
    // A card that still works on ours (it hangs, or the wait failed): its objects are left where they are, never freed
    // under it. A removed device has reached every value.
    if (g.fence && g.event && g.value && !wait(g.value, 1000)) {
        g = State{};
        return;
    }
    for (const Dying& d : g.dying) d.what->Release();
    for (Tex& t : g.tex) release(t.res);
    for (Pso& p : g.psos) release(p.pso);
    for (Frame& f : g.frames) {
        release(f.upload);
        release(f.alloc);
    }
    release(g.list);
    release(g.rtv);
    release(g.srv);
    release(g.fence);
    release(g.root);
    if (g.event) CloseHandle(g.event);
    release(g.dev);
    g = State{};
}

Result frame(IDXGISwapChain* swap_chain, ID3D12CommandQueue* queue, bool hdr, float white, const Picture* list, int count,
             const wchar_t* shot, bool* shot_written) {
    if (shot_written) *shot_written = false;
    if (shot && !*shot) shot = nullptr;
    if (!swap_chain || !queue || (count <= 0 && !shot)) return Result::kNothing;
    if (count > kPictures) count = kPictures;
    if (g_failed_on == queue && GetTickCount64() - g_failed_at < kRetryMs) return Result::kFailed;
    g_failed_on = nullptr;
    HRESULT hr = S_OK;
    IDXGISwapChain3* sc3 = nullptr;
    ID3D12Resource* bb = nullptr;
    bool ok = false, skipped = false;
    if (FAILED(hr = swap_chain->QueryInterface(IID_PPV_ARGS(&sc3)))) {
        fail("QueryInterface (IDXGISwapChain3)", hr);
    } else if (FAILED(hr = sc3->GetBuffer(sc3->GetCurrentBackBufferIndex(), IID_PPV_ARGS(&bb)))) {
        fail("GetBuffer", hr);
    } else {
        ok = run(bb, queue, hdr, white, list, count, shot, shot_written, &skipped);
    }
    release(bb);
    release(sc3);
    if (ok) return skipped ? Result::kSkipped : Result::kDone;
    drop();
    g_failed_on = queue;
    g_failed_at = GetTickCount64();
    return Result::kFailed;
}

}  // namespace overlay12
