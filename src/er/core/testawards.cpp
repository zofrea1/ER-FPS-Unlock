// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1.
// The test runs' achievement swallow (testawards.h).
#include "product.h"
#include "testawards.h"

#include "hook.h"
#include "log.h"
#include "startlog.h"  // its first lines come before the log is open
#include "steamup.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <utility>

namespace core::testawards {
namespace {

// ISteamUserStats, version 012 (what this steam_api64.dll asks Steam for, and its flat accessor's name): the 43 methods
// of version 011, in the same order, and GetAchievementProgressLimits twice behind them. Everything that writes to the
// account is here.
constexpr const char* kAccessor = "SteamAPI_SteamUserStats_v012";
constexpr int kStatsSlots = 45;
struct StatWrite {
    int slot;
    const char* call;
    bool named;       // its first argument is the name of an achievement, a stat or a leaderboard
    uint64_t answer;  // what the caller gets: true; for the leaderboards no call handle (k_uAPICallInvalid)
};
constexpr StatWrite kStatWrites[] = {
    {3, "SetStat (float)", true, 1},  // the compiler turns an overloaded pair round: the float one is first
    {4, "SetStat (int)", true, 1},
    {5, "UpdateAvgRateStat", true, 1},
    {7, "SetAchievement", true, 1},
    {8, "ClearAchievement", true, 1},
    {10, "StoreStats", false, 1},
    {13, "IndicateAchievementProgress", true, 1},
    {21, "ResetAllStats", false, 1},
    {22, "FindOrCreateLeaderboard", true, 0},
    {31, "UploadLeaderboardScore", false, 0},
    {32, "AttachLeaderboardUGC", false, 0},
};
constexpr size_t kStatWriteCount = sizeof(kStatWrites) / sizeof(kStatWrites[0]);

bool g_swallow = false;  // the swallow is asked for (set in DllMain, never cleared)
SRWLOCK g_lock = SRWLOCK_INIT;
void** g_ours = nullptr;    // our copy of the object's method table, its writes replaced
void** g_theirs = nullptr;  // the object's own table
int g_lost = 0;             // times the object was found with another table than ours

template <size_t I>
uint64_t swallowed(void*, const char* name) {
    char text[64] = "";
    if (kStatWrites[I].named) {
        __try {
            strncpy_s(text, name ? name : "(null)", _TRUNCATE);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            strcpy_s(text, "(unreadable)");
        }
    }
    startlog::info(PRODUCT_TAG "TestNoAchievements: swallowed before Steam: %s(%s)", kStatWrites[I].call, text);
    return kStatWrites[I].answer;
}

template <size_t... I>
void replace_writes(void** table, std::index_sequence<I...>) {
    ((table[kStatWrites[I].slot] = reinterpret_cast<void*>(&swallowed<I>)), ...);
}

// A copy of `table` (its methods, and the type information's entry before them); null when it cannot be read.
void** copy_table(void** table) {
    const size_t bytes = (static_cast<size_t>(kStatsSlots) + 1) * sizeof(void*);
    auto* page = static_cast<void**>(VirtualAlloc(nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!page) return nullptr;
    if (!read(reinterpret_cast<uintptr_t>(table - 1), page, bytes)) {
        VirtualFree(page, 0, MEM_RELEASE);
        return nullptr;
    }
    return page + 1;
}

// The module (steamclient64.dll) that holds all the methods of `table`; null when they are not all in one.
HMODULE module_of_all(void** table) {
    HMODULE first = nullptr;
    for (int i = 0; i < kStatsSlots; ++i) {
        uintptr_t fn = 0;
        HMODULE m = nullptr;
        if (!read_ptr(reinterpret_cast<uintptr_t>(table + i), &fn) || !fn ||
            !GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                reinterpret_cast<const char*>(fn), &m) ||
            (first && m != first)) {
            return nullptr;
        }
        first = m;
    }
    return first;
}

// Steam's ISteamUserStats object, the one the game gets (steam_api64.dll keeps one for each user and version); null
// before SteamAPI_Init.
void* steam_stats() {
    const HMODULE api = GetModuleHandleA("steam_api64.dll");
    if (!steam_is_up(api)) return nullptr;  // (asked before that, it would answer null from then on)
    const auto get = reinterpret_cast<void* (*)()>(GetProcAddress(api, kAccessor));
    return get ? get() : nullptr;
}

bool wears_ours(void* object) {
    uintptr_t table = 0;
    return object && g_ours && read_ptr(reinterpret_cast<uintptr_t>(object), &table) &&
           table == reinterpret_cast<uintptr_t>(g_ours);
}

// Puts the layer on, or back on; true once it is. Any thread.
bool arm(const char* where) {
    void* stats = steam_stats();
    if (!stats) return false;
    AcquireSRWLockExclusive(&g_lock);
    bool on = wears_ours(stats);
    if (!on) {
        void** table = nullptr;
        read(reinterpret_cast<uintptr_t>(stats), &table, sizeof(table));
        static bool told = false;
        if (!g_ours) {
            const HMODULE client = table ? module_of_all(table) : nullptr;
            void** copy = client ? copy_table(table) : nullptr;
            if (copy) {
                replace_writes(copy, std::make_index_sequence<kStatWriteCount>());
                g_theirs = table;
                g_ours = copy;
                *static_cast<void***>(stats) = copy;
                on = true;
                char path[MAX_PATH] = "";
                GetModuleFileNameA(client, path, MAX_PATH);
                const char* name = std::strrchr(path, '\\');
                startlog::info(PRODUCT_TAG "TestNoAchievements: STEAM LAYER ARMED (%s): the %zu writes of ISteamUserStats are "
                               "logged and dropped, whoever makes them (its %d methods at %s+%llX)", where,
                               kStatWriteCount, kStatsSlots, name ? name + 1 : path,
                               static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(table) -
                                                               reinterpret_cast<uintptr_t>(client)));
            } else if (!told) {
                told = true;
                startlog::error(PRODUCT_TAG "TestNoAchievements: Steam's ISteamUserStats is not the interface expected (%s): "
                                "its writes are NOT swallowed", where);
            }
        } else if (table == g_theirs) {
            *static_cast<void***>(stats) = g_ours;
            on = true;
            startlog::error(PRODUCT_TAG "TestNoAchievements: Steam's object had its own methods back (%d time(s), found %s): "
                            "swallowed again from here", ++g_lost, where);
        } else if (!told) {
            told = true;
            startlog::error(PRODUCT_TAG "TestNoAchievements: Steam's object has another table than Steam's or ours (%s): its "
                            "writes are NOT swallowed", where);
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
    return on;
}

// A test run whose swallow does not go on ends here: a test unlocks nothing on the account it runs under.
void not_swallowed(const char* why) {
    startlog::error(PRODUCT_TAG "TestNoAchievements: %s. " PRODUCT_NAME " closes the game now", why);
    startlog::flush();
    TerminateProcess(GetCurrentProcess(), 0x0FF1AC);
}

// For a run without the ownership gate (TestStage 1; a gate that could not go in): Steam's object is taken as soon as
// SteamAPI_Init has made it. The gate is first otherwise, or this is; either is before the game writes a stat, which
// takes Steam's answer to RequestCurrentStats and a later SteamAPI_RunCallbacks. Five seconds after Steam is there it has
// to be on, or the game ends.
DWORD WINAPI watch(void*) {
    ULONGLONG up = 0;
    while (!arm("by the watch, as soon as Steam's object was there")) {
        if (!up && steam_is_up(GetModuleHandleA("steam_api64.dll"))) up = GetTickCount64();
        if (up && GetTickCount64() - up > 5000) not_swallowed("Steam is there for five seconds and its layer did not go on");
        Sleep(5);
    }
    return 0;
}

}  // namespace

void start() {
    g_swallow = true;
    startlog::info(PRODUCT_TAG "TestNoAchievements: on: this run's achievement and stat writes are to be swallowed");
    if (const HANDLE t = CreateThread(nullptr, 0, watch, nullptr, 0, nullptr)) CloseHandle(t);
}

void steam(const char* where) {
    if (g_swallow && !arm(where)) not_swallowed("Steam's layer did not go on");
}

void keep() {
    // Steam's object is gone while the game ends: nothing to write to.
    if (g_swallow && steam_stats() && !arm("on a tick")) not_swallowed("Steam's layer is not on");
}

}  // namespace core::testawards
