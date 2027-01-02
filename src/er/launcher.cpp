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
//   PrepareToCoop-ER.exe [--game PATH] [--mod PATH] [--result FILE]
//     --game     eldenring.exe or its folder. Without it: beside this file, one folder up, then where Steam has it.
//     --mod      another mod that is started together with it (modstart.h): its .me3 file, its config_eldenring.toml or its folder; none = none.
//                A path alone is the same, so that a mod's file or folder can be dragged onto the launcher. Without it: the INI's line Mod, and
//                without that the mod whose folder this launcher lies in, if it does.
//                The game's own start file as a path alone is no mod: Steam puts it there (%command% in its launch options).
//     --result   for scripts (er-harness.ps1): no box; FILE gets one line, "started PID" or "failed WHY".
//   Started by our DLL (handover.h), which another mod loader had in its list: the same mod is started here, once the game that the other one had
//   begun has ended.
//   PrepareToCoop-ER.exe --say WORD
//     Only a box, for a game that the DLL has just ended (refusal.h, said_text). Nothing is started.
//   PrepareToCoop-ER.exe --dump PID TID POINTERS FOLDER      (diagnostics builds only)
//     Writes the crashed game's whole memory (coop/fulldump.h).
//
// Compiled with LAUNCHER_SEAMLESS (the FPS Unlock's download only, build.bat: ER-FPS-Unlock-Seamless.exe) it starts the game
// with Seamless Co-op as well, from the player's own installation: SeamlessCoop\ersc.dll in the game's folder is loaded
// between 1 and 2, as Seamless Co-op's own launcher loads it (a thread of ours in the held process that calls LoadLibrary).
// It comes first so that it finds the process as its own launcher would give it, and so that our DLL sees in its DllMain
// whether a place in the game's code that it needs was changed. Not there, or not loaded: nothing is started.
#include "product.h"
#include "core/eac.h"
#include "core/fulldump_write.h"
#include "fpsu_buildcfg.h"
#include "launch.h"
#include "refusal.h"
#if PRODUCT_TAKES_MODS
#include "handover.h"
#include "modstart.h"
#endif

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

namespace {

constexpr const wchar_t* kGame = L"eldenring.exe";
constexpr const wchar_t* kDll = PRODUCT_DLL_PATH_W;
constexpr const wchar_t* kAppId = L"1245620";
#ifdef LAUNCHER_SEAMLESS
constexpr const wchar_t* kSeamlessDll = L"SeamlessCoop\\ersc.dll";  // in the game's folder
constexpr const wchar_t* kSeamlessName = L"ersc.dll";
#endif
constexpr DWORD kWaitMs = 120000;  // for the DLL's word: seconds as a rule; a slow disk or a virus scanner takes longer

std::wstring g_result;  // --result
uint32_t g_handed = launch::kByNobody;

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
    bool make(DWORD process_id, const std::wstring& dll) {
        wchar_t name[64];
        launch::shared_name(process_id, name, 64);
        map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(launch::Shared), name);
        if (!map || GetLastError() == ERROR_ALREADY_EXISTS) return false;
        view = static_cast<launch::Shared*>(MapViewOfFile(map, FILE_MAP_WRITE | FILE_MAP_READ, 0, 0, sizeof(launch::Shared)));
        if (!view) return false;
        view->magic = launch::kMagic;
        view->version = launch::kVersion;
        view->state = launch::kLoading;
        view->launcher = GetCurrentProcessId();
        view->handed = g_handed;
        return wcscpy_s(view->dll, dll.c_str()) == 0;
    }
};

// Has the process ended, or does it within wait_ms? Empty: no.
std::string ended(HANDLE process, const std::string& whose, DWORD wait_ms) {
    if (WaitForSingleObject(process, wait_ms) != WAIT_OBJECT_0) return {};
    DWORD code = 0;
    GetExitCodeProcess(process, &code);
    char hex[16];
    std::snprintf(hex, sizeof(hex), "%08lX", code);
    return "the game ended while " + whose + " was being loaded (code " + hex + ")";
}

