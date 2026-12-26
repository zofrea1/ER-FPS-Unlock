// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the game's own crash as it closes. (Hidden key TestExitDlc = false, diagnostics builds only: as the game does it.)
//
// Its fault at its end (exit code 0xC0000374, once 0xC0000005): the archive of the DLC, `dlc1`, is mounted at the
// title's button and taken off by that button's next press alone, never at the exit. So the file device manager frees it
// after the heap it lies in (MAIN) is gone; the block then goes to the C runtime's free, which takes the 8 bytes in front of
// it for a pointer. They are a neighbour's data: 0 does nothing, anything else ends the process with that code.
// So the game takes the archive off itself, by the button's own call, as its game flow finishes: no world is
// left, and the DLC object, its heap and the file devices are still whole. (The teardown of the singletons, 0xDEDDE0, is too
// late: the DLC object is destroyed by this very step.) Seen on 2026-12-24: twice those 8 bytes were 200000000, as in one of
// the crashes, and the game ended with code 0. An archive with a file still open stays, and then it is as it was before.
namespace core::exitdlc {

// After dearxan, before the game's main loop. `at_end`: called as the game ends (its last step, everything saved).
void install(void (*at_end)() = nullptr);
bool installed();

}  // namespace core::exitdlc
