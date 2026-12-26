// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1.
#pragma once

#include "fpsu_buildcfg.h"  // FPSU_DIAGNOSTICS

// PTC_TEST_NO_AWARDS: 1 only in `build_er.bat releasetest`, the build that stands in for a release build in our own
// tests: a release build (FPSU_DIAGNOSTICS 0) with the swallow below compiled in and always on, asked by no INI key. It
// says so in its log's first line (dllmain.cpp). A release build has no swallow at all, so we never start one ourselves:
// a test unlocks nothing on the account it runs under. Nothing else may hang on it.
#ifndef PTC_TEST_NO_AWARDS
#define PTC_TEST_NO_AWARDS 0
#endif
#if PTC_TEST_NO_AWARDS && FPSU_DIAGNOSTICS
#error PTC_TEST_NO_AWARDS is for a build without the diagnostics; those have the key TestNoAchievements
#endif

// Test runs: nothing the run does reaches the account's achievements or stats. Steam's object ISteamUserStats gets a copy of
// its own method table with the writes replaced by a line in the log (no code and no table of the game or of Steam is
// changed). When it does not go on, the game is closed.
namespace core::testawards {

void start();                  // DllMain, once
void steam(const char* where); // right after the game's SteamAPI_Init; nothing without start()
void keep();                   // now and then: still on?

}  // namespace core::testawards
