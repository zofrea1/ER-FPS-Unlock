// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// A loader of another mod that was in the process before us, and dearxan.
//
// dearxan knows a game with Arxan by its first instructions (the C runtime's entry point: sub rsp,28h; call
// __security_init_cookie; add rsp,28h; jmp), and it runs its callback by turning that call to itself. Mod Engine 2, when a
// dinput8.dll in the game's folder loads it, is in the process first and has put a jump over those instructions. dearxan then takes
// the game for one without Arxan, and the FPS Unlock was off ("found no Arxan", a player's log of 2027-01-02).
//
// So dearxan is shown the instructions as they are in the game's file, and after it everything is put back as it was found: the
// other mod's jump is its own affair. Mod Engine 2 takes its jump away in its own start, writes the game's bytes back and goes on
// at the entry point, which would undo dearxan's call. So the way to dearxan goes into the function that is called there instead:
// whoever comes to it, by whatever way round, goes through dearxan once, and the function's own bytes are back before it runs.

#include <string>

namespace core::entrypoint {

// Calls `start_dearxan` (DllMain, the game's main thread not yet let go). True: the entry point was as in the game's file, or
// dearxan's call has been moved. False: it is changed, and dearxan could not be helped.
bool with_games_own(void (*start_dearxan)());
// What was found, for the log and the message: "" when nothing had been changed.
std::string found();

// The two parts without the game, for tests\entrypoint_test.cpp.
bool is_crt_entry(const unsigned char* bytes, size_t size);              // the instructions above
size_t file_offset(const unsigned char* headers, size_t size, unsigned rva);  // of a PE file's first bytes; 0: not in it

}  // namespace core::entrypoint
