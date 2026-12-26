// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "product.h"
#include "secondcopy.h"

#include "hook.h"
#include "imports.h"
#include "startlog.h"

#include "refusal.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <string>

namespace core::secondcopy {
namespace {

constexpr const wchar_t* kGameMutex = L"Global\\SekiroMutex";  // the game's own (WinMain; the name is that of the engine's last game)
// Ours, from DllMain until the game has made its own: two starts within a second (dearxan's work lies between the two)
// know of each other. Asked for before the game's, so there is no moment in which neither is there.
constexpr const wchar_t* kStartMutex = PRODUCT_START_MUTEX_W;

HANDLE g_start = nullptr;
bool g_other = false;

using FindWindowFn = HWND(WINAPI*)(LPCWSTR, LPCWSTR);
FindWindowFn g_find = nullptr;

// The box for up to a minute: this process must not stay for good either. MessageBoxTimeoutW is an old, undocumented
// export of user32.dll (ownership.cpp uses it too); without it the log alone says it. With the ten seconds before it,
// it ends well before the ownership check's two minutes are over.
void box(const std::string& text) {
    using BoxFn = int(WINAPI*)(HWND, LPCWSTR, LPCWSTR, UINT, WORD, DWORD);
    const HMODULE user = GetModuleHandleW(L"user32.dll");
    const auto show = user ? reinterpret_cast<BoxFn>(GetProcAddress(user, "MessageBoxTimeoutW")) : nullptr;
    if (!show) return;
    const std::wstring wide(text.begin(), text.end());  // (plain ASCII)
    show(nullptr, wide.c_str(), PRODUCT_NAME_W, MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST, 0, 60000);
}

// The game's one call (WinMain, 0xC91D14 in 2.7.2.0): its mutex was there, so this copy ends when this returns; a window returned comes to
// the front first (SetForegroundWindow at 0xC91D27).
HWND WINAPI hk_find_window(LPCWSTR cls, LPCWSTR title) {
    if (IS_INTRESOURCE(cls)) return g_find(cls, title);  // (not that call: it names a class)
    startlog::info(PRODUCT_TAG "A second copy of the game: another one runs, and the game lets only one run on a PC. This copy "
                   "ends now; it has opened no save");
    // The other copy may be starting (its window comes after some seconds) or busy: ten seconds for a window that answers.
    const ULONGLONG until = GetTickCount64() + 10000;
    do {
        const HWND w = g_find(cls, nullptr);  // by its class alone, whatever the window's title is
        if (w && !IsHungAppWindow(w)) {
            startlog::info(PRODUCT_TAG "The other copy's window comes to the front");
            if (IsIconic(w)) ShowWindowAsync(w, SW_RESTORE);
            return w;
        }
        Sleep(100);
    } while (GetTickCount64() < until);
    startlog::error(PRODUCT_TAG "The other copy has no window, or one that does not answer: a message box says what to do");
    box(refusal::second_copy_text());
    return nullptr;
}

}  // namespace

void install() {
    g_start = CreateMutexW(nullptr, FALSE, kStartMutex);
    // (Denied: another user's, so it is there.)
    g_other = GetLastError() == (g_start ? ERROR_ALREADY_EXISTS : ERROR_ACCESS_DENIED);
    if (const HANDLE game = OpenMutexW(SYNCHRONIZE, FALSE, kGameMutex)) {
        g_other = true;
        CloseHandle(game);
    } else if (GetLastError() == ERROR_ACCESS_DENIED) {
        g_other = true;
    }
    if (g_other) {
        startlog::info(PRODUCT_TAG "Another copy of the game runs, or is starting: this one writes a log of its own "
                       "(" PRODUCT_SECOND_LOG "), so the other's is kept");
    }
    uintptr_t old = 0;
    const uintptr_t slot = import_slot("USER32.dll", "FindWindowW");
    if (!slot || !core::read_ptr(slot, &old) || !old) {
        startlog::info(PRODUCT_TAG "A second start of the game will say nothing: the game's import of FindWindowW was not found");
        return;
    }
    g_find = reinterpret_cast<FindWindowFn>(old);
    if (!core::swap_pointer_abs(slot, old, reinterpret_cast<const void*>(&hk_find_window))) {
        startlog::info(PRODUCT_TAG "A second start of the game will say nothing: the game's import of FindWindowW could not be "
                       "changed (%s)", core::last_error());
    }
}

bool other_running() { return g_other; }

void passed() {
    if (g_start) {
        CloseHandle(g_start);
        g_start = nullptr;
    }
    if (g_other) {
        startlog::info(PRODUCT_TAG "This copy is the one that plays: the other one was closing, or began a moment "
                       "later. Its log stays " PRODUCT_SECOND_LOG);
    }
}

}  // namespace core::secondcopy
