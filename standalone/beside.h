// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// The game played with Seamless Co-op (by Yui): its ersc.dll in the game's process beside this DLL.
//
// How it comes in: ER-FPS-Unlock-Seamless.exe (src/er/launcher.cpp, LAUNCHER_SEAMLESS) holds the game before its first instruction,
// loads ersc.dll into it from the player's own installation, as Seamless Co-op's own launcher does, and then this DLL. The block of
// memory the launcher shares with this DLL says so (launch.h, `seamless`): nothing is guessed. Nothing of Seamless Co-op is shipped or
// changed.
//
// Read on 2026-12-29 (its launcher; its DLL's search and hooks, run in an emulator over eldenring.exe 2.7.2.0, never in the game; parts of
// the DLL are encrypted and were left alone): it changes 177 places in the game's code, none of them one of ours (addr.h). What
// is another beside it:
//   - No dearxan. 109 of the 177 places lie where the game's protection (Arxan) writes the game's own code back, so dearxan's work could
//     undo them. Seamless Co-op is made to run without it, and is said to stop that writing by itself. 19 of our places lie there too. So
//     they are looked at once a minute (extension.cpp), and one that is gone is named in the log.
//   - The cut-off's first part alone (core/cutoff.h): FromSoftware's and Epic's names, WinHTTP and the sockets of the game's own code.
//     The second part keeps the session library from signing in to Steam, which Seamless Co-op needs, and closes the game when it does.
//   - The game's own speed, whatever GameSpeed says: others may be in the world.
//   - The game ends in its own way (core/exitdlc.h stays out): Seamless Co-op may have something to do then.
// Before the game runs, every place of ours is compared with the game's own bytes, after Seamless Co-op's changes (check_game). If another
// version of it has changed one of them, the FPS Unlock is off for the run, and Seamless Co-op is not touched.

#include <string>

namespace beside {

// The parts of a start.
struct Parts {
    bool dearxan;      // the game's protection is switched off
    bool login_block;  // the cut-off's second part, in the game's code
    bool own_end;      // the process ends at the game's last step (core/exitdlc.h)
    bool speed;        // GameSpeed counts
};
constexpr Parts parts(bool seamless) { return {!seamless, !seamless, !seamless, !seamless}; }

// ersc.dll is in this process.
bool loaded();
// Three of its changes, from the first, the middle and the end of its work: how many are in the game's code. A newer version may
// change other places.
int changes_in();
std::string describe();

// Of two lists of places with a change in (addr::changed_list(), "A, B, C" or "none"): those of `before` that are missing in `now`.
// The frame cap's is left out: its number is written again and again, and at 60 it is the game's own.
std::string gone(const std::string& before, const std::string& now);

}  // namespace beside
