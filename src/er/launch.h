// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what the launcher (PrepareToCoop-ER.exe, launcher.cpp) and the DLL (dllmain.cpp) say to each other.
//
// The game is never given a DLL of ours to load by itself (no dinput8.dll or other proxy in its folder): a normal start,
// under Easy Anti-Cheat and online, finds nothing of ours. The launcher starts eldenring.exe itself, which leaves Easy
// Anti-Cheat out (only start_protected_game.exe starts it), holds it before its first instruction, loads the DLL into it
// and lets it go on only once the DLL has said that the game is cut off from FromSoftware's servers and has a save of its
// own. Anything else: the launcher ends the process it made, and says why.
//
// The two share one small block of memory, named after the new process's id. The launcher makes it before it loads the
// DLL. A DLL that does not find it is in a process that is not the launcher's, and does nothing at all.
//
// The FPS Unlock by itself has a second launcher (LAUNCHER_SEAMLESS, launcher.cpp) that loads Seamless Co-op's DLL into the
// process first; `seamless` says so.

#include "product.h"

#include <cstdint>
#include <cstdio>
#include <cwchar>

namespace launch {

constexpr uint32_t kMagic = 0x43545045;  // "EPTC"
constexpr uint32_t kVersion = 1;

enum State : uint32_t {
    kLoading = 0,  // the DLL has not answered
    kGuarded = 1,  // the cut-off's layer 1 and the save guard are in: the game may start (with or without the co-op)
    kRefused = 2,  // they are not: `why`
};

struct Shared {
    uint32_t magic;
    uint32_t version;
    volatile uint32_t state;  // State
    uint32_t seamless;        // 1: Seamless Co-op's DLL is in the process already, loaded by the launcher
    char why[480];            // UTF-8, one sentence without its full stop
};

inline void shared_name(unsigned long process_id, wchar_t* out, size_t size) {
    _snwprintf_s(out, size, _TRUNCATE, PRODUCT_LAUNCH_BLOCK_W, process_id);
}

// The DLL's own (dllmain.cpp): what `seamless` said.
bool seamless();

}  // namespace launch
