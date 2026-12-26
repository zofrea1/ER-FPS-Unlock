// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Dark Souls III only (no Dark Souls 1 twin). The ownership check (the port's decision D9.4).
//
// Dark Souls III's executable is wrapped by SteamStub, whose start-up asks Steam whether the signed-in account owns
// the game. dearxan switches that question off on its way to the game's entry point (it has to rewrite SteamStub's
// header to neuter Arxan), so a run with the co-op on would start on any copy. The co-op must never run on a copy
// the account does not own, so it asks Steam itself, through the game's own steam_api64.dll:
//   ISteamUtils::GetAppID() is Dark Souls III's (374320), ISteamApps::BIsSubscribed() and
//   ISteamApps::BIsSubscribedApp(374320) both say yes.
// The gate: the game's import of SteamAPI_Init is swapped at dearxan's callback (the game's entry point). The game
// calls it once, on its main thread, early in WinMain (0xEF2CCA); right after Steam's own function has answered, on
// that thread and before the game goes on, the question is asked.
//   - Owned: `passed` is called there (extension.cpp: the co-op's early hooks, the host's), then the game goes on.
//   - Not owned, or Steam did not start: a line in the log, a message box, and the game is closed by this DLL.
// Nothing of the co-op beyond the FromSoftware server cut-off and the save guard is in the game before the pass.
// When the gate could not be hooked, or the game never reaches its Steam start, wait() asks from the caller's thread
// as soon as Steam answers, and closes the game the same way when it does not within the time given.
//
// Family Sharing: Steam answers yes for a library the account may play; that is Steam's own rule and is kept.
// The game's own questions about its DLC go to Steam and are never answered by the co-op (has_dlc asks beside them).

#include <cstdint>

namespace core::ownership {

// dearxan's callback. `fake_not_owned` (diagnostics builds, TestRefusal = notowned): Steam's answer counts as "no".
// False when the import could not be swapped (why()); wait() then asks by itself.
bool install_gate(uint32_t app_id, bool fake_not_owned, void (*passed)());
const char* why();

// Any thread but the game's main one: waits up to `ms` for the gate's pass. Without a gate it asks Steam itself every
// 100 ms. With no answer after `ms` it asks one last time and closes the game as for "not owned". It only returns
// true: a run goes on owned or not at all. `passed` runs on the caller's thread when this function got the answer.
bool wait(uint32_t ms);

// True once Steam has said the account owns the game.
bool owned();

// The account has the DLC `app` and its files are here, by Steam's word, asked as the game asks it (0xE9F1D0 and
// 0xE9F360): ISteamApps::BIsSubscribedApp, and only on its yes BIsDlcInstalled. For what the co-op itself would load
// (places.h). False from Steam only: with no answer (no interface) the DLC counts as there. The game's own thread.
bool has_dlc(uint32_t app);

}  // namespace core::ownership
