// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
//
// PrepareToCoop-ER.exe: starts Elden Ring with Prepare to Co-op (launch.h says how the two speak).
//
//   1. eldenring.exe is started as it is, held before its first instruction. Easy Anti-Cheat is left out by that alone:
//      only start_protected_game.exe starts it. No file of the game or of the anti-cheat is changed, and a normal start
//      from Steam stays what it was.
//   2. PrepareToCoop\er_prepare_to_coop.dll is loaded into it. Its DllMain cuts the process off from FromSoftware's
//      servers and gives it a save of its own, and says so.
//   3. Only then the game goes on. In every other case the process this launcher has made is ended, and a box says why.
//
//   PrepareToCoop-ER.exe [--game PATH] [--result FILE]
//     --game     eldenring.exe or its folder. Without it: beside this file, one folder up, then where Steam has it.
//     --result   for scripts (er-harness.ps1): no box; FILE gets one line, "started PID" or "failed WHY".
//   PrepareToCoop-ER.exe --say WORD
//     Only a box, for a game that the DLL has just ended (refusal.h, said_text). Nothing is started.
//   PrepareToCoop-ER.exe --dump PID TID POINTERS FOLDER      (diagnostics builds only)
//     Writes the crashed game's whole memory (coop/fulldump.h).
#include "product.h"
#include "core/eac.h"
#include "core/fulldump_write.h"
#include "fpsu_buildcfg.h"
#include "launch.h"
#include "refusal.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>

#include <cstdio>
#include <string>

namespace {

constexpr const wchar_t* kGame = L"eldenring.exe";
constexpr const wchar_t* kDll = PRODUCT_DLL_PATH_W;
constexpr const wchar_t* kAppId = L"1245620";
constexpr DWORD kWaitMs = 120000;  // for the DLL's word: seconds as a rule; a slow disk or a virus scanner takes longer

std::wstring g_result;  // --result

std::string utf8(const std::wstring& s) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    if (n) WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &out[0], n, nullptr, nullptr);
    return out;
}

std::wstring wide(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    if (n) MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &out[0], n);
    return out;
}