// Loads `dll` (`whose`: for the messages) into the held process and waits until its DllMain is through. Empty: the thread
// that loaded it has ended, `module` is the low half of the DLL's address, 0 when it was not loaded. The process has run
// nothing but Windows' own loading of its DLLs until then: this thread is its first (the game has no TLS callbacks).
std::string load_into(HANDLE process, const std::wstring& dll, const std::string& whose, DWORD wait_ms, DWORD* module) {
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
        return "Windows did not let the launcher load " + whose + " into the game (error " + std::to_string(GetLastError()) + ")";
    }
    const HANDLE both[] = {thread, process};
    const DWORD which = WaitForMultipleObjects(2, both, FALSE, wait_ms);
    GetExitCodeThread(thread, module);
    CloseHandle(thread);
    // A process that ends is seen a moment after its threads, on a busy PC later than after 50 ms. What the thread ended with tells: a DLL's
    // address is a multiple of 64 KB, anything else is no answer of LoadLibrary's.
    const std::string end = ended(process, whose, !*module || (*module & 0xFFFF) ? 2000 : 50);
    if (!end.empty()) return end;
    if (which == WAIT_TIMEOUT) return whose + "'s DLL gave no answer in two minutes";
    if (which != WAIT_OBJECT_0) return "Windows could not wait for " + whose + "'s DLL (error " + std::to_string(GetLastError()) + ")";
    return {};
}

// The same for our own DLL, and its word. Empty: the guards are in.
std::string load_dll(HANDLE process, const std::wstring& dll, const Block& block) {
    DWORD module = 0;
    const std::string failed = load_into(process, dll, PRODUCT_THE, kWaitMs, &module);
    if (!failed.empty()) return failed;
    const uint32_t state = block.view->state;
    MemoryBarrier();
    if (state == launch::kRefused) {
        char why[sizeof(block.view->why)];
        strncpy_s(why, block.view->why, _TRUNCATE);
        return why[0] ? why : PRODUCT_THE "'s DLL refused the start";
    }
    if (!module || state != launch::kGuarded) {
        const std::string end = ended(process, PRODUCT_THE, 2000);  // (on a busy PC its end is seen later than after 50 ms)
        if (!end.empty()) return end;
        return PRODUCT_THE "'s DLL (" PRODUCT_DLL ") could not be loaded into the game: a virus scanner may have blocked it, "
               "or the file is damaged";
    }
    return {};
}

#ifdef LAUNCHER_SEAMLESS
bool has_module(DWORD process_id, const wchar_t* name) {
    HANDLE snap = INVALID_HANDLE_VALUE;
    for (int i = 0; i < 20 && snap == INVALID_HANDLE_VALUE; ++i) {  // (Windows asks for another try now and then)
        if (i) Sleep(50);
        snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, process_id);
    }
    if (snap == INVALID_HANDLE_VALUE) return false;
    bool has = false;
    MODULEENTRY32W e{};
    e.dwSize = sizeof(e);
    for (BOOL ok = Module32FirstW(snap, &e); ok && !has; ok = Module32NextW(snap, &e)) has = _wcsicmp(e.szModule, name) == 0;
    CloseHandle(snap);
    return has;
}

// Seamless Co-op's DLL, before ours. Its DllMain may take its time, or show a message of its own: no limit for it.
std::string load_seamless(const PROCESS_INFORMATION& pi, const std::wstring& dll) {
    DWORD module = 0;
    const std::string failed = load_into(pi.hProcess, dll, "Seamless Co-op", INFINITE, &module);
    if (!failed.empty()) return failed;
    if (has_module(pi.dwProcessId, kSeamlessName)) return {};
    const std::string end = ended(pi.hProcess, "Seamless Co-op", 2000);
    if (!end.empty()) return end;
    return "Seamless Co-op's DLL (SeamlessCoop\\ersc.dll) could not be loaded into the game: a virus scanner may have blocked "
           "it, the file is damaged, or it does not know this version of the game";
}
#endif

