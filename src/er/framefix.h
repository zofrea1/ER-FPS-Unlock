// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what the game counts in frames instead of seconds, so that it goes wrong above (or below) 60 frames a
// second. Each is put right for any rate, and is as the game has it at 60.
//
//   The barrel of Stormveil's Warhawks (10000470 to 10000473). The animation of the throw puts effect 10941 on the bird
//   and throws the barrel 1/30 s later. Two event scripts look on: 10002330 waits for 10941 and then destroys the barrel
//   in the claws, and 10002340 waits for that barrel to be destroyed, which it takes for "shot down", and stops the
//   bird. Each needs a frame or two: at 60 that is just after the throw, above some 72 it is before it, and nothing is
//   thrown at all. The first script hears of 10941 so late now that the throw is out before the second one acts.
//   A bullet's `externalForce` is added to its speed once a frame, whatever the frame's length. Of all the game's
//   bullets only the same barrel has one (rows 4210220 and 4210221): it counts in seconds now.
//   The event scripts' waits in "real frames" (1001[06], 1001[07]): most wait for the next frame or the one after, which
//   is as it should be, but some 25, nearly all in the Land of Shadow, wait for 5 to 119 frames and so for half the time
//   at 120 frames a second. Those are waits in seconds now, at 60 frames each; below 60 only those of 30 frames and more,
//   which are times. The ones of 5 and 10 give the game its frames, after a warp for example, and keep them there.
//
// And four things, only while the game really runs faster or slower than 60 (framebeat.h: from 55 to 65 the hooks leave the
// game's own instructions as they are). Above 60 as Dark Souls III's edition has them:
//   parry  An attack that can be parried tells the enemies around so in every frame while it lasts, and the scripts of those
//          that parry throw their dice each time. If that is 1/30 s as in Dark Souls III: 2 throws at 60, 4 at 120, 8 at
//          240, and a chance of 25% becomes one of 44, 68 or 90%. One signal for each attacker every 1/60 s now. Nothing
//          below 60: the enemies look once a frame, so at 30 there is one throw, told once or twice.
//   stick  A run stops for a moment when the stick turns by more than 45 degrees in a frame. At 120 a quick turn never does,
//          at 30 a slow one does too. The stick is held against where it was 1/60 s before; in a longer frame against a
//          sixtieth's share of the turn.
//   steer  An enemy that stands aside for another one waits by 1/30 s a frame (twice as long at 30), and its way is the mean
//          of its last ten frames (1/6 s at 60, 1/3 s at 30).
//   limp   A body goes limp in 30 frames: half a second at 60, a second at 30.
// More of the kind, by the frame above or below 60: how characters move, the camera and the fights in framefix_move.h.
// And one that ends the game: the memory of the enemies' scripts (CS::CSAiLua) is cleaned every half second, and Lua never
// cleans by itself there. At some 9 MB it finds no more room, nobody catches its error, and it calls exit(1). Commonly there
// is 1 to 1.5 MB in it. But the script of the opponents that fight like a player (goal 29999, 255 rows of NpcThinkParam)
// leaves 0.15 MB with each plan it makes, and now and then it makes one in every frame, for 2 to 3 s (seen with their stamina
// used up). That is 5.4 MB at 60 frames a second and the end of the game at 120 (both seen with Ensha, 26 December 2026). The
// half second is 30 frames at most now, as at 60; and above 6 MB (several of them) it is cleaned at once, in the game's own way.
// Hidden key FrameFixes = false: none of all this, the game as it is.

namespace framefix {

// The game's main thread, before the game runs (framerate::early). Nothing is logged.
void early();
void set_on(bool yes);  // FrameFixes, before early()
// The game's frame, on its main thread: its time, and the frame time that the game waits for. Both in the world's seconds: with
// the game's speed (GameSpeed) in them, for the world's own steps have it.
void tick(float step, float waits);
// The start-up thread: what went in, into the log.
void report();
// Diagnostics: `barrel 0|1` (the fix off and on, for a comparison) and `barrellog N` (the next N barrels' flights);
// `framefix` what those four did since the last time it was asked, `framefix NAME|all 0|1` off and on,
// `scriptmem [0|1]` that memory since the last time, and its mend off and on; `framefix flick N MS` turns the run by itself, N times, in MS each (60).
bool command(const char* line, char* reply, unsigned size);

}  // namespace framefix
