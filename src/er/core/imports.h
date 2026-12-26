// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1.
#pragma once

// The address of the slot in the game's import table for `name` of `dll`; 0: there is none.
#include <cstdint>

namespace core {
uintptr_t import_slot(const char* dll, const char* name);
}
