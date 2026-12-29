// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
//
// The ownership check (ownership.h). The game's steam_api64.dll exports Steam's flat API: the interfaces' accessors with
// their versions in their names (SteamAPI_SteamApps_v008, SteamAPI_SteamUtils_v010) and a function for each method, so no
// method table is counted through here. It is looked up by name: with another steam_api64.dll that lacks one of them there
// is no answer, and without an answer the game is closed.
#include "product.h"
#include "ownership.h"

#include "hook.h"
#include "startlog.h"
#include "steamup.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstring>

namespace core::ownership {
namespace {

constexpr uint32_t kEldenRing = 1245620;

using InitFn = bool(__cdecl*)();
InitFn g_init = nullptr;
void (*g_passed)() = nullptr;
uint32_t g_app = kEldenRing;
bool g_fake = false;
std::atomic<bool> g_owned{false};
SRWLOCK g_lock = SRWLOCK_INIT;      // one asker at a time: the game's thread (the gate) or wait()'s
bool g_gate_in = false;
HANDLE g_done = nullptr;            // set once the gate has passed
char g_why[200] = {};

// The game's import slot of steam_api64.dll's `name` (0: not imported), from the image's headers.
uintptr_t import_slot(const char* name) {
    const uintptr_t base = core::image();
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress || !dir.Size) return 0;
    const auto* desc = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
    for (; desc->Name; ++desc) {
        if (_stricmp(reinterpret_cast<const char*>(base + desc->Name), "steam_api64.dll") != 0) continue;
        if (!desc->OriginalFirstThunk) continue;
        const auto* names = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + desc->OriginalFirstThunk);
        const auto* slots = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + desc->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++slots) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            const auto* by_name = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
            if (std::strcmp(by_name->Name, name) == 0) return reinterpret_cast<uintptr_t>(slots);
        }
    }
    return 0;
}

[[noreturn]] void close_game(const char* log_why, const wchar_t* box_text) {
    startlog::error(PRODUCT_TAG "OWNERSHIP: %s. " PRODUCT_NAME " is OFF and closes the game now", log_why);
    startlog::flush();
    // Told to the player for 30 s at most (MessageBoxTimeoutW is an old, undocumented export of user32.dll: without
    // it the game closes without the box), then the process ends.
    if (const HMODULE user = LoadLibraryW(L"user32.dll")) {
        using BoxFn = int(WINAPI*)(HWND, LPCWSTR, LPCWSTR, UINT, WORD, DWORD);
        if (const auto box = reinterpret_cast<BoxFn>(GetProcAddress(user, "MessageBoxTimeoutW"))) {
            box(nullptr, box_text, PRODUCT_NAME_W, MB_OK | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST, 0,
                30000);
        }
    }
    TerminateProcess(GetCurrentProcess(), 0x0FF110);
    for (;;) Sleep(1000);
}

[[noreturn]] void close_not_owned(const char* log_why) {
    close_game(log_why,
               PRODUCT_NAME_W L" is off, and has closed the game:\n\nSteam says the signed-in account does not own "
               L"Elden Ring. " PRODUCT_NAME_W L" only runs on a copy of the game that the Steam account owns.\n\nSee "
               PRODUCT_LOG_W L" in the " PRODUCT_FOLDER_W L" folder.");
}

[[noreturn]] void close_no_answer(const char* log_why) {
    close_game(log_why,
               PRODUCT_NAME_W L" is off, and has closed the game:\n\nSteam did not answer whether the signed-in "
               L"account owns Elden Ring. Start Steam, sign in, and start " PRODUCT_THE_W L" again. If you have the game from your Steam "
               L"Family, somebody else may be playing it now.\n\nSee "
               PRODUCT_LOG_W L" in the " PRODUCT_FOLDER_W L" folder.");
}

enum class Answer { none, yes, no };

