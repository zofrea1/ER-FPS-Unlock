// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// The writer of fulldump.h's dumps, in the launcher's process (launcher.cpp, --dump; diagnostics builds only).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>
#include <psapi.h>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

namespace core::fulldump {

constexpr const wchar_t* kNames = L"er-full-*.dmp";
constexpr size_t kKeep = 2;                              // dumps in the folder, the new one among them
constexpr unsigned long long kSpare = 20ull << 30;       // free space that stays free

// The dumps there, oldest first (their names begin with the time).
inline std::vector<std::wstring> dumps(const std::wstring& folder) {
    std::vector<std::wstring> out;
    WIN32_FIND_DATAW fd{};
    const HANDLE h = FindFirstFileW((folder + L"\\" + kNames).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) out.push_back(folder + L"\\" + fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(out.begin(), out.end());
    return out;
}

// PID TID POINTERS (hex, in the crashed process) FOLDER. 0 written, 1 not, 2 wrong arguments, 3 too little disk space.
inline int write(const wchar_t* pid_text, const wchar_t* tid_text, const wchar_t* pointers, const std::wstring& folder) {
    const DWORD pid = wcstoul(pid_text, nullptr, 10), tid = wcstoul(tid_text, nullptr, 10);
    const DWORD kind = GetFileAttributesW(folder.c_str());
    if (!pid || !tid || kind == INVALID_FILE_ATTRIBUTES || !(kind & FILE_ATTRIBUTE_DIRECTORY)) return 2;
    const HANDLE process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | PROCESS_DUP_HANDLE | PROCESS_SUSPEND_RESUME |
                                           PROCESS_VM_OPERATION, FALSE, pid);
    if (!process) return 1;
    // This program is only ever asked by a game that holds our DLL; nothing else is read by it.
    wchar_t name[MAX_PATH] = {};
    DWORD len = MAX_PATH;
    QueryFullProcessImageNameW(process, 0, name, &len);
    const wchar_t* leaf = wcsrchr(name, L'\\');
    if (!leaf || _wcsicmp(leaf + 1, L"eldenring.exe") != 0) return 2;

    std::vector<std::wstring> old = dumps(folder);
    for (size_t i = 0; i + kKeep <= old.size(); ++i) DeleteFileW(old[i].c_str());
    PROCESS_MEMORY_COUNTERS_EX use{};
    use.cb = sizeof(use);
    GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&use), sizeof(use));
    ULARGE_INTEGER available{};
    // (The committed memory, and as much again as room for the mapped and the graphics card's.)
    if (!GetDiskFreeSpaceExW(folder.c_str(), &available, nullptr, nullptr) ||
        available.QuadPart < 2ull * use.PrivateUsage + kSpare) {
        return 3;
    }
    const HMODULE help = LoadLibraryExW(L"dbghelp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    using WriteFn = BOOL(WINAPI*)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION,
                                  PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);
    const auto write_dump = help ? reinterpret_cast<WriteFn>(GetProcAddress(help, "MiniDumpWriteDump")) : nullptr;
    if (!write_dump) return 1;
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t leaf_name[80];
    swprintf_s(leaf_name, L"\\er-full-%04u%02u%02u-%02u%02u%02u-%lu.dmp", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
               t.wSecond, pid);
    const std::wstring path = folder + leaf_name, part = path + L".part";
    const HANDLE file = CreateFileW(part.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return 1;
    MINIDUMP_EXCEPTION_INFORMATION ex{};
    ex.ThreadId = tid;
    ex.ExceptionPointers = reinterpret_cast<EXCEPTION_POINTERS*>(_wcstoui64(pointers, nullptr, 16));
    ex.ClientPointers = TRUE;
    const auto type = static_cast<MINIDUMP_TYPE>(MiniDumpWithFullMemory | MiniDumpWithFullMemoryInfo | MiniDumpWithHandleData |
                                                 MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules |
                                                 MiniDumpIgnoreInaccessibleMemory);
    const BOOL ok = write_dump(process, pid, file, type, &ex, nullptr, nullptr);
    CloseHandle(file);
    if (!ok || !MoveFileExW(part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(part.c_str());
        return 1;
    }
    return 0;
}

}  // namespace core::fulldump
