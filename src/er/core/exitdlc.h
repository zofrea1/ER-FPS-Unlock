// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the game's own crashes as it closes. (Hidden key TestExitDlc = false, diagnostics builds only: as the game does it.)
//
// Its game flow's last step and what follows take the game apart for 10 to 25 seconds, and do not wait for the threads that
// still load and draw. On a busy PC that ended in 0xC0000005 at four places in one morning (2026-12-26: 0x19F3A97, 0x1EB33D6,
// 0x114AEB0, the graphics driver). Nothing of the player's is saved there any more: the step before it has waited for the
// save. Only the finished shaders are still written (%TEMP%\FS<number>.plf, 40 MB; the next start would stutter without
// them). So they are written at that step, and the process ends there. Only when the game's save machine is not at rest
// (GameMan+B80h, or a save asked for: +B72h, +B73h) does it go its own way, with the one fault that is always there mended:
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

// After dearxan, before the game's main loop. `at_end`: called as the game ends (its last step, everything saved); `here`:
// the process ends when it returns, so whatever the game's own way would have closed is closed there (Steam).
void install(void (*at_end)(bool here));
bool installed();

}  // namespace core::exitdlc