void write_result(const std::string& line) {
    if (g_result.empty()) return;
    const HANDLE f = CreateFileW(g_result.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
                                 FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD wrote = 0;
    WriteFile(f, line.data(), static_cast<DWORD>(line.size()), &wrote, nullptr);
    CloseHandle(f);
}

// The end of a start that did not come about. `text`: the box; `why`: the script's line.
int fail(const std::string& why, const std::string& text) {
    if (!g_result.empty()) {
        write_result("failed " + why + "\n");
    } else {
        MessageBoxW(nullptr, wide(text).c_str(), PRODUCT_NAME_W, MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
    }
    return 1;
}
int fail_plain(const std::string& why, const std::string& fix) {
    return fail(why, "Elden Ring was not started.\n\nWhy: " + why + "." + (fix.empty() ? "" : "\n\n" + fix + "."));
}

bool is_file(const std::wstring& path) {
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring folder_of(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : path.substr(0, slash);
}

std::wstring full_path(const std::wstring& path) {
    std::wstring out(32768, L'\0');
    const DWORD n = GetFullPathNameW(path.c_str(), static_cast<DWORD>(out.size()), &out[0], nullptr);
    out.resize(n && n < out.size() ? n : 0);
    return out.empty() ? path : out;
}

std::wstring self_path() {
    std::wstring out(32768, L'\0');
    out.resize(GetModuleFileNameW(nullptr, &out[0], static_cast<DWORD>(out.size())));
    return out;
}

// Where Steam has installed the game: its entry in Windows' list of programs.
std::wstring steam_install() {
    for (const REGSAM view : {KEY_WOW64_64KEY, KEY_WOW64_32KEY}) {
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Steam App 1245620",
                          0, KEY_QUERY_VALUE | view, &key) != ERROR_SUCCESS) {
            continue;
        }
        wchar_t path[1024] = {};
        DWORD size = sizeof(path) - sizeof(wchar_t), type = 0;
        const bool ok = RegQueryValueExW(key, L"InstallLocation", nullptr, &type, reinterpret_cast<BYTE*>(path), &size) ==
                            ERROR_SUCCESS && type == REG_SZ;
        RegCloseKey(key);
        if (ok && path[0]) return path;
    }
    return {};
}

std::wstring find_game(const std::wstring& asked, const std::wstring& own_folder) {
    if (!asked.empty()) {
        const std::wstring p = full_path(asked);
        if (is_file(p)) return _wcsicmp(p.c_str() + p.find_last_of(L"\\/") + 1, kGame) == 0 ? p : L"";
        return is_file(p + L"\\" + kGame) ? p + L"\\" + kGame : L"";
    }
    const std::wstring steam = steam_install();
    for (const std::wstring& folder : {own_folder, own_folder + L"\\..", steam.empty() ? steam : steam + L"\\Game"}) {
        if (!folder.empty() && is_file(folder + L"\\" + kGame)) return full_path(folder + L"\\" + kGame);
    }
    return {};
}

bool process_runs(const wchar_t* name) {
    bool runs = false;
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof(e);
    for (BOOL ok = Process32FirstW(snap, &e); ok && !runs; ok = Process32NextW(snap, &e)) runs = _wcsicmp(e.szExeFile, name) == 0;
    CloseHandle(snap);
    return runs;
}

// The block the DLL answers in (launch.h).
struct Block {
    HANDLE map = nullptr;
    launch::Shared* view = nullptr;
    ~Block() {
        if (view) UnmapViewOfFile(view);
        if (map) CloseHandle(map);
    }
    bool make(DWORD process_id) {
        wchar_t name[64];
        launch::shared_name(process_id, name, 64);
        map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(launch::Shared), name);
        if (!map || GetLastError() == ERROR_ALREADY_EXISTS) return false;
        view = static_cast<launch::Shared*>(MapViewOfFile(map, FILE_MAP_WRITE | FILE_MAP_READ, 0, 0, sizeof(launch::Shared)));
        if (!view) return false;
        view->magic = launch::kMagic;
        view->version = launch::kVersion;
        view->state = launch::kLoading;
        return true;
    }
};

