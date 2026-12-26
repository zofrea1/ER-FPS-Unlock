// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring's language for the mod's own text (gamelang.cpp). gamelang_init is the FPS Unlock's interface
// (fps-unlock/src/common/gamelang.h); the game's own language is to be followed by gamelang_tick, from the co-op's tick.
void gamelang_tick();

// Hidden test key TestLanguage (diagnostics builds only). NOT PORTED: says so in the log.
void gamelang_test(int id);
