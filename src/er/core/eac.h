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

// Whether the process is protected; `why`: what says so, one sentence without its full stop.
bool protected_start(std::string* why);

// For the launcher and the log: whether start_protected_game.exe runs on this PC now.
bool bootstrapper_runs();

}  // namespace core::eac
