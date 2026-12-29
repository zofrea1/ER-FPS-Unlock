// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
//
// The start with Seamless Co-op: the two real launchers (src/er/launcher.cpp, with and without LAUNCHER_SEAMLESS) with a game and DLLs of
// the test's own, and the parts of standalone/beside.cpp that need no game. Nothing of a game and nothing of Seamless Co-op is
// touched. One source, several files (build_seamless_test.bat):
//   seamless_test.exe                  runs the cases; exit code 0 when all pass.
//   Game\eldenring.exe                 "the game": writes that it runs, and which DLLs are there.
//   Game\SeamlessCoop\ersc.dll         stands for Seamless Co-op's; TEST_ERSC says what it does as it is loaded.
//   Game\FPSUnlock\er_fps_unlock.dll   stands for ours: answers in the launcher's block. TEST_OURS = no: it refuses.
// Who ran, and in which order, is in the file that TEST_SEEN names, a word each.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <string>

static std::wstring env(const wchar_t* name) {
    wchar_t v[1024] = L"";
    return GetEnvironmentVariableW(name, v, 1024) < 1024 ? v : L"";
}

[[maybe_unused]] static void seen(const char* word) {
    const HANDLE f = CreateFileW(env(L"TEST_SEEN").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD n = 0;
    WriteFile(f, word, static_cast<DWORD>(strlen(word)), &n, nullptr);
    CloseHandle(f);
}

#if defined(ERSC)

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    const std::wstring what = env(L"TEST_ERSC");
    if (what == L"slow") Sleep(1500);
    seen("ersc ");
    if (what == L"ends") TerminateProcess(GetCurrentProcess(), 7);
    return what != L"no";
}

#elif defined(OURS)

#include "launch.h"
BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    wchar_t name[64];
    launch::shared_name(GetCurrentProcessId(), name, 64);
    const HANDLE map = OpenFileMappingW(FILE_MAP_WRITE | FILE_MAP_READ, FALSE, name);
    auto* block = map ? static_cast<launch::Shared*>(MapViewOfFile(map, FILE_MAP_WRITE | FILE_MAP_READ, 0, 0, sizeof(launch::Shared))) : nullptr;
    if (!block || block->magic != launch::kMagic) return FALSE;
    seen(block->seamless == 1 ? "ours+ " : block->seamless ? "ours? " : "ours ");
    const bool no = env(L"TEST_OURS") == L"no";
    if (no) strcpy_s(block->why, "the test says no");
    block->state = no ? launch::kRefused : launch::kGuarded;
    return TRUE;
}

#elif defined(GAME)

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    seen(GetModuleHandleW(L"ersc.dll") ? "game+" : "game");
    return 0;
}

#else

#include "beside.h"

#include <fstream>
#include <iterator>
#include <set>

namespace {
std::set<uintptr_t> g_changed;  // places that do not hold the game's own bytes
}
namespace core {
bool bytes_match(uintptr_t rva, const void*, size_t) { return !g_changed.count(rva); }
}

namespace {

int g_done = 0, g_failed = 0;
void check(bool ok, const std::string& what) {
    ++g_done;
    if (ok) return;
    ++g_failed;
    std::printf("FAILED  %s\n", what.c_str());
}
void same(const std::string& what, const std::string& got, const std::string& want) { check(got == want, what + ": \"" + got + "\", wanted \"" + want + "\""); }

std::wstring g_dir;  // the test's folder, with its "\"

std::string read(const std::wstring& path) {
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
}

// Starts a launcher; `result` is its line for scripts, the return value what ran.
std::string run(const wchar_t* launcher, const wchar_t* ersc, const wchar_t* ours, std::string* result) {
    const std::wstring seen_at = g_dir + L"seen.txt", result_at = g_dir + L"result.txt";
    DeleteFileW(seen_at.c_str());
    DeleteFileW(result_at.c_str());
    SetEnvironmentVariableW(L"TEST_SEEN", seen_at.c_str());
    SetEnvironmentVariableW(L"TEST_ERSC", ersc);
    SetEnvironmentVariableW(L"TEST_OURS", ours);
    const std::wstring exe = g_dir + L"Game\\" + launcher;
    std::wstring line = L"\"" + exe + L"\" --game \"" + g_dir + L"Game\" --result \"" + result_at + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), &line[0], nullptr, nullptr, FALSE, 0, nullptr, g_dir.c_str(), &si, &pi)) return "not started";
    if (WaitForSingleObject(pi.hProcess, 30000) != WAIT_OBJECT_0) {
        TerminateProcess(pi.hProcess, 1);
        *result = "no end";
    } else {
        *result = read(result_at);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    unsigned long pid = 0;
    if (std::sscanf(result->c_str(), "started %lu", &pid) == 1) {
        *result = "started";
        if (const HANDLE game = OpenProcess(SYNCHRONIZE, FALSE, pid)) {
            WaitForSingleObject(game, 10000);
            CloseHandle(game);
        }
    }
    return read(seen_at);
}

