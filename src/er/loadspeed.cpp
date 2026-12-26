// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "loadspeed.h"

#include <windows.h>
#include <tlhelp32.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <vector>

#include "addr.h"
#include "core/gamestate.h"
#include "core/hook.h"
#include "fpsu_buildcfg.h"
#include "log.h"

namespace loadspeed {
namespace {

std::atomic<bool> g_on{true};
std::atomic<bool> g_hurry{false};
bool g_threads = true, g_frames = true, g_blocks = true;  // diagnostics

// The reports of loaded blocks a second. The game counts a report as one, takes this number a second off, and sends the
// next at zero: with a high number one goes in each frame, whatever the frame rate.
constexpr uint32_t kReportsGame = 4, kReportsOurs = 100000;

uint32_t reports() {
    uint32_t n = 0;
    return addr::kBlockNoticeRate.rva && core::read(core::va(addr::kBlockNoticeRate), &n) ? n : 0;
}

void set_reports() {
    static bool failed = false;
    const uint32_t now = reports(), want = g_on && g_blocks ? kReportsOurs : kReportsGame;
    if (now == want || failed || !addr::kBlockNoticeRate.rva) return;
    // Only the game's own number is replaced, and only ours is taken back.
    failed = (now != kReportsGame && now != kReportsOurs) || !core::write(core::va(addr::kBlockNoticeRate), &want, sizeof(want));
    if (failed) {
        LOG_ERROR("[load] The reports of loaded blocks stay as they are (%u a second)", now);
    } else {
        LOG_INFO("[load] The reports of loaded blocks to a host: %s", want == kReportsOurs ? "one a frame" : "four a second, as in the game");
    }
}

// CS::CSNowLoadingHelperImp: +EDh is 1 while a world is on the screen, 0 behind a loading screen and at the title (seen in the
// game on 2026-12-23).
constexpr uintptr_t kWorldShown = 0xED;

bool behind_screen() {
    uintptr_t helper = 0;
    uint8_t shown = 1;
    return core::gamestate::loading() && addr::kNowLoading.rva && core::read_ptr(core::va(addr::kNowLoading), &helper) && helper && core::read(helper + kWorldShown, &shown) && !shown;
}

constexpr int kOwn = THREAD_PRIORITY_ERROR_RETURN;  // no priority: the threads have the game's

// The game itself hurries: CS::CSChrDebug+F4h, on while the screen is black for a rest until the enemies nearby are there (10 s at
// most). With every core of the PC busy the threads that read their files got no turn in that time: 10 s of black against 1.3
// (2026-12-24). Nothing is on the screen, so no frame suffers. The farther enemies are asked for when the light comes back: some
// 25 of them were missing 10 seconds later on such a PC, so for a little longer the threads go before other programs that stand
// back, but not before the game's own work: a frame is not to suffer for it on a small processor.
constexpr double kAfterLight = 8;
constexpr int kStandBack = THREAD_PRIORITY_LOWEST;  // of the normal ones; the game's own for them is THREAD_PRIORITY_IDLE
int hurries() {  // the priority they are to have
    static double until = 0;
    uintptr_t debug = 0;
    uint8_t on = 0;
    const double now = core::gamestate::now();
    if (addr::kChrDebug.rva && core::read_ptr(core::va(addr::kChrDebug), &debug) && debug && core::read(debug + 0xF4, &on) && on == 1) {
        until = now + kAfterLight;
        return THREAD_PRIORITY_NORMAL;
    }
    return now < until ? kStandBack : kOwn;
}

// The game's loading threads, with the priority each had. They live as long as the game does; every load looks for them anew.
struct Loader {
    HANDLE thread;
    int had;
};
std::vector<Loader> g_loaders;
bool g_need = false;
int g_raised = kOwn;  // the priority they have now

bool is_loader(HANDLE thread) {
    PWSTR name = nullptr;
    if (FAILED(GetThreadDescription(thread, &name)) || !name) return false;
    const bool ours = std::wcsncmp(name, L"LoadProcess_", 12) == 0 || std::wcscmp(name, L"CSChrBackInitialize") == 0;
    LocalFree(name);
    return ours;
}

void find_loaders() {
    for (const Loader& l : g_loaders) CloseHandle(l.thread);
    g_loaders.clear();
    const HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (list == INVALID_HANDLE_VALUE) return;
    THREADENTRY32 e{};
    e.dwSize = sizeof(e);
    const DWORD me = GetCurrentProcessId();
    for (BOOL more = Thread32First(list, &e); more; more = Thread32Next(list, &e)) {
        if (e.th32OwnerProcessID != me) continue;
        const HANDLE t = OpenThread(THREAD_QUERY_LIMITED_INFORMATION | THREAD_SET_LIMITED_INFORMATION | THREAD_QUERY_INFORMATION |
                                        THREAD_SET_INFORMATION, FALSE, e.th32ThreadID);
        if (!t) continue;
        const int had = is_loader(t) ? GetThreadPriority(t) : THREAD_PRIORITY_NORMAL;
        if (had < THREAD_PRIORITY_NORMAL) {
            g_loaders.push_back({t, had});
        } else {
            CloseHandle(t);
        }
    }
    CloseHandle(list);
}

void raise(int to) {
    if (to == g_raised) return;
    g_raised = to;
    for (const Loader& l : g_loaders) SetThreadPriority(l.thread, to == kOwn ? l.had : to);
}

}  // namespace

void tick() {
    static bool loads = false, up = false;
    static double since = 0;
    static int frames = 0;
    static size_t raised = 0;
    set_reports();
    const bool screen = loadspeed::screen_up(), load = core::gamestate::loading();
    if (load != loads) {
        loads = load;
        if (load) {
            raise(kOwn);
            find_loaders();
        }
    }
    raise(!g_on || !g_threads ? kOwn : load || g_need ? THREAD_PRIORITY_NORMAL : hurries());
    if (load) raised = g_raised != kOwn ? g_loaders.size() : 0;
    g_hurry = screen && g_on && g_frames;
    if (screen && !up) {
        since = core::gamestate::now();
        frames = 0;
    } else if (!screen && up) {
        const double took = core::gamestate::now() - since;
        LOG_INFO("[load] The loading screen was up for %.1f s, %d frames (%d a second)%s; %zu loading threads at normal priority", took,
                 frames, took > 0 ? static_cast<int>(frames / took) : 0, core::gamestate::in_company() ? ", in a session" : "", raised);
    }
    up = screen;
    ++frames;
}

void need(bool waits) { g_need = waits; }
bool hurry() { return g_hurry.load(std::memory_order_relaxed); }
bool screen_up() { return behind_screen(); }
void set_on(bool value) { g_on = value; }
bool on() { return g_on; }

bool command(const char* line, char* reply, unsigned size) {
    if (!FPSU_DIAGNOSTICS || std::strncmp(line, "loadspeed", 9) != 0) return false;
    int n = 0;
    if (std::sscanf(line + 9, " threads %d", &n) == 1) g_threads = n != 0;
    if (std::sscanf(line + 9, " frames %d", &n) == 1) g_frames = n != 0;
    if (std::sscanf(line + 9, " blocks %d", &n) == 1) g_blocks = n != 0;
    set_reports();
    std::snprintf(reply, size, "loadspeed: %s, threads %d, frames %d, blocks %d (%u a second); screen %d, load %d, %zu raised", g_on ? "on" : "off",
                  g_threads, g_frames, g_blocks, reports(), screen_up(), core::gamestate::loading(), g_raised != kOwn ? g_loaders.size() : 0);
    return true;
}

}  // namespace loadspeed