#if PRODUCT_TAKES_MODS
constexpr DWORD kMe3WaitMs = 300000;  // for me3 to get to the game's start: a first start reads a lot

// The INI's line Mod. The launcher reads nothing else of it.
std::wstring mod_in_ini(const std::wstring& ini) {
    std::ifstream f(ini.c_str(), std::ios::binary);
    std::string line, value;
    while (std::getline(f, line)) {
        if (!line.compare(0, 3, "\xEF\xBB\xBF")) line.erase(0, 3);
        line = line.substr(0, line.find('#'));
        const size_t at = line.find('=');
        const size_t from = line.find_first_not_of(" \t");
        if (at == std::string::npos || from == std::string::npos || from >= at) continue;
        std::string key = line.substr(from, at - from);
        key.erase(key.find_last_not_of(" \t") + 1);
        if (_stricmp(key.c_str(), "Mod") != 0) continue;
        value = line.substr(at + 1);
        value.erase(0, value.find_first_not_of(" \t\""));
        value.erase(value.find_last_not_of(" \t\r\"") + 1);
    }
    return wide(value);
}

// What of the mod the DLL is told.
void tell(launch::Shared* view, const modstart::Plan& plan) {
    view->loader = plan.kind == modstart::Kind::kMe3 ? launch::kMe3 : launch::kModEngine2;
    strncpy_s(view->save, plan.save.c_str(), _TRUNCATE);
    wcsncpy_s(view->mod, plan.name.c_str(), _TRUNCATE);
    size_t at = 0;
    constexpr size_t kRoom = sizeof(view->folders) / sizeof(view->folders[0]);
    for (const std::wstring& f : plan.folders) {
        if (at + f.size() + 2 > kRoom) break;
        std::wmemcpy(view->folders + at, f.c_str(), f.size() + 1);
        at += f.size() + 1;
    }
}

struct Window {
    DWORD process;
    bool shown;
};
BOOL CALLBACK is_shown(HWND window, LPARAM p) {
    auto* w = reinterpret_cast<Window*>(p);
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    if (process != w->process || !IsWindowVisible(window)) return TRUE;
    w->shown = true;
    return FALSE;
}
DWORD game_process() {
    DWORD id = 0;
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof(e);
    for (BOOL ok = Process32FirstW(snap, &e); ok && !id; ok = Process32NextW(snap, &e)) {
        if (_wcsicmp(e.szExeFile, kGame) == 0) id = e.th32ProcessID;
    }
    CloseHandle(snap);
    return id;
}

