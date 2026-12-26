// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: loads that do not take longer than they have to. Three things of the game's own hold them up:
//   - Its loading threads (LoadProcess_S1, LoadProcess_M1 to _M5) and the one that sets the characters up
//     (CSChrBackInitialize) have the lowest priority there is, so that the world's streaming never costs a frame. Behind a
//     loading screen that only means that every other program goes first: on a busy PC a load of 5 seconds took 10 to 47
//     (2026-12-23). They run at normal priority while a load runs, and get their own back after it.
//   - A load goes on by one step a frame: 7.5 s at 30 frames a second, 5.0 at 60, 3.7 at 240. While the loading screen is
//     up, neither the frame cap nor vertical sync holds a frame back.
//   - In another player's world a load ends when the host has told the state of every block of the map around the player,
//     and it tells a block's state once our game has reported the block as loaded. The game sends four such reports a second:
//     6 to 8 seconds for the 21 to 26 blocks of the open world, in every load of every guest and never in one of the host's
//     (2026-12-23). They go one a frame.
// In the world the threads stand back as in the game, except while somebody we play with is on the way into it (coop/late.h) and
// behind the black screen of a rest; for some seconds after it they stand back a little less than in the game.

namespace loadspeed {

// The game's frame, on its main thread (also at the title and in a load).
void tick();
// Somebody is waited for in the world: the loading threads do not stand back. Game thread, every frame.
void need(bool waits);
// A loading screen is up, and frames are not to wait. Any thread.
bool hurry();
// The game loads, and its loading screen hides the world. Game thread.
bool screen_up();
// The setting (INI and page): FasterLoads.
void set_on(bool on);
bool on();
// Diagnostics: `loadspeed` and `loadspeed threads|frames|blocks 0|1`, one part of it for a comparison.
bool command(const char* line, char* reply, unsigned size);

}  // namespace loadspeed
