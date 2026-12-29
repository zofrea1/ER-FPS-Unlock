// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: enemies whose eyes glow gold may also leave a Rune Arc (GoldenEyesRuneArc, on by default).
//
// The game gives such enemies five times the runes. They are rare: about half of all enemies throw the dice once as they are loaded,
// most with a chance of 1 in 200, some with 1 in 100. A Rune Arc is had from the game's own multiplayer for the most part, and that is
// out of reach here.
//
// The game's own roll and drop do the work. Right after the enemy's own drop, which stays as it is, the same function is called
// once more with a lot of ours (goldeneyes_rule.h): it lies where the enemy fell, is picked up with the rest, and counts the
// player's item discovery. An enemy without a drop of its own leaves it too. The lot is a row in our memory: the game's tables
// and the save hold nothing of it.
//
// In a session every game drops for its own player, by its own player's discovery and setting, and the eyes are the same in
// all games already (the game that moves an enemy tells the others its effects). So nothing is sent.
//
// Three calls in the game's code are led to us: the enemy's drop, and the roll's first look for the lot's row (it exists twice).
// Nothing runs from frame to frame.

namespace goldeneyes {

// The game's main thread before its window is made. Nothing is logged (there may be no log yet).
void early();
// The start-up thread: whether it is in, into the log.
void report();
// The setting (INI and page): GoldenEyesRuneArc. Any thread.
void set_on(bool on);
// Diagnostics: `golden` says how many fell and how many had a Rune Arc.
bool command(const char* line, char* reply, unsigned size);

}  // namespace goldeneyes
