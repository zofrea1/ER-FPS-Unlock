// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Another mod's DLL that changes the game's code while the game runs. Some take the right to run away from the page for as long as they write
// (PAGE_READWRITE, where PAGE_EXECUTE_READWRITE is meant): a thread of the game that comes through in those microseconds ends the game with an
// access violation. Seen with Elden Ring Reforged's DLL, which changes many places about two seconds after the start (one start in four).
//
// So a thread that meets a page of the game's code which cannot run just now waits until it can, and goes on where it was. Nothing is hooked,
// and no call of anybody's is changed: this acts only where the game would end otherwise.

#include <cstdint>

namespace core::codepages {

// Once, as early as possible. Behind every handler that is there already: a hook library that does the same on purpose sees its own first.
bool watch();
// The same for any code (the tests).
bool watch(uintptr_t from, uintptr_t to);
// How many times a thread has waited so far.
unsigned waited();

}  // namespace core::codepages
