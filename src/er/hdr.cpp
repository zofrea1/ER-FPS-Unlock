// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "hdr.h"

#include "addr.h"
#include "core/hook.h"
#include "fpsu_buildcfg.h"
#include "log.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dxgi1_6.h>

#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <mutex>
#include <string>

namespace hdr {
namespace {

static_assert(offsetof(GameSwapChain, output) == 0x20 && offsetof(GameSwapChain, hdr_set) == 0x28 &&
                  offsetof(GameSwapChain, hdr_failed) == 0x29 && offsetof(GameSwapChain, hdr_off) == 0x30 &&
                  offsetof(GameSwapChain, flags) == 0x32,
              "swap chain object");
constexpr uint8_t kMadeForHdr = 4;
constexpr DXGI_COLOR_SPACE_TYPE kPq = DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
constexpr DXGI_COLOR_SPACE_TYPE kOrdinary = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;  // (what a new swap chain has)
constexpr ULONGLONG kLookMs = 500, kLookAgainMs = 5000;

bool g_in = false;
std::string g_why;
std::atomic<bool> g_stopped{false};

// Set on the presenting thread, read by the game's drawing and menu threads.
std::atomic<IDXGISwapChain*> g_chain{nullptr};
std::atomic<bool> g_can{false};    // a window can show HDR now
std::atomic<bool> g_drawn{false};  // the game was told so, as a frame began

// ---------------------------------------------------------------- the display (the presenting thread)
struct Display {
    HMONITOR monitor = nullptr;  // null: look again
    wchar_t name[32] = L"";
    bool hdr = false;  // HDR is on in Windows
    float nits = 0;
};
Display g_display;
IDXGIFactory1* g_factory = nullptr;  // our own: what it knows of the displays is as old as itself
ULONGLONG g_next_look = 0;
bool g_refused = false;  // the swap chain does not take the colour space

template <class T>
void release(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

bool new_factory() {
    release(g_factory);
    using Create = HRESULT(WINAPI*)(REFIID, void**);
    const HMODULE dxgi = GetModuleHandleW(L"dxgi.dll");  // (the game's own import)
    const auto create = dxgi ? reinterpret_cast<Create>(GetProcAddress(dxgi, "CreateDXGIFactory1")) : nullptr;
    return create && SUCCEEDED(create(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&g_factory)));
}

Display read_display(HMONITOR monitor) {
    Display found;
    IDXGIAdapter1* adapter = nullptr;
    for (UINT a = 0; !found.monitor && SUCCEEDED(g_factory->EnumAdapters1(a, &adapter)); ++a) {
        IDXGIOutput* output = nullptr;
        for (UINT o = 0; !found.monitor && SUCCEEDED(adapter->EnumOutputs(o, &output)); ++o) {
            IDXGIOutput6* six = nullptr;
            DXGI_OUTPUT_DESC1 d{};
            if (SUCCEEDED(output->QueryInterface(__uuidof(IDXGIOutput6), reinterpret_cast<void**>(&six))) &&
                SUCCEEDED(six->GetDesc1(&d)) && d.Monitor == monitor) {
                found.monitor = monitor;
                wcsncpy_s(found.name, d.DeviceName, _TRUNCATE);
                found.hdr = d.ColorSpace == kPq;
                found.nits = d.MaxLuminance;
            }
            release(six);
            release(output);
        }
        release(adapter);
    }
    return found;
}

bool takes_pq(IDXGISwapChain* chain) {
    IDXGISwapChain3* three = nullptr;
    UINT support = 0;
    const bool yes = SUCCEEDED(chain->QueryInterface(__uuidof(IDXGISwapChain3), reinterpret_cast<void**>(&three))) &&
                     SUCCEEDED(three->CheckColorSpaceSupport(kPq, &support)) &&
                     (support & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT);
    release(three);
    return yes;
}

void look_at_display(IDXGISwapChain* chain, HWND window) {
    const ULONGLONG now = GetTickCount64();
    if (now < g_next_look) return;
    g_next_look = now + kLookMs;
    const HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    const bool fresh = g_factory && g_factory->IsCurrent();
    if (fresh && monitor && monitor == g_display.monitor) return;
    if (!fresh && !new_factory()) {
        g_display = Display{};
    } else {
        g_display = read_display(monitor);
    }
    g_refused = g_display.hdr && !takes_pq(chain);
    if (!g_display.monitor) g_next_look = now + kLookAgainMs;
}

// ---------------------------------------------------------------- the colour space (the presenting thread)
bool g_pq = false;  // the swap chain holds PQ, by our word
UINT g_width = 0, g_height = 0;
int g_waited = 0;

bool name_space(IDXGISwapChain* chain, DXGI_COLOR_SPACE_TYPE space) {
    IDXGISwapChain3* three = nullptr;
    HRESULT hr = chain->QueryInterface(__uuidof(IDXGISwapChain3), reinterpret_cast<void**>(&three));
    if (SUCCEEDED(hr)) hr = three->SetColorSpace1(space);
    release(three);
    static int told = 0;
    if (FAILED(hr) && told++ < 5) {
        LOG_ERROR("[hdr] The swap chain does not take the colour space %d: 0x%08lX", static_cast<int>(space),
                  static_cast<unsigned long>(hr));
    }
    return SUCCEEDED(hr);
}

// ---------------------------------------------------------------- the log's line
struct Told {
    bool on = false, setting = false, made = false, display_hdr = false, refused = false;
    int mode = -1;  // 0 a window, 1 fullscreen, 2 borderless: the game's numbers
    wchar_t display[32] = L"";
    float nits = 0;
    bool same(const Told& o) const {
        return on == o.on && setting == o.setting && made == o.made && display_hdr == o.display_hdr && refused == o.refused &&
               mode == o.mode && std::wcscmp(display, o.display) == 0;
    }
};
std::mutex g_line_lock;
std::string g_line;

std::string words(const Told& t) {
    char display[160];
    if (!t.display[0]) {
        std::snprintf(display, sizeof(display), "Windows does not say what the display is");
    } else if (t.display_hdr) {
        std::snprintf(display, sizeof(display), "Windows' HDR is on for the display %ls (up to %.0f nits)", t.display, t.nits);
    } else {
        std::snprintf(display, sizeof(display), "Windows' HDR is off for the display %ls", t.display);
    }
    return std::string("HDR is ") + (t.on ? "on" : "off") + ": " +
           (t.mode == 1 ? "fullscreen" : t.mode == 2 ? "borderless window" : "ordinary window") + ", the game's setting is " +
           (t.setting ? "on" : "off") + ", " + display + (t.refused ? ", the swap chain does not take HDR10" : "") +
           (t.made ? "" : ", the game found no HDR display at its start");
}

// Once it has stayed the same for a while: a change of the mode goes through several states.
void tell(const Told& now) {
    static Told last, told;
    static int frames = 0, lines = 0;
    if (!now.same(last)) {
        last = now;
        frames = 0;
        return;
    }
    if (++frames != 30 || now.same(told)) return;
    told = now;
    const std::string line = words(now);
    if (++lines <= 60) LOG_INFO("[hdr] %s", line.c_str());
    std::lock_guard<std::mutex> lock(g_line_lock);
    g_line = line;
}

int mode_of(bool fullscreen, HWND window) {
    if (fullscreen) return 1;
    return (GetWindowLongW(window, GWL_STYLE) & WS_CAPTION) == WS_CAPTION ? 0 : 2;
}

// ---------------------------------------------------------------- the game's questions
bool in_fullscreen(IDXGISwapChain* chain) {
    BOOL full = FALSE;
    return FAILED(chain->GetFullscreenState(&full, nullptr)) || full;
}

// Is the picture HDR? Asked as each frame begins, on the drawing thread.
using ShownFn = uint64_t (*)(GameSwapChain*, void*);
ShownFn g_shown = nullptr;
uint64_t hk_shown(GameSwapChain* game, void* output) {
    const uint64_t games = g_shown(game, output);
    if ((games & 0xFF) || !g_can.load() || !game || !game->dxgi || game->dxgi != g_chain.load() || game->hdr_off ||
        in_fullscreen(game->dxgi)) {
        return games;
    }
    g_drawn = true;
    return 1;
}

// May HDR be chosen in the options? The game asks whether its screen mode is fullscreen, and then whether there is an HDR display.
using IsFullscreenFn = bool (*)();
bool hk_menu_ask() {
    return reinterpret_cast<IsFullscreenFn>(core::va(addr::kIsFullscreen))() || g_can.load();
}

}  // namespace

void early() {
    if (g_in) return;
    // Both or none: with one alone the options would say something else than the picture.
    if (!addr::matches(addr::kHdrShown) || !addr::matches(addr::kHdrMenuAsk)) {
        g_why = std::string("the game's code at ") +
                (addr::matches(addr::kHdrShown) ? addr::kHdrMenuAsk.name : addr::kHdrShown.name) + " is not the expected one";
        return;
    }
    g_shown = reinterpret_cast<ShownFn>(addr::detour(addr::kHdrShown, reinterpret_cast<void*>(&hk_shown)));
    g_in = g_shown && core::redirect_call(addr::kHdrMenuAsk, addr::kIsFullscreen, reinterpret_cast<const void*>(&hk_menu_ask));
    if (!g_in) g_why = core::last_error();
}

void frame(GameSwapChain* game) {
    IDXGISwapChain* const chain = game ? game->dxgi : nullptr;
    if (!g_in || !chain) return;
    if (g_stopped) {
        if (!g_pq) return;
        g_pq = false;
        name_space(chain, kOrdinary);
        return;
    }
    DXGI_SWAP_CHAIN_DESC d{};
    if (FAILED(chain->GetDesc(&d))) return;
    if (chain != g_chain.load()) {
        g_can = false;
        g_chain = chain;
        g_pq = false;
        g_display = Display{};
        g_next_look = 0;
    }
    look_at_display(chain, d.OutputWindow);
    const bool full = in_fullscreen(chain);
    const bool made = (game->flags & kMadeForHdr) && d.BufferDesc.Format == DXGI_FORMAT_R10G10B10A2_UNORM;
    const bool can = made && g_display.hdr && !g_refused;
    g_can = can;

    // An ordinary picture taken for PQ would be a flash as bright as the display gets; the other way round it is a dim one.
    // So HDR is named two presents after the game has begun to draw it (it may be a frame ahead of this thread), and taken
    // back at once.
    if (can && !full && !game->hdr_off) {
        const bool resized = d.BufferDesc.Width != g_width || d.BufferDesc.Height != g_height;
        if (g_pq ? resized : g_drawn.load() && ++g_waited >= 2) {
            g_pq = name_space(chain, kPq);
            g_refused = !g_pq;
            if (g_refused) g_can = false;
        }
    } else {
        g_drawn = false;
        g_waited = 0;
        if (g_pq) name_space(chain, kOrdinary);
        g_pq = false;
    }
    g_width = d.BufferDesc.Width;
    g_height = d.BufferDesc.Height;

    Told now;
    now.on = shown(game);
    now.setting = !game->hdr_off;
    now.made = made;
    now.display_hdr = g_display.hdr;
    now.refused = g_refused;
    now.mode = mode_of(full, d.OutputWindow);
    wcscpy_s(now.display, g_display.name);
    now.nits = g_display.nits;
    tell(now);
}

bool shown(const GameSwapChain* game) { return g_pq || (game->hdr_set && !game->hdr_failed); }

void stop() {
    g_stopped = true;
    g_can = false;
}

void report() {
    if (g_in) {
        LOG_INFO("[hdr] Ready: HDR also in a borderless and an ordinary window, while it is on in Windows for the display");
    } else {
        LOG_ERROR("[hdr] HDR outside fullscreen is NOT in, it is as the game has it: %s",
                  g_why.empty() ? "the game's present function could not be hooked" : g_why.c_str());
    }
}

bool command(const char* line, char* reply, unsigned size) {
    if (!FPSU_DIAGNOSTICS || std::strcmp(line, "hdr") != 0) return false;
    std::lock_guard<std::mutex> lock(g_line_lock);
    std::snprintf(reply, size, "hdr: %s%s", !g_in ? "not in; " : g_stopped ? "stopped after a fault; " : "",
                  g_line.empty() ? "no frame yet" : g_line.c_str());
    return true;
}

}  // namespace hdr
