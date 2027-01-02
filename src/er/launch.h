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
// DLL, and names in it the DLL that it loads. A DLL that does not find the block is in a process that is not the launcher's: another mod loader has it
// in its list, and it hands that start over to the launcher (handover.h; the FPS Unlock by itself says what to do instead). Another copy of
// the DLL in the launcher's process (one that a mod loader has in its list as well) does nothing at all.
//
// The FPS Unlock by itself has a second launcher (LAUNCHER_SEAMLESS, launcher.cpp) that loads Seamless Co-op's DLL into the
// process first; `seamless` says so.
//
// A start together with another mod (modstart.h; PRODUCT_TAKES_MODS) goes one of two ways:
//   Mod Engine 2: as above, with Mod Engine 2's DLL loaded into the held process before ours.
//   me3: the process is me3's, which has nobody wait for us. Our DLL is the first of its "early" ones, which it loads at the game's entry point
//     on the game's own thread, before any of the game's code, and it calls our kStartFunction there. The block is named after the LAUNCHER's process then, and its number goes to the
//     game in the environment (kLauncherVariable). A DLL that cannot put the guards in ends the process itself, and so the game runs with the
//     guards or not at all; the launcher only reads the word and says it.

#include "product.h"

#include <cstdint>
#include <cstdio>
#include <cwchar>

namespace launch {

constexpr uint32_t kMagic = 0x43545045;  // "EPTC"
constexpr uint32_t kVersion = 3;
constexpr const char* kStartFunction = "prepare_to_coop_start";  // (dllmain.cpp)
constexpr const wchar_t* kLauncherVariable = L"PTC_LAUNCHER_PROCESS";

enum State : uint32_t {
    kLoading = 0,  // the DLL has not answered
    kGuarded = 1,  // the cut-off's layer 1 and the save guard are in: the game may start (with or without the co-op)
    kRefused = 2,  // they are not: `why`
};

enum Loader : uint32_t {
    kNone = 0,
    kModEngine2 = 1,
    kMe3 = 2,
};

enum Handed : uint32_t {
    kByNobody = 0,
    kByMe3 = 1,
    kByModEngine2 = 2,
    kByOther = 3,
};

struct Shared {
    uint32_t magic;
    uint32_t version;
    volatile uint32_t state;  // State
    uint32_t seamless;        // 1: Seamless Co-op's DLL is in the process already, loaded by the launcher
    char why[480];            // UTF-8, one sentence without its full stop
    uint32_t launcher;        // the launcher's process
    uint32_t handed;          // Handed: whose start this was before the launcher got it (handover.h)
    wchar_t dll[1024];        // the file of ours that the launcher loads: no other copy does anything
    // A start with another mod. (All nothing: none.)
    uint32_t loader;            // Loader: what the mod's files and DLLs are loaded with
    volatile uint32_t process;  // the DLL's: its process (kMe3; the launcher has not made it)
    char save[16];              // the ending of the mod's own save file ("cnv"); empty: it has none
    wchar_t mod[64];            // its name
    wchar_t folders[16384];     // those whose files stand in for the game's, each with its 0, and one more: a later one over an earlier one
};

inline void shared_name(unsigned long process_id, wchar_t* out, size_t size) {
    _snwprintf_s(out, size, _TRUNCATE, PRODUCT_LAUNCH_BLOCK_W, process_id);
}

// The DLL's own (dllmain.cpp): what `seamless` said, and the whole block (null: this DLL does nothing here).
bool seamless();
const Shared* block();

}  // namespace launch
