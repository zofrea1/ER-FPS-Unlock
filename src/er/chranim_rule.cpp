// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "chranim.h"

#include <cstring>

// The part without the game (tests\chranim_test.cpp).
namespace chranim {

Mode mode_of(const char* text, Mode otherwise, bool* known) {
    static const char* const kNames[] = {"game", "more", "all"};
    for (int i = 0; i < 3; ++i) {
        if (!_stricmp(text, kNames[i])) {
            if (known) *known = true;
            return static_cast<Mode>(i);
        }
    }
    if (known) *known = false;
    return otherwise;
}

bool sound(const Limits& l) {
    for (int i = 0; i < 3; ++i) {
        if (l.every[i] < 1 || l.every[i] > 200 || l.second[i] < 0 || l.second[i] > 200) return false;
        if (!(l.metres[i] > 0.0f && l.metres[i] < 2000.0f)) return false;
    }
    return true;
}

Limits raised(const Limits& games, Mode mode) {
    Limits l = games;
    if (mode != kMore) return l;
    for (int i = 0; i < 3; ++i) l.every[i] *= 3, l.second[i] *= 3, l.metres[i] *= 2.0f;
    return l;
}

}  // namespace chranim