// Steam's answer now. none: Steam's interfaces are not there (yet).
Answer ask(char* detail, size_t size) {
    const HMODULE api = GetModuleHandleW(L"steam_api64.dll");
    if (!steam_is_up(api)) return Answer::none;  // (asked before that, its interfaces would stay away)
    using AccessorFn = void*(__cdecl*)();
    using AppIdFn = uint32_t(__cdecl*)(void*);
    using SubscribedFn = bool(__cdecl*)(void*);
    using SubscribedAppFn = bool(__cdecl*)(void*, uint32_t);
    const auto apps_fn = reinterpret_cast<AccessorFn>(GetProcAddress(api, "SteamAPI_SteamApps_v008"));
    const auto utils_fn = reinterpret_cast<AccessorFn>(GetProcAddress(api, "SteamAPI_SteamUtils_v010"));
    const auto app_id_fn = reinterpret_cast<AppIdFn>(GetProcAddress(api, "SteamAPI_ISteamUtils_GetAppID"));
    const auto subscribed_fn = reinterpret_cast<SubscribedFn>(GetProcAddress(api, "SteamAPI_ISteamApps_BIsSubscribed"));
    const auto subscribed_app_fn =
        reinterpret_cast<SubscribedAppFn>(GetProcAddress(api, "SteamAPI_ISteamApps_BIsSubscribedApp"));
    if (!apps_fn || !utils_fn || !app_id_fn || !subscribed_fn || !subscribed_app_fn) return Answer::none;
    void* apps = apps_fn();
    void* utils = utils_fn();
    if (!apps || !utils) return Answer::none;
    const uint32_t app = app_id_fn(utils);
    const bool subscribed = subscribed_fn(apps);
    const bool subscribed_app = subscribed_app_fn(apps, g_app);
    std::snprintf(detail, size, "the game runs as Steam app %u; subscribed to it: %s; subscribed to app %u: %s%s", app,
                  subscribed ? "yes" : "NO", g_app, subscribed_app ? "yes" : "NO",
                  g_fake ? "; TestRefusal = notowned: counted as NO" : "");
    return app == g_app && subscribed && subscribed_app && !g_fake ? Answer::yes : Answer::no;
}

// For the log alone, after the answer: whose licence it is (Steam Families lends games), as yes or no, never an id.
void tell_licence() {
    const HMODULE api = GetModuleHandleW(L"steam_api64.dll");
    using AccessorFn = void*(__cdecl*)();
    using SubscribedFn = bool(__cdecl*)(void*);
    using AppFn = bool(__cdecl*)(void*, uint32_t);
    using IdFn = uint64_t(__cdecl*)(void*);
    const auto apps_fn = reinterpret_cast<AccessorFn>(GetProcAddress(api, "SteamAPI_SteamApps_v008"));
    const auto user_fn = reinterpret_cast<AccessorFn>(GetProcAddress(api, "SteamAPI_SteamUser_v021"));
    const auto shared_fn = reinterpret_cast<SubscribedFn>(GetProcAddress(api, "SteamAPI_ISteamApps_BIsSubscribedFromFamilySharing"));
    const auto owner_fn = reinterpret_cast<IdFn>(GetProcAddress(api, "SteamAPI_ISteamApps_GetAppOwner"));
    const auto self_fn = reinterpret_cast<IdFn>(GetProcAddress(api, "SteamAPI_ISteamUser_GetSteamID"));
    const auto app_fn = reinterpret_cast<AppFn>(GetProcAddress(api, "SteamAPI_ISteamApps_BIsSubscribedApp"));
    const auto dlc_fn = reinterpret_cast<AppFn>(GetProcAddress(api, "SteamAPI_ISteamApps_BIsDlcInstalled"));
    void* apps = apps_fn ? apps_fn() : nullptr;
    void* user = user_fn ? user_fn() : nullptr;
    if (!apps || !user || !shared_fn || !owner_fn || !self_fn || !app_fn || !dlc_fn) return;
    startlog::info(PRODUCT_TAG "Ownership: lent by another account (Steam Families): %s; the licence's owner is the signed-in "
                   "account: %s; subscribed to the DLC (2778580): %s, installed: %s", shared_fn(apps) ? "yes" : "no",
                   owner_fn(apps) == self_fn(user) ? "yes" : "no", app_fn(apps, 2778580) ? "yes" : "no",
                   dlc_fn(apps, 2778580) ? "yes" : "no");
}

void pass(const char* detail, const char* where) {
    startlog::info(PRODUCT_TAG "Ownership: Steam says the signed-in account owns Elden Ring (%s; asked %s)", detail, where);
    tell_licence();
    g_owned.store(true, std::memory_order_release);
    if (g_passed) g_passed();
    if (g_done) SetEvent(g_done);
}

