// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// A log line where something is done, the first time it is done. That a hook went in is known at the start and proves nothing: the
// first SkipIntro of Dark Souls III said "skipped" and stood where the game never comes (2026-12-24). Any thread; afterwards it
// costs one look at a byte. Which of our hooks have run at all: `coophooks` (hookwatch.h, diagnostics builds).

#include "log.h"

#include <atomic>

#define LOG_FIRST(...)                                                                              \
    do {                                                                                            \
        static std::atomic<bool> said_{false};                                                      \
        if (!said_.load(std::memory_order_relaxed) && !said_.exchange(true)) LOG_INFO(__VA_ARGS__); \
    } while (0)
