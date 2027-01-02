// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "eac.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>

#include <cwchar>

namespace core::eac {
namespace {

constexpr const wchar_t* kBootstrapper = L"start_protected_game.exe";

// A module of the anti-cheat: EasyAntiCheat*.dll, eac*.dll (its client and its launcher's helper). The game's own
// folder has none it loads by itself.
bool anti_cheat_module(const wchar_t* name) {
    return _wcsnicmp(name, L"EasyAntiCheat", 13) == 0 || _wcsnicmp(name, L"eac", 3) == 0;
}

std::string narrow(const wchar_t* s) {
    char out[MAX_PATH * 3] = {};
    WideCharToMultiByte(CP_UTF8, 0, s, -1, out, sizeof(out), nullptr, nullptr);
    return out;
}

// The file name of the process that started this one, while it still runs under the same id. (An id is used again after
// its process ended: a parent younger than its child is another process.)
bool parent_name(wchar_t* out, size_t size, DWORD* id) {
    const DWORD self = GetCurrentProcessId();
    DWORD parent = 0;
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof(e);
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e)) {
        if (e.th32ProcessID == self) parent = e.th32ParentProcessID;
    }
    bool found = false;
    e.dwSize = sizeof(e);
    for (BOOL ok = parent ? Process32FirstW(snap, &e) : FALSE; ok; ok = Process32NextW(snap, &e)) {
        if (e.th32ProcessID != parent) continue;
        wcsncpy_s(out, size, e.szExeFile, _TRUNCATE);
        found = true;
        break;
    }
    CloseHandle(snap);
    *id = parent;
    if (!found) return false;
    FILETIME born{}, mine{}, ignored{};
    const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, parent);
    if (p) {
        const bool times = GetProcessTimes(p, &born, &ignored, &ignored, &ignored) &&
                           GetProcessTimes(GetCurrentProcess(), &mine, &ignored, &ignored, &ignored);
        CloseHandle(p);
        if (times && CompareFileTime(&born, &mine) > 0) return false;
    }
    return true;
}

}  // namespace

bool protected_start(std::string* why, unsigned long our_launcher) {
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
    if (snap != INVALID_HANDLE_VALUE) {
        MODULEENTRY32W m{};
        m.dwSize = sizeof(m);
        for (BOOL ok = Module32FirstW(snap, &m); ok; ok = Module32NextW(snap, &m)) {
            if (!anti_cheat_module(m.szModule)) continue;
            if (why) *why = "Easy Anti-Cheat is in this process (" + narrow(m.szModule) + ")";
            CloseHandle(snap);
            return true;
        }
        CloseHandle(snap);
    }
    wchar_t parent[MAX_PATH] = {};
    DWORD id = 0;
    if (parent_name(parent, MAX_PATH, &id) && _wcsicmp(parent, kBootstrapper) == 0 && (!our_launcher || id != our_launcher)) {
        if (why) *why = "the game was started by start_protected_game.exe, with Easy Anti-Cheat";
        return true;
    }
    return false;
}

bool bootstrapper_runs() {
    bool runs = false;
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof(e);
    for (BOOL ok = Process32FirstW(snap, &e); ok && !runs; ok = Process32NextW(snap, &e)) {
        runs = _wcsicmp(e.szExeFile, kBootstrapper) == 0 && e.th32ProcessID != GetCurrentProcessId();
    }
    CloseHandle(snap);
    return runs;
}

}  // namespace core::eac
