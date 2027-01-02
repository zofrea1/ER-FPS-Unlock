// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: is this process one that Easy Anti-Cheat protects? Such a start is meant for FromSoftware's servers, and
// nothing of Prepare to Co-op may work in it. The launcher never makes one (it starts eldenring.exe itself; only
// start_protected_game.exe starts the anti-cheat), so this is the second lock: asked in DllMain before anything else is
// done, and a yes ends the start (dllmain.cpp). Nothing of the anti-cheat's is opened, changed or answered for: the
// process's own module list and its parent's file name are read, no more.

#include <string>

namespace core::eac {

// Whether the process is protected; `why`: what says so, one sentence without its full stop. `our_launcher`: its process, which may have been
// given the name start_protected_game.exe by the player, so that Steam's Play button starts it.
bool protected_start(std::string* why, unsigned long our_launcher = 0);

// For the launcher and the log: whether a start_protected_game.exe other than this program runs on this PC now.
bool bootstrapper_runs();

}  // namespace core::eac
