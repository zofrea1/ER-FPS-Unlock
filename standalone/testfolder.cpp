// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "testfolder.h"

#include "core/hook.h"
#include "core/imports.h"
#include "core/startlog.h"
#include "settings.h"

#include <cwchar>

namespace testfolder {
namespace {

constexpr int kAppData = 0x001A, kFolder = 0xFF;  // CSIDL_APPDATA; the flags above the number do not matter here
wchar_t g_folder[MAX_PATH] = {};

using FolderFn = HRESULT(WINAPI*)(HWND, int, HANDLE, DWORD, LPWSTR);
FolderFn g_real = nullptr;

HRESULT WINAPI hk_folder(HWND window, int which, HANDLE token, DWORD flags, LPWSTR out) {
    if ((which & kFolder) != kAppData || !out) return g_real(window, which, token, flags, out);
    wcscpy_s(out, MAX_PATH, g_folder);
    core::startlog::info("TestFolder: the game's application data folder is %ls", g_folder);
    return S_OK;
}

}  // namespace

std::string install(HMODULE dll) {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(dll, path, MAX_PATH);
    std::string asked;
    settings_read_keys(path, [&asked](const std::string& key, const std::string& value) {
        if (key == "testfolder") asked = value;
    });
    if (!asked.empty()) {
        MultiByteToWideChar(CP_UTF8, 0, asked.c_str(), -1, g_folder, MAX_PATH - 1);
    } else {
        wcscpy_s(g_folder, path);
        wchar_t* slash = std::wcsrchr(g_folder, L'\\');
        if (!slash || slash - g_folder > MAX_PATH - 16) return "a test build's own folder has too long a path";
        wcscpy_s(slash + 1, MAX_PATH - (slash + 1 - g_folder), L"TestFolder");
    }
    CreateDirectoryW(g_folder, nullptr);
    const DWORD is = GetFileAttributesW(g_folder);
    if (is == INVALID_FILE_ATTRIBUTES || !(is & FILE_ATTRIBUTE_DIRECTORY)) return "a test build's own folder could not be made";
    const uintptr_t slot = core::import_slot("SHELL32.dll", "SHGetFolderPathW");
    uintptr_t old = 0;
    if (!slot || !core::read_ptr(slot, &old) || !old) return "a test build must keep off your saves, and the game's question for their folder was not found";
    g_real = reinterpret_cast<FolderFn>(old);
    if (!core::swap_pointer_abs(slot, old, reinterpret_cast<const void*>(&hk_folder))) {
        return "a test build must keep off your saves, and the game's question for their folder could not be answered by it";
    }
    core::startlog::info("TestFolder: a test build: the game's saves and settings are in %ls", g_folder);
    return {};
}

}  // namespace testfolder
