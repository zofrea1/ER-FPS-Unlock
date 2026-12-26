// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Diagnostics builds: which of our hooks have run. That a hook went in says only that the bytes were the expected ones. The
// first SkipIntro of Dark Souls III stood in a twin of the title's step that the game never runs, and the log said "skipped".
//
// build_er.bat puts this header before every source of a diagnostics build (/FI, with PTC_WATCH_HOOKS). There hook.h's functions first
// pass the game through a few instructions that note the hook as run, then to our function as ever. The note is one byte,
// written at the first run only: afterwards a hook that runs many thousand times a second costs one look at a byte that nobody writes.
// The command `coophooks` (remote.cpp) lists those that have not run, by their names in addresses.txt. A release build has none of it.
// Not in the list: changes of the code itself (patch). Nothing of ours runs there; the report names them apart.

#include "hook.h"

namespace core {

// hook.h's, watched.
bool watched_mid_hook(uintptr_t rva, const uint8_t* expect, size_t n, MidFn fn);
void* watched_detour(uintptr_t rva, const uint8_t* expect, size_t n, void* hook);
void* watched_detour_abs(uintptr_t addr, const uint8_t* expect, size_t n, void* hook);
bool watched_redirect_call(uintptr_t site, uintptr_t target, const void* fn, uintptr_t* old = nullptr);
bool watched_swap_pointer(uintptr_t slot, uintptr_t expect, const void* value, uintptr_t* old = nullptr);
bool watched_swap_pointer_abs(uintptr_t slot, uintptr_t expect, const void* value, uintptr_t* old = nullptr);
bool watched_patch(uintptr_t rva, const void* expect, const void* repl, size_t n);

namespace hookwatch {
// Code that notes the hook of place `i` as run and goes on to `fn`, every register as it was (the flags aside, which mean
// nothing at a function's first instruction). `fn` itself when there is no room. tests/er/hookwatch_test.cpp runs it.
const void* through(const void* fn, int i);
bool ran(int i);
// To the log: how many hooks have run, which ran for the first time since the last report, which have not run yet, and the
// code changes. `all`: every hook that has run, too. The first line is `out` as well.
void report(bool all, char* out, size_t size);
}  // namespace hookwatch

}  // namespace core

#ifdef PTC_WATCH_HOOKS
#define mid_hook watched_mid_hook
#define detour watched_detour
#define detour_abs watched_detour_abs
#define redirect_call watched_redirect_call
#define swap_pointer watched_swap_pointer
#define swap_pointer_abs watched_swap_pointer_abs
#define patch watched_patch
#endif
