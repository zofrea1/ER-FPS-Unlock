// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Dark Souls III only. A second start of the game while a copy of it still runs.
//
// The game itself lets one copy run on a PC, so two can never write one save. First thing in WinMain, before Steam and
// long before any save is opened, it makes a mutex by one name for the whole PC (0xF14C60). The copy that finds it made
// already looks for the first one's window, brings it to the front and ends. Making the mutex and learning that it was
// there is one step of Windows', so two starts in the same moment do not get past it; the mutex goes with the last
// process that holds it, so a copy that crashed does not lock anyone out. Two gaps are closed here:
//   - Nothing is said. The game looks for a window named "FDP", but its window has been renamed by then ("DARK SOULS
//     III"), so it never finds one: a second start just ends. When the first copy hangs without a window, the game no
//     longer starts and nothing says why. The game's import of FindWindowW is swapped, which it calls at that one place
//     only, on its main thread: the first copy's window is found by its class and comes to the front, and when there is
//     none that answers, a message box says what to do.
//   - The second copy has this DLL too, and would have emptied the log the first one is writing. It writes one of its
//     own (other_running; dllmain.cpp).
// The second copy is guarded like any other: this comes after the cut-off's first part and the save guard, in DllMain.

namespace core::secondcopy {

// DllMain, once, after the guards. Nothing here can refuse the co-op: without the import the game ends as it always did.
void install();

// Another copy of the game ran, or was starting, when install() was called.
bool other_running();

// The game is past its own check (its SteamAPI_Init has run): this copy is the one that plays.
void passed();

}  // namespace core::secondcopy
