// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
//
// Elden Ring: the interface of the FPS Unlock's overlay (fps-unlock/src/dsr/overlay.h, unchanged) over Direct3D 12. The
// drawing itself is overlay12.cpp's; here are the hook and what is read from the game.
//
// The hook is on the game's own present function (addr::kPresent), not on DXGI's: when it is entered, every command list of
// the frame is on the queue, and the queue is known (addr::kDirectQueue), which DXGI would not tell. RivaTuner's and Steam's
// overlays hook DXGI's Present, which that function calls afterwards: they draw over ours and are not touched.
#include "overlay.h"

#include "addr.h"
#include "extension.h"
#include "fpsu_buildcfg.h"
#include "framerate.h"
#include "hdr.h"
#include "log.h"
#include "overlay12.h"
#include "remote.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dxgi.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

namespace {

// The game's direct queue object at addr::kDirectQueue.
struct GameQueue {
    void* allocator;
    ID3D12CommandQueue* queue;
};

// The pictures' white in HDR, in nits: ITU-R BT.2408's for a picture of the ordinary range.
constexpr float kHdrWhite = 203.0f;

// Seven arguments go in; the function reads the first six (the last of them the fence's value). All are handed on.
using PresentFn = uint64_t (*)(GameSwapChain*, void*, uint32_t, uint64_t, uint64_t, uint64_t, uint64_t);
PresentFn g_present = nullptr;
bool g_tried = false;
std::string g_why;  // overlay_early runs before the log is open

std::atomic<void (*)(int, int)> g_frame{nullptr};
overlay12::Picture g_list[overlay12::kPictures];
int g_count = 0;
IDXGISwapChain* g_seen = nullptr;  // only compared
bool g_off = false;
overlay12::Result g_last = overlay12::Result::kNothing;

// ---------------------------------------------------------------- diagnostics: a frame into a BMP, presents a second
std::mutex g_shot_lock;
std::wstring g_shot_file;
std::atomic<bool> g_shot_pending{false};
LARGE_INTEGER g_rate_t0{};
int g_rate_n = 0;
std::atomic<double> g_rate{0.0};

void count_present() {
    LARGE_INTEGER now{}, freq{};
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    if (g_rate_t0.QuadPart == 0) {
        g_rate_t0 = now;
        return;
    }
    ++g_rate_n;
    const double s = static_cast<double>(now.QuadPart - g_rate_t0.QuadPart) / static_cast<double>(freq.QuadPart);
    if (s >= 2.0) {
        g_rate = g_rate_n / s;
        g_rate_t0 = now;
        g_rate_n = 0;
    }
}

std::wstring take_shot_request() {
    if (!FPSU_DIAGNOSTICS || !g_shot_pending.exchange(false)) return {};
    std::lock_guard<std::mutex> lock(g_shot_lock);
    return g_shot_file;
}

// ---------------------------------------------------------------- a frame
void say(overlay12::Result r) {
    if (r == g_last || r == overlay12::Result::kNothing) return;
    if (r == overlay12::Result::kFailed) {
        LOG_ERROR("[overlay] the settings page and the notices cannot be drawn: %s", overlay12::error());
    } else if (r == overlay12::Result::kDone && g_last == overlay12::Result::kFailed) {
        LOG_INFO("[overlay] drawing again");
    }
    if (r != overlay12::Result::kSkipped) g_last = r;
}

void on_present(GameSwapChain* game) {
    IDXGISwapChain* const sc = game ? game->dxgi : nullptr;
    if (!sc) return;
    if (FPSU_DIAGNOSTICS) count_present();
    const DsrExtension* const ext = dsr_extension();
    DXGI_SWAP_CHAIN_DESC d{};
    if (FAILED(sc->GetDesc(&d))) return;
    const bool hdr = hdr::shown(game) && d.BufferDesc.Format == DXGI_FORMAT_R10G10B10A2_UNORM;
    if (sc != g_seen) {
        g_seen = sc;
        LOG_INFO("[overlay] the game's swap chain: %ux%u, format %d, %u buffers, HDR %s; presented on thread %lu", d.BufferDesc.Width,
                 d.BufferDesc.Height, static_cast<int>(d.BufferDesc.Format), d.BufferCount, hdr ? "on" : "off",
                 static_cast<unsigned long>(GetCurrentThreadId()));
        if (ext && ext->swap_chain_created) ext->swap_chain_created(sc);
    }
    g_count = 0;
    if (ext && ext->present) ext->present(sc);
    if (const auto frame = g_frame.load(std::memory_order_acquire)) {
        frame(static_cast<int>(d.BufferDesc.Width), static_cast<int>(d.BufferDesc.Height));
    }
    const std::wstring shot = take_shot_request();
    if (g_count == 0 && shot.empty()) return;
    const auto* queue = reinterpret_cast<const GameQueue*>(core::va(addr::kDirectQueue));
    bool saved = false;
    say(overlay12::frame(sc, queue->queue, hdr, kHdrWhite, g_list, g_count, shot.c_str(), &saved));
    if (!shot.empty()) {
        const size_t slash = shot.find_last_of(L'\\');
        const wchar_t* name = shot.c_str() + (slash == std::wstring::npos ? 0 : slash + 1);
        if (saved) {
            LOG_INFO("[overlay] shot: %ux%u (format %d%s) written", d.BufferDesc.Width, d.BufferDesc.Height,
                     static_cast<int>(d.BufferDesc.Format), hdr ? ", HDR: raw PQ values" : "");
            remote_note("shot %ls: saved", name);
        } else {
            LOG_ERROR("[overlay] shot: not written (%s)", overlay12::error());
            remote_note("shot %ls: not written", name);
        }
    }
}

// A fault of ours must not take the game's frame with it: the overlay is off for the rest of the run.
DWORD guarded(GameSwapChain* game) {
    __try {
        on_present(game);
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return GetExceptionCode();
    }
}

// The same for HDR in a window, which goes on without the overlay.
DWORD guarded_hdr(GameSwapChain* game) {
    __try {
        hdr::frame(game);
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return GetExceptionCode();
    }
}

uint64_t hk_present(GameSwapChain* game, void* queue, uint32_t interval, uint64_t a4, uint64_t a5, uint64_t fence_value,
                    uint64_t a7) {
    if (const DWORD code = guarded_hdr(game)) {
        hdr::stop();
        static int told = 0;
        if (told++ < 3) {
            LOG_ERROR("[hdr] A fault (0x%08lX): HDR is as the game has it for the rest of this run", static_cast<unsigned long>(code));
        }
    }
    if (!g_off) {
        if (const DWORD code = guarded(game)) {
            g_off = true;
            LOG_ERROR("[overlay] a fault while drawing (0x%08lX): no settings page and no notices for the rest of this run",
                      static_cast<unsigned long>(code));
        }
    }
    return g_present(game, queue, framerate::interval(interval), a4, a5, fence_value, a7);
}

}  // namespace

bool overlay_early() {
    if (g_tried) return g_present != nullptr;
    g_tried = true;
    g_present = reinterpret_cast<PresentFn>(addr::detour(addr::kPresent, reinterpret_cast<void*>(&hk_present)));
    if (!g_present) g_why = core::last_error();
    if (g_present) hdr::early();  // (it lives on this hook)
    return g_present != nullptr;
}

bool overlay_install(void (*frame)(int width, int height)) {
    if (!overlay_early()) {
        LOG_ERROR("[overlay] the game's present function could not be hooked (%s): no settings page and no notices", g_why.c_str());
        return false;
    }
    g_frame.store(frame, std::memory_order_release);
    return true;
}

void overlay_draw(int slot, const SettingsPageImage* img, int x, int y) {
    if (!img || slot < 0 || slot >= overlay12::kSlots || g_count >= overlay12::kPictures) return;
    g_list[g_count++] = {img, slot, x, y};
}

void overlay_request_shot(const wchar_t* file) {
    {
        std::lock_guard<std::mutex> lock(g_shot_lock);
        g_shot_file = file;
    }
    g_shot_pending = true;
}

double overlay_present_rate() { return g_rate; }