// The last lines of me3's own output that say something, for the box.
std::string last_words(const std::wstring& log) {
    std::ifstream f(log.c_str(), std::ios::binary);
    std::string all((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()), out;
    while (!all.empty() && (all.back() == '\n' || all.back() == '\r' || all.back() == ' ')) all.pop_back();
    if (all.size() > 600) all.erase(0, all.size() - 600);
    bool colour = false;  // (its colours: ESC [ ... m)
    for (const char c : all) {
        if (c == '\x1B') colour = true;
        else if (colour) colour = c != 'm';
        else if (c != '\r') out += c;
    }
    return out;
}

// The start through me3 (launch.h). No eldenring.exe ran before it, so the one that appears is the one me3 has made for us.
int start_me3(const std::wstring& game, const std::wstring& own, const std::wstring& dll, const modstart::Plan& plan) {
    const std::wstring folder = own + L"\\" PRODUCT_FOLDER_W L"\\", profile = folder + L"mod-start.me3", log = folder + L"mod-start.log";
    {
        std::ofstream f(profile.c_str(), std::ios::binary | std::ios::trunc);
        f << "# Written by " PRODUCT_EXE " at each start with another mod, from the mod's own file. Changes here are lost.\n" << plan.profile;
        f.flush();
        if (!f) return fail_plain("the file mod-start.me3 could not be written in the " PRODUCT_FOLDER " folder", "Look whether the folder is write-protected, or whether a virus scanner keeps programs from writing there");
    }
    Block block;
    if (!block.make(GetCurrentProcessId(), dll)) return fail_plain("Windows gave the launcher no memory to share with the game", "");
    tell(block.view, plan);
    SetEnvironmentVariableW(launch::kLauncherVariable, std::to_wstring(GetCurrentProcessId()).c_str());
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    const HANDLE out = CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &inherit, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    const std::wstring bin = folder_of(plan.loader);
    std::wstring command = L"\"" + plan.loader + L"\" --windows-binaries-dir \"" + bin + L"\" launch --show-logos -g eldenring -e \"" + game + L"\" -p \"" + profile + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = out == INVALID_HANDLE_VALUE ? nullptr : out;
    PROCESS_INFORMATION pi{};
    const BOOL made = CreateProcessW(plan.loader.c_str(), &command[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, bin.c_str(), &si, &pi);
    const DWORD error = GetLastError();
    if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
    if (!made) return fail_plain("Windows could not start the mod loader " + utf8(plan.loader) + " (error " + std::to_string(error) + ")", "");
    CloseHandle(pi.hThread);
    std::string why, more;
    bool loader_runs = true;
    const ULONGLONG from = GetTickCount64();
    ULONGLONG loader_ended = 0;
    for (;;) {
        const uint32_t state = block.view->state;
        MemoryBarrier();
        if (state == launch::kGuarded) break;
        if (state == launch::kRefused) {  // (the DLL has ended the process with its answer)
            why = block.view->why[0] ? block.view->why : PRODUCT_THE "'s DLL refused the start";
            break;
        }
        if (loader_runs) {
            if (WaitForSingleObject(pi.hProcess, 50) == WAIT_OBJECT_0) {
                loader_runs = false;
                loader_ended = GetTickCount64();
            }
        } else {
            Sleep(50);
        }
        const DWORD process = game_process();
        if (process && block.view->state == launch::kLoading) {
            // The game has come as far as a window and nothing of ours is in it: it is ended, and was never near the title screen.
            Window w{process, false};
            EnumWindows(&is_shown, reinterpret_cast<LPARAM>(&w));
            if (w.shown && block.view->state == launch::kLoading) {
                if (const HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, process)) {
                    TerminateProcess(h, 1);
                    CloseHandle(h);
                }
                why = "the mod loader me3 started the game without " PRODUCT_THE;
                more = "A virus scanner may have blocked " PRODUCT_DLL ", or this me3 is older than 0.10 and cannot load it in time";
                break;
            }
        }
        if (!process && !loader_runs && GetTickCount64() - loader_ended > 3000) {
            why = "the mod loader me3 ended without starting the game";
            break;
        }
        if (GetTickCount64() - from > kMe3WaitMs) {
            why = "the mod loader me3 did not get to the game's start in five minutes";
            if (process) {
                if (const HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, process)) {
                    TerminateProcess(h, 1);
                    CloseHandle(h);
                }
            }
            break;
        }
    }
    if (!why.empty() && loader_runs && WaitForSingleObject(pi.hProcess, 3000) != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hProcess);
    if (why.empty()) {
        write_result("started " + std::to_string(block.view->process) + "\n");
        return 0;
    }
    const std::string words = last_words(log);
    if (block.view->state == launch::kRefused) return fail(why, refusal::not_started_text(why));
    return fail_plain(why, more + (more.empty() || words.empty() ? "" : ".\n\n") + (words.empty() ? "" : "The last it said (mod-start.log in the " PRODUCT_FOLDER " folder):\n" + words));
}