// Asks once and acts on the answer, under the lock: true when owned. `final`: no answer closes the game too.
bool decide(const char* where, bool final, const char* no_answer_why) {
    AcquireSRWLockExclusive(&g_lock);
    if (!g_owned.load(std::memory_order_acquire)) {
        char detail[200] = {};
        const Answer a = ask(detail, sizeof(detail));
        if (a == Answer::yes) {
            pass(detail, where);
        } else if (a == Answer::no) {
            char why[320];
            std::snprintf(why, sizeof(why), "Steam says the signed-in account does NOT own Elden Ring (%s)", detail);
            close_not_owned(why);
        } else if (final) {
            close_no_answer(no_answer_why);
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
    return g_owned.load(std::memory_order_acquire);
}

// The game's own call of SteamAPI_Init (WinMain, its main thread).
bool __cdecl hk_init() {
    const bool started = g_init();
    if (g_owned.load(std::memory_order_acquire)) return started;
    if (!started) {
        close_no_answer("Steam did not start for the game (SteamAPI_Init answered false: Steam is not running, or not "
                        "signed in, or no copy of a Steam Family is free), so nobody can say whether the account owns Elden Ring");
    }
    decide("right after the game's SteamAPI_Init, before the game goes on", true,
           "Steam started for the game, but its ISteamApps and ISteamUtils interfaces are not there, so nobody can say "
           "whether the account owns Elden Ring");
    return started;
}

}  // namespace

bool install_gate(uint32_t app_id, bool fake_not_owned, void (*passed)()) {
    g_app = app_id ? app_id : kEldenRing;
    g_fake = fake_not_owned;
    g_passed = passed;
    if (!g_done) g_done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    const HMODULE api = GetModuleHandleW(L"steam_api64.dll");
    const uintptr_t slot = import_slot("SteamAPI_Init");
    const auto real = api ? reinterpret_cast<uintptr_t>(GetProcAddress(api, "SteamAPI_Init")) : 0;
    if (!slot || !real) {
        std::snprintf(g_why, sizeof(g_why), "the game's import of SteamAPI_Init was not found");
        return false;
    }
    uintptr_t old = 0;
    if (!core::swap_pointer_abs(slot, real, reinterpret_cast<const void*>(&hk_init), &old)) {
        std::snprintf(g_why, sizeof(g_why), "the game's import of SteamAPI_Init could not be hooked (%s)",
                      core::last_error());
        return false;
    }
    g_init = reinterpret_cast<InitFn>(old);
    g_gate_in = true;
    startlog::info(PRODUCT_TAG "Ownership: the gate is in (the game's SteamAPI_Init import, slot eldenring+%llX): Steam is "
                   "asked whether the account owns the game before anything of " PRODUCT_THE " starts",
                   static_cast<unsigned long long>(slot - core::image()));
    return true;
}

const char* why() { return g_why; }

bool wait(uint32_t ms) {
    char no_answer[200];
    std::snprintf(no_answer, sizeof(no_answer), "Steam has not answered whether the account owns Elden Ring after %u s "
                  "(the game did not start Steam, or Steam's interfaces never came up)", ms / 1000);
    const ULONGLONG start = GetTickCount64();
    if (g_gate_in && g_done) {
        // The gate answers on the game's thread, within the game's first second; its event is set when `passed` (the
        // co-op's early hooks) is through. Ten seconds are left to it alone, so that nothing is asked from this
        // thread while Steam starts on the game's.
        if (WaitForSingleObject(g_done, ms < 10000 ? ms : 10000) == WAIT_OBJECT_0) return true;
    }
    // No gate, or the game was past its SteamAPI_Init when the gate went in: asked from here as soon as Steam's
    // interfaces are up.
    while (GetTickCount64() - start < ms) {
        if (decide("from the start-up thread: the gate on the game's SteamAPI_Init has not answered", false, "")) {
            return true;
        }
        Sleep(100);
    }
    decide("from the start-up thread: the gate on the game's SteamAPI_Init had not answered", true, no_answer);
    return true;  // decide() closes the game otherwise
}

bool owned() { return g_owned.load(std::memory_order_acquire); }

bool has_dlc(uint32_t app) {
    const HMODULE api = GetModuleHandleW(L"steam_api64.dll");
    if (!api) return true;
    using AccessorFn = void*(__cdecl*)();
    using AppFn = bool(__cdecl*)(void*, uint32_t);
    const auto apps_fn = reinterpret_cast<AccessorFn>(GetProcAddress(api, "SteamAPI_SteamApps_v008"));
    const auto subscribed = reinterpret_cast<AppFn>(GetProcAddress(api, "SteamAPI_ISteamApps_BIsSubscribedApp"));
    const auto installed = reinterpret_cast<AppFn>(GetProcAddress(api, "SteamAPI_ISteamApps_BIsDlcInstalled"));
    void* apps = apps_fn ? apps_fn() : nullptr;
    if (!apps || !subscribed || !installed) return true;
    return subscribed(apps, app) && installed(apps, app);
}

}  // namespace core::ownership
