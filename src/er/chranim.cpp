// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "chranim.h"

#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>

#include "addr.h"
#include "core/hook.h"
#include "core/once.h"
#include "fpsu_buildcfg.h"
#include "log.h"

namespace chranim {
namespace {

constexpr uintptr_t kLimitsAt = 0x24, kLevelAt = 0x1C;  // CSChrDebug+
static_assert(sizeof(Limits) == 0x24 && offsetof(Limits, second) == 0xC && offsetof(Limits, metres) == 0x18, "as the game has it");

std::atomic<int> g_mode{kGame};
std::string g_why;
bool g_told_odd = false;
uintptr_t g_of = 0;  // the object that g_games was read from
Limits g_games{};
Mode g_put = kGame;  // what stands in it now

using RateFn = int(__fastcall*)(uintptr_t chr, int rate);
RateFn g_rate = nullptr;
int __fastcall hk_rate(uintptr_t chr, int rate) {
    return g_rate(chr, rate > 0 && g_mode.load(std::memory_order_relaxed) == kAll ? 0 : rate);
}

uintptr_t debug() {
    uintptr_t at = 0;
    return addr::kChrDebug.rva && core::read_ptr(core::va(addr::kChrDebug), &at) ? at : 0;
}

}  // namespace

void set(Mode mode) { g_mode = mode; }

void early() {
    g_rate = reinterpret_cast<RateFn>(addr::detour(addr::kChrRate, reinterpret_cast<void*>(&hk_rate)));
    if (!g_rate) g_why = core::last_error();
}

void report() {
    static const char* const kSays[] = {"as the game does it", "three times as many, twice as far", "everybody in every frame"};
    LOG_INFO("[fps] Characters that are moved in every frame: %s (DistantAnimations)", kSays[g_mode.load()]);
    if (!g_rate) LOG_ERROR("[fps] DistantAnimations = all does NOTHING: %s", g_why.c_str());
}

void tick() {
    const Mode want = g_mode.load(std::memory_order_relaxed) == kMore ? kMore : kGame;
    const uintptr_t at = debug();
    if (!at || (want == g_put && at == g_of)) return;
    if (want == kGame && at != g_of) return;  // (another object: nothing of ours is in it)
    if (at != g_of) {
        Limits now{};
        if (!core::read(at + kLimitsAt, &now)) return;
        if (!sound(now)) {
            if (!g_told_odd) LOG_ERROR("[fps] DistantAnimations = more does NOTHING: the game's limits are not the numbers we know");
            g_told_odd = true;
            return;
        }
        g_of = at;
        g_games = now;
        g_put = kGame;
    }
    const Limits to = raised(g_games, want);
    if (!core::write(at + kLimitsAt, &to, sizeof(to))) return;
    g_put = want;
    LOG_INFO("[fps] Characters moved in every frame: %d at most (%d and %d when the game is slow), then %d in every 2nd; far is %.0f, %.0f and %.0f m",
             to.every[0], to.every[1], to.every[2], to.second[0], to.metres[0], to.metres[1], to.metres[2]);
}

bool command(const char* line, char* reply, unsigned size) {
    if (!FPSU_DIAGNOSTICS || std::strncmp(line, "animations", 10) != 0) return false;
    char to[16] = "";
    bool known = false;
    if (std::sscanf(line + 10, "%15s", to) == 1) {
        const Mode m = mode_of(to, kGame, &known);
        if (known) set(m), tick();
    }
    Limits l{};
    int level = -1;
    const uintptr_t at = debug();
    if (at) core::read(at + kLimitsAt, &l), core::read(at + kLevelAt, &level);
    std::snprintf(reply, size, "animations: %d (0 game, 1 more, 2 all), hook %s; slow step %d; every frame %d %d %d, every 2nd %d %d %d; %.1f %.1f %.1f m",
                  g_mode.load(), g_rate ? "in" : "NOT IN", level, l.every[0], l.every[1], l.every[2], l.second[0], l.second[1], l.second[2],
                  l.metres[0], l.metres[1], l.metres[2]);
    return true;
}

}  // namespace chranim