// Loads `dll` into the held process and waits for its DllMain's word. Empty: the guards are in. The process has run
// nothing but Windows' own loading of its DLLs until then: this thread is its first (the game has no TLS callbacks).
std::string load_dll(HANDLE process, const std::wstring& dll, const Block& block) {
    const size_t bytes = (dll.size() + 1) * sizeof(wchar_t);
    void* there = VirtualAllocEx(process, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    SIZE_T wrote = 0;
    if (!there || !WriteProcessMemory(process, there, dll.c_str(), bytes, &wrote) || wrote != bytes) {
        return "Windows did not let the launcher write to the game's process (error " + std::to_string(GetLastError()) + ")";
    }
    // kernel32.dll lies at the same address in every process of one Windows session.
    const auto load = reinterpret_cast<LPTHREAD_START_ROUTINE>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW")));
    const HANDLE thread = CreateRemoteThread(process, nullptr, 0, load, there, 0, nullptr);
    if (!thread) {
        return "Windows did not let the launcher load " PRODUCT_THE " into the game (error " + std::to_string(GetLastError()) + ")";
    }
    const HANDLE both[] = {thread, process};
    const DWORD which = WaitForMultipleObjects(2, both, FALSE, kWaitMs);
    DWORD module = 0;
    GetExitCodeThread(thread, &module);  // the low half of the DLL's address; 0: not loaded
    CloseHandle(thread);
    if (WaitForSingleObject(process, 0) == WAIT_OBJECT_0) {
        DWORD code = 0;
        GetExitCodeProcess(process, &code);
        char hex[16];
        std::snprintf(hex, sizeof(hex), "%08lX", code);
        return std::string("the game ended while " PRODUCT_THE " was being loaded (code ") + hex + ")";
    }
    if (which == WAIT_TIMEOUT) return PRODUCT_THE "'s DLL gave no answer in two minutes";
    if (which != WAIT_OBJECT_0) return "Windows could not wait for " PRODUCT_THE "'s DLL (error " + std::to_string(GetLastError()) + ")";
    const uint32_t state = block.view->state;
    MemoryBarrier();
    if (state == launch::kRefused) {
        char why[sizeof(block.view->why)];
        strncpy_s(why, block.view->why, _TRUNCATE);
        return why[0] ? why : PRODUCT_THE "'s DLL refused the start";
    }
    if (!module || state != launch::kGuarded) {
        return PRODUCT_THE "'s DLL (" PRODUCT_DLL ") could not be loaded into the game: a virus scanner may have blocked it, "
               "or the file is damaged";
    }
    return {};
}

int start(const std::wstring& game, const std::wstring& dll) {
    // As Steam would have it. SteamAppId also keeps the game's SteamAPI_RestartAppIfNecessary from asking Steam to start it
    // anew, which would be the normal start with Easy Anti-Cheat.
    SetEnvironmentVariableW(L"SteamAppId", kAppId);
    SetEnvironmentVariableW(L"SteamGameId", kAppId);
    const std::wstring folder = folder_of(game);
    std::wstring command = L"\"" + game + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(game.c_str(), &command[0], nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, folder.c_str(), &si, &pi)) {
        return fail_plain("Windows could not start eldenring.exe (error " + std::to_string(GetLastError()) + ")", "");
    }
    std::string why;
    bool resumed = false;
    {
        Block block;
        if (!block.make(pi.dwProcessId)) {
            why = "Windows gave the launcher no memory to share with the game";
        } else {
            why = load_dll(pi.hProcess, dll, block);
        }
        if (why.empty()) {
            resumed = ResumeThread(pi.hThread) != static_cast<DWORD>(-1);
            if (!resumed) why = "Windows did not let the game go on (error " + std::to_string(GetLastError()) + ")";
        }
    }
    if (!why.empty()) {
        // The process this launcher has made, held before its first instruction: nothing of the game has run.
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 5000);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (!why.empty()) return fail(why, refusal::not_started_text(why));
    write_result("started " + std::to_string(pi.dwProcessId) + "\n");
    return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    std::wstring asked;
    int argc = 0;
    if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        if (FPSU_DIAGNOSTICS && argc == 6 && _wcsicmp(argv[1], L"--dump") == 0) {
            return core::fulldump::write(argv[2], argv[3], argv[4], argv[5]);
        }
        for (int i = 1; i + 1 < argc; ++i) {
            if (_wcsicmp(argv[i], L"--say") == 0) {
                const std::string text = refusal::said_text(utf8(argv[i + 1]));
                LocalFree(argv);
                if (text.empty()) return 2;
                MessageBoxW(nullptr, wide(text).c_str(), PRODUCT_NAME_W, MB_OK | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
                return 0;
            }
            if (_wcsicmp(argv[i], L"--game") == 0) {
                asked = argv[++i];
            } else if (_wcsicmp(argv[i], L"--result") == 0) {
                g_result = argv[++i];
            }
        }
        LocalFree(argv);
    }
    const std::wstring own = folder_of(self_path());
    const std::wstring dll = own + L"\\" + kDll;
    if (!is_file(dll)) {
        return fail_plain(PRODUCT_DLL_PATH " is not beside this launcher",
                          "Unpack the whole download, and keep " PRODUCT_EXE " and " "the " PRODUCT_FOLDER " folder" " together");
    }
    const std::wstring game = find_game(asked, own);
    if (game.empty()) {
        return fail_plain("eldenring.exe was not found",
                          "Put " PRODUCT_EXE " and " "the " PRODUCT_FOLDER " folder" " into the game's Game folder, beside eldenring.exe");
    }
    if (core::eac::bootstrapper_runs()) {
        return fail_plain("Elden Ring is being started with Easy Anti-Cheat right now (start_protected_game.exe)",
                          "Close it first, then start " PRODUCT_THE);
    }
    if (process_runs(kGame)) {
        return fail_plain("Elden Ring is running already, and only one copy of it can run at a time",
                          "Close it first, then start " PRODUCT_THE ". If it has no window, end eldenring.exe in the Task Manager");
    }
    return start(game, dll);
}
