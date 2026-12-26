// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what the player presses now, for a part of the co-op that has keys of its own (settingsmenu.cpp). As the
// game's own input: nothing while the settings page is open or another window is in front, and in a test with the remote
// control's `pad` and `key` (and with TestOnlyOurInput those alone). Any thread.

#include <cstdint>

namespace player_input {

// Every controller's buttons together, XInput's bits, as the game read them last.
uint16_t pad_buttons();
// A key of the keyboard (a virtual key code).
bool key(int vk);

}  // namespace player_input
