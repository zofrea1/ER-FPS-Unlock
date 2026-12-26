// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// What the frame rate's part asks about the game. By itself: standalone/gamestate.cpp. A mod that bundles the FPS Unlock and
// knows more of the game answers from what it knows.
namespace core::gamestate {

double now();       // seconds, from some start
bool in_game();     // the player's character is there
bool loading();     // the world is being changed for another one, or is about to be
bool in_company();  // other players are in the world: the game's own speed and its own waits hold

}  // namespace core::gamestate
