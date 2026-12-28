// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what the game counts in frames instead of seconds in its picture and in its interface (the rest: framefix.h).
// All of it is only seen, none of it changes a fight. Each is as the game has it at 60 frames a second, and its own code runs
// while the game does run at 60, or near it (framebeat.h).
//
//   gauges  A gauge's bar moves by whole points, at least one a frame. The part behind a loss follows by the whole gauge in a
//           second: 100 points of stamina are one point a frame at 60 (1.7 s), and still one at 240 (0.4 s).
//   runes   The rune counter goes a ninth of the way a frame, at least 1: 1.2 s for 10000 runes at 60, 0.3 s at 240.
//   trails  The ribbons behind weapons, spells and shots take a point a frame and have room for 60 a second of their life; the
//           oldest go when it is full. At 120 frames a second a trail is half as long as it is meant to be, at 240 a quarter.
//           They take 60 points a second now. Below 60 a trail has its whole length, with fewer points: nothing to mend.
//   sway    Effects that sway (sparks, leaves, embers, insects) turn at random after so many frames: four times as often at
//           240, so that they tremble on the spot.
//   wind    The wind of an effect turns the way in which a plant bends by 0 to 2% a frame.
//   waves   The rings that walkers and effects make on water go on by 1/30 s in every frame: at 240 they run away four times as
//           fast as at 60 and are gone in a quarter of the time, at 30 they creep.
//   played  The time played, in the menu and in the save: each frame's whole milliseconds, the rest is lost. A second has 960 of them
//           at 60, 120 and 240 frames, 864 at 144, 720 at 360. (Below 60 it is right to some 3% and left alone.)
//   asleep  A loose body is laid to rest when it has gone less than 5 cm in each of four spans of 16 to 128 frames: after 4 s at
//           60, after 1 s at 240, where even one that creeps at 5 cm a second stops. (Below 60 it is later: left alone.)

#include <string>

namespace framefix::look {

void early();
// The game's frame, on its main thread. part: how much of one of the game's own frames it is, 0: the game counts right by
// itself (Pace); clock: the frames' time so far; step: this one's.
void tick(float part, double clock, float step, bool faster);
void report();
// Diagnostics, for `framefix`: turns the one of this name (or "all") off and on; its state and what it did since the last time.
void turn(const char* name, bool on);
std::string told_and_forgotten();

}  // namespace framefix::look
