// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: characters that are not moved in every frame (DistantAnimations).
//
// The game saves on characters. In each frame it gives every one a rate (ChrIns+B4h, WorldChrMan 510120 and 510880): moved in every
// frame (0), or in every 2nd, 5th or 30th. Who can be seen and is near enough stands in a list, the most important first: the first
// ten are moved in every frame, the next fifteen in every 2nd, all others in every 5th, and the far ones in every 30th. Under 29
// frames a second the ten are seven, under 28 five. So distant enemies, and near ones in a crowd, move in visible steps.
//   game   as it is.
//   more   three times as many of each, and the distances doubled. What the game saves when it is slow stays in proportion.
//   all    everybody in every frame. Who is not moved at all (not loaded, switched off) stays so.
// Each of the characters has a limit of its own too (ChrIns+B8h, below 0 none), which a mod that bundles the FPS Unlock can use.

#include <cstdint>

namespace chranim {

enum Mode : int { kGame, kMore, kAll };
Mode mode_of(const char* text, Mode otherwise, bool* known);  // "game", "more", "all"

// The numbers in CSChrDebug: how many, by how slow the game is (three steps), in every frame and in every 2nd; and three distances.
struct Limits {
    int32_t every[3], second[3];
    float metres[3];
};
bool sound(const Limits& games);                    // are these the game's numbers, or something else?
Limits raised(const Limits& games, Mode mode);      // `all` needs none of its own: the rate itself is answered

void set(Mode mode);      // the setting (INI and page). Any thread.
void early();             // the hook; nothing is logged yet
void report();
void tick();              // the game's frame, on its main thread
// Diagnostics: `animations`, `animations game|more|all`.
bool command(const char* line, char* reply, unsigned size);

}  // namespace chranim
