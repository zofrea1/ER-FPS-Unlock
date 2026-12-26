// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "core/gamestate.h"

#include "addr.h"
#include "core/hook.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace core::gamestate {
namespace {

constexpr uintptr_t kOwnPlayer = 0x1E508;   // WorldChrMan: our PlayerIns
constexpr uintptr_t kReloadAsked = 0x10;     // GameMan: the world is to be loaded again

uintptr_t pointer(uintptr_t at) {
    uintptr_t v = 0;
    return at && core::read_ptr(at, &v) ? v : 0;
}

}  // namespace

double now() {
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart);
}

bool in_game() {
    const uintptr_t man = addr::kWorldChrMan.rva ? pointer(core::va(addr::kWorldChrMan)) : 0;
    return man && pointer(man + kOwnPlayer);
}

bool loading() {
    const uintptr_t man = addr::kGameMan.rva ? pointer(core::va(addr::kGameMan)) : 0;
    uint8_t asked = 0;
    return man && core::read(man + kReloadAsked, &asked, 1) && asked;
}

bool in_company() { return false; }  // cut off from the game's servers there are no sessions

}  // namespace core::gamestate
