// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: whether steam_api64.dll is connected to Steam, so that its interfaces may be asked for (the flat accessors,
// SteamAPI_SteamUserStats_v012 and its like). Asked too early, an accessor answers null for the rest of the run: each one
// keeps its answer until the library's counter changes, and SteamAPI_Init raises the counter (0x5E9B) before it connects
// (0x5F8A). A thread that asks every few milliseconds hits that gap: the first boot of the ladder (2026-12-23) ran
// without the achievement swallow because of it. The user's handle is stored last, so it is the sign.
// `api`: steam_api64.dll. Any thread.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>

namespace core {

inline bool steam_is_up(HMODULE api) {
    using HandleFn = int32_t(__cdecl*)();
    const auto user = api ? reinterpret_cast<HandleFn>(GetProcAddress(api, "SteamAPI_GetHSteamUser")) : nullptr;
    const auto pipe = api ? reinterpret_cast<HandleFn>(GetProcAddress(api, "SteamAPI_GetHSteamPipe")) : nullptr;
    return user && pipe && user() != 0 && pipe() != 0;
}

}  // namespace core