void starts(const std::string& what, const wchar_t* launcher, const wchar_t* ersc, const wchar_t* ours, const std::string& ran, const std::string& says) {
    std::string result;
    same(what + ", who ran", run(launcher, ersc, ours, &result), ran);
    check(result.find(says) == 0 || (says[0] == '*' && result.find("failed ") == 0 && result.find(says.substr(1)) != std::string::npos),
          what + ", the launcher's word: \"" + result + "\", wanted \"" + says + "\"");
}

}  // namespace

int main() {
    std::wstring self(32768, L'\0');
    self.resize(GetModuleFileNameW(nullptr, &self[0], static_cast<DWORD>(self.size())));
    g_dir = self.substr(0, self.find_last_of(L'\\') + 1);
    const wchar_t *with = L"ER-FPS-Unlock-Seamless.exe", *without = L"ER-FPS-Unlock.exe";
    const std::wstring dll = g_dir + L"Game\\SeamlessCoop\\ersc.dll", away = dll + L".away";
    MoveFileExW(away.c_str(), dll.c_str(), 0);  // (an earlier run that was broken off)

    starts("both", with, L"", L"", "ersc ours+ game+", "started");
    starts("Seamless Co-op takes its time", with, L"slow", L"", "ersc ours+ game+", "started");
    starts("Seamless Co-op is not loaded", with, L"no", L"", "ersc ", "*Seamless Co-op's DLL (SeamlessCoop\\ersc.dll) could not be loaded");
    starts("the game ends in it", with, L"ends", L"", "ersc ", "*the game ended while Seamless Co-op was being loaded (code 00000007)");
    starts("ours refuses", with, L"", L"no", "ersc ours+ ", "*the test says no");
    starts("the other launcher", without, L"", L"", "ours game", "started");
    starts("the other launcher, ours refuses", without, L"", L"no", "ours ", "*the test says no");
    check(MoveFileExW(dll.c_str(), away.c_str(), 0) != 0, "ersc.dll could not be taken away");
    starts("no Seamless Co-op", with, L"", L"", "", "*Seamless Co-op was not found");
    starts("no Seamless Co-op, the other launcher", without, L"", L"", "ours game", "started");
    check(MoveFileExW(away.c_str(), dll.c_str(), 0) != 0, "ersc.dll could not be put back");

    using beside::gone;
    same("all there", gone("kA, kB, kC", "kA, kB, kC"), "");
    same("one gone", gone("kA, kB, kC", "kA, kC"), "kB");
    same("all gone", gone("kA, kB", "none"), "kA, kB");
    same("one more", gone("kA", "kA, kB"), "");
    same("a name in another", gone("kDropRow, kDropRowCall1", "kDropRowCall1"), "kDropRow");
    same("the cap", gone("kA, kFrameTarget", "kA"), "");
    same("none before", gone("none", "kA"), "");
    check(beside::changes_in() == 0, "none of its changes is in");
    g_changed = {0x3C10AD, 0x8D2E72};
    check(beside::changes_in() == 2, "two of its changes are in");
    check(!beside::loaded(), "ersc.dll is not here");
    constexpr beside::Parts alone = beside::parts(false), both = beside::parts(true);
    check(alone.dearxan && alone.login_block && alone.own_end && alone.speed, "alone, every part");
    check(!both.dearxan && !both.login_block && !both.own_end && !both.speed, "beside it, none of the four");

    std::printf("seamless_test: %d checks, %d failed\n", g_done, g_failed);
    return g_failed ? 1 : 0;
}

#endif
