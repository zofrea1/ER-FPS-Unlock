// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

#include <string>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// Test runs only (a diagnostics build, and the release build that stands in for a release in our tests): the game asks Windows
// for the user's application data folder and keeps its saves and graphics settings there. It gets the folder TestFolder of the
// INI, or TestFolder beside the DLL, so that a test never opens the player's own files.
namespace testfolder {

// DllMain. "" once it is in; else why the game must not start.
std::string install(HMODULE dll);

}  // namespace testfolder