// Mod Engine 2, before our DLL: it takes its settings file from the environment, as from its own launcher.
std::string load_engine2(const PROCESS_INFORMATION& pi, const modstart::Plan& plan) {
    DWORD module = 0;
    // Its own lua.dll lies beside it, where Windows does not look for it: one that is there already is taken by its name.
    const std::wstring lua = folder_of(plan.loader) + L"\\lua.dll";
    std::string failed = GetFileAttributesW(lua.c_str()) == INVALID_FILE_ATTRIBUTES ? "" : load_into(pi.hProcess, lua, "Mod Engine 2's lua.dll", kWaitMs, &module);
    if (!failed.empty()) return failed;
    module = 0;
    failed = load_into(pi.hProcess, plan.loader, "Mod Engine 2", kWaitMs, &module);
    if (!failed.empty() || module) return failed;
    return "Mod Engine 2's DLL (" + utf8(plan.loader) + ") could not be loaded into the game: a virus scanner may have blocked it, or the file is damaged";
}
#endif

int start(const std::wstring& game, const std::wstring& dll
#if PRODUCT_TAKES_MODS
          , const modstart::Plan* engine2
#endif
) {
#if PRODUCT_TAKES_MODS
    if (engine2) SetEnvironmentVariableW(L"MODENGINE_CONFIG", engine2->from.c_str());
#endif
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
    // The block comes first: what else is loaded may bring a copy of our DLL along, which finds in it that it is not the one.
    Block block;
    if (!block.make(pi.dwProcessId, dll)) why = "Windows gave the launcher no memory to share with the game";
#ifdef LAUNCHER_SEAMLESS
    bool only_seamless = false;
    if (why.empty()) {
        why = load_seamless(pi, folder + L"\\" + kSeamlessDll);
        only_seamless = !why.empty();
        block.view->seamless = 1;
    }
#else
    constexpr bool only_seamless = false;
#endif
#if PRODUCT_TAKES_MODS
    if (why.empty() && engine2) {
        tell(block.view, *engine2);
        why = load_engine2(pi, *engine2);
    }
#endif
    if (why.empty()) why = load_dll(pi.hProcess, dll, block);
    if (why.empty() && ResumeThread(pi.hThread) == static_cast<DWORD>(-1)) why = "Windows did not let the game go on (error " + std::to_string(GetLastError()) + ")";
    if (!why.empty()) {
        // The process this launcher has made, held before its first instruction: nothing of the game has run.
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 5000);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (only_seamless) return fail_plain(why, "Try Seamless Co-op's own launcher, ersc_launcher.exe: if it does not start the game either, look for a newer Seamless Co-op");
    if (!why.empty()) return fail(why, refusal::not_started_text(why));
    write_result("started " + std::to_string(pi.dwProcessId) + "\n");
    return 0;
}

#if PRODUCT_TAKES_MODS
// What the other mod loader was asked to start (handover.h). False: that cannot be told, `why` and `fix` say it.
bool asked_of(const handover::Handed& handed, modstart::Asked* out, std::string* why, std::string* fix) {
    if (handed.by == handover::kEngine2) {
        out->loader = handed.loader;
        out->mod = handed.config;
        if (out->mod.empty()) out->mod = folder_of(folder_of(folder_of(handed.loader))) + L"\\config_eldenring.toml";  // (modengine2\bin\modengine2.dll)
        return true;
    }
    if (handed.by != handover::kMe3) return true;
    int argc = 0;
    LPWSTR* const argv = handed.line.empty() ? nullptr : CommandLineToArgvW(handed.line.c_str(), &argc);
    if (!argv) {
        *why = "the mod loader me3 has loaded " PRODUCT_THE ", and which mod it was to start could not be read";
        *fix = "Write the path of the mod's .me3 file or folder into the line Mod in " + utf8(PRODUCT_INI_W) + ", and start " PRODUCT_EXE;
        return false;
    }
    const std::vector<std::wstring> args(argv + (argc ? 1 : 0), argv + argc);
    LocalFree(argv);
    *out = modstart::from_me3_line(args, handed.folder, modstart::me3_profiles());
    out->loader = handed.loader;
    return true;
}
#endif

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    std::wstring asked, mod;
#if PRODUCT_TAKES_MODS
    const handover::Handed handed = handover::take();
    if (handed.process) {
        g_handed = handed.by == handover::kMe3 ? launch::kByMe3 : handed.by == handover::kEngine2 ? launch::kByModEngine2 : launch::kByOther;
        // It ends right after it has started us.
        if (const HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, handed.process)) {
            WaitForSingleObject(h, 15000);
            CloseHandle(h);
        }
    }
