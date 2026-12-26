// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring (as Dark Souls III): the bytes the FromSoftware cut-off's layer 2 (cutoff.h) put into the game's code, compared every
// few seconds and put back when they changed. Arxan repairs its executable's code: dearxan stops that, but on Dark Souls
// Remastered three of 131 patches were put back all the same.

#include <cstddef>
#include <cstdint>

namespace core::bytekeep {

// Takes the `n` bytes (32 at the most) that are at `rva` now, right after a patch or a detour went in there, as the
// ones to keep. `what` names the place for the log. False: no room or not readable.
bool keep(uintptr_t rva, size_t n, const char* what);

// Compares every place and puts back what changed, each time with a line in the log (the first five of a place, then
// every hundredth). The name of a place whose bytes changed and could not be put back; nullptr: all are in.
const char* check();

int kept();      // places
int put_back();  // times bytes were put back so far

}  // namespace core::bytekeep
