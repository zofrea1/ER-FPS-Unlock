// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the frame rate and what belongs to it. The INI's [FPSUnlock] section and the settings page's "Frame rate"
// page. Where the game does these things was found by uberhalit's Elden Ring FPS Unlocker and More (MIT, NOTICE.md);
// the code here is our own.
//
//   MaxFPS                 the frame time the game waits for (its flipper's, 1/60 s in its own code). The game measures
//                          its steps, so it runs at the right speed at any rate.
//   FullscreenRefreshRate  the rate the game asks the display for in fullscreen: 60 Hz in its own code, in two places
//                          (the start's swap chain, a later change of the display mode).
//   VSync                  off: frames are shown without waiting for the display.
//   FasterLoads            loadspeed.h: loading screens hold no frame back.
//   FieldOfView            percent of the game camera's own.
//   GameSpeed              percent; the game's own in a session, whatever is set: the others' games run at theirs.
//   DistantAnimations      chranim.h: characters far away, and in a crowd, that the game moves in only some frames.
//   GoldenEyesRuneArc      goldeneyes.h: its key and its row are here, as the page and the INI section are one.

#include <cstdint>

namespace framerate {

// Reads the INI and puts the hooks in: the game's main thread before it makes its window (dllmain.cpp, early()). Nothing is
// logged (there may be no log yet).
void early(const wchar_t* dll_path);
// The start-up thread: what early() did, into the log; and the page (when there is one).
void install(bool page);
// The game's frame, on its main thread. `session`: we play with others, or are on our way to them.
void tick(bool session);
// The sync interval of a present, from the game's.
uint32_t interval(uint32_t games);
// Diagnostics: `fps`, `fps N` and the other keys by their names. False: not one of ours.
bool command(const char* line, char* reply, unsigned size);

}  // namespace framerate