#endif
    int argc = 0;
    if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        if (FPSU_DIAGNOSTICS && argc == 6 && _wcsicmp(argv[1], L"--dump") == 0) {
            return core::fulldump::write(argv[2], argv[3], argv[4], argv[5]);
        }
        for (int i = 1; i < argc; ++i) {
            if (i + 1 == argc || argv[i][0] != L'-') {
                if (argv[i][0] == L'-') continue;
                const std::wstring file = argv[i] + (std::wstring(argv[i]).find_last_of(L"\\/") + 1);
                if (_wcsicmp(file.c_str(), L"start_protected_game.exe") == 0 || _wcsicmp(file.c_str(), kGame) == 0) {
                    if (asked.empty()) asked = folder_of(argv[i]);  // Steam's %command%: what follows is for the game
                    break;
                }
                mod = argv[i];
                continue;
            }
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
            } else if (_wcsicmp(argv[i], L"--mod") == 0) {
                mod = argv[++i];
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
#ifdef LAUNCHER_SEAMLESS
    if (!is_file(folder_of(game) + L"\\" + kSeamlessDll)) {
        return fail_plain("Seamless Co-op was not found: there is no SeamlessCoop\\ersc.dll in the game's Game folder",
                          "This program starts the FPS Unlock together with Seamless Co-op, which is a mod of its own, by Yui. Install it "
                          "first, or start ER-FPS-Unlock.exe to play without it");
    }
#endif
    if (core::eac::bootstrapper_runs()) {
        return fail_plain("Elden Ring is being started with Easy Anti-Cheat right now (start_protected_game.exe)",
                          "Close it first, then start " PRODUCT_THE);
    }
    if (process_runs(kGame)) {
        return fail_plain("Elden Ring is running already, and only one copy of it can run at a time",
                          "Close it first, then start " PRODUCT_THE ". If it has no window, end eldenring.exe in the Task Manager");
    }
#if PRODUCT_TAKES_MODS
    std::string why, fix;
    modstart::Asked what;
    if (handed.process && !asked_of(handed, &what, &why, &fix)) return fail_plain(why, fix);
    // (me3 and Mod Engine 2 say what they were to start, if only our DLL. Any other loader does not: then it goes as in a start by hand.)
    if (g_handed == launch::kByNobody || g_handed == launch::kByOther) {
        if (mod.empty()) {
            mod = mod_in_ini(own + L"\\" PRODUCT_FOLDER_W L"\\" PRODUCT_INI_W);
            if (!mod.empty() && mod.find(L':') == std::wstring::npos && mod[0] != L'\\' && _wcsicmp(mod.c_str(), L"none") != 0) mod = own + L"\\" + mod;
        }
        if (mod.empty() && !is_file(own + L"\\" + kGame) && modstart::is_mod_folder(own)) mod = own;
        if (_wcsicmp(mod.c_str(), L"none") != 0) what.mod = mod;
    }
    if (!what.nothing()) {
        modstart::Plan plan;
        if (!modstart::find(what, full_path(dll), &plan, &why, &fix)) return fail_plain(why, fix);
        if (plan.kind == modstart::Kind::kMe3) return start_me3(game, full_path(own), full_path(dll), plan);
        return start(game, full_path(dll), &plan);
    }
    return start(game, full_path(dll), nullptr);
#else
    return start(game, full_path(dll));
#endif
}
