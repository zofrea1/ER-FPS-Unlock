// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "core/gamestate.h"

#include "addr.h"
#include "core/hook.h"
#include "launch.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace core::gamestate {
namespace {

constexpr uintptr_t kOwnPlayer = 0x1E508;   // WorldChrMan: our PlayerIns
constexpr uintptr_t kReloadAsked = 0x10;     // GameMan: the world is to be loaded again
constexpr uintptr_t kMapLoad = 0x1E;         // CSSessionManager: a load runs, from its start to its end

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
    const uintptr_t session = addr::kCSSessionManager.rva ? pointer(core::va(addr::kCSSessionManager)) : 0;
    uint8_t asked = 0, runs = 0;
    if (man) core::read(man + kReloadAsked, &asked, 1);
    if (session) core::read(session + kMapLoad, &runs, 1);
    return asked || runs;
}

// Cut off from the game's servers there are no sessions but Seamless Co-op's: beside it, others may always be there.
bool in_company() { return launch::seamless(); }

}  // namespace core::gamestate
