// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
//
// Prepare to Co-op Edition for Elden Ring: the DLL's host (er_prepare_to_coop.dll), the twin of src/ds3/dllmain.cpp. It
// calls the co-op at the same points through the same interface (extension.cpp).
//
// Unlike the other editions' DLL, the game never loads this one by itself (no proxy): the launcher (launcher.cpp) puts it
// into the eldenring.exe it has started and holds before the first instruction, and waits for this DllMain's word in the
// block of memory the two share (launch.h). Without that block this DLL is in a process that is not the launcher's: another mod loader has loaded
// it, and the start is handed over to the launcher (handover.h).
//
//   DllMain: is this Easy Anti-Cheat's process (core/eac.h)? Then nothing is done and the start ends. Is it the
//     launcher's? Then the co-op's attach (extension.cpp): the INI; the FromSoftware server cut-off's layer 1 and the save
//     guard; dearxan started. The word goes to the launcher: guarded, or why not. Not guarded: the log is written here and
//     now, as the launcher ends the process.
//   dearxan's callback (the game's entry point), then the game's SteamAPI_Init: the co-op's own early work.
//   The start-up thread: the log, the settings, the wait for the callback, the settings page and the remote control
//     (only when the co-op is on), then the co-op's start.
#include "product.h"
#include "extension.h"
#include "core/codepages.h"
#include "core/testawards.h"  // PTC_TEST_NO_AWARDS
#include "core/eac.h"
#include "core/secondcopy.h"
#include "core/startlog.h"
#include "fpsu_buildcfg.h"
#include "framerate.h"
#include "gamelang.h"
#include "handover.h"
#include "diag.h"
#include "launch.h"
#include "log.h"
#include "overlay.h"
#include "remote.h"
#include "settings.h"
#include "settingsmenu.h"
#include "shell.h"
#include "startfault.h"

#if __has_include("ptc_build.h")
#include "ptc_build.h"  // build_er.bat: the commit this build is made from
#endif
#ifndef PTC_COMMIT
#define PTC_COMMIT "unknown"
#endif
#ifndef PTC_BRANCH
#define PTC_BRANCH ""
#endif

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cwchar>
#include <string>

namespace {

HMODULE g_self = nullptr;
launch::Shared* g_block = nullptr;

// A module's file, however long its path is.
std::wstring file_of(HMODULE module) {
    std::wstring path(MAX_PATH, L'\0');
    DWORD n = 0;
    while ((n = GetModuleFileNameW(module, &path[0], static_cast<DWORD>(path.size()))) == path.size() &&
           path.size() < 0x10000) {
        path.resize(path.size() * 2);
    }
    path.resize(n);
    return path;
}

// Whether this process is the game, by its file's name.
bool process_is_game() {
    const std::wstring path = file_of(nullptr);
    const size_t slash = path.find_last_of(L'\\');
    return _wcsicmp(path.c_str() + (slash == std::wstring::npos ? 0 : slash + 1), L"eldenring.exe") == 0;
}

launch::Shared* open_block(unsigned long process_id) {
    wchar_t name[64];
    launch::shared_name(process_id, name, 64);
    const HANDLE map = OpenFileMappingW(FILE_MAP_WRITE | FILE_MAP_READ, FALSE, name);
    if (!map) return nullptr;
    auto* block = static_cast<launch::Shared*>(MapViewOfFile(map, FILE_MAP_WRITE | FILE_MAP_READ, 0, 0, sizeof(launch::Shared)));
    if (!block || block->magic != launch::kMagic || block->version != launch::kVersion) {
        if (block) UnmapViewOfFile(block);
        CloseHandle(map);
        return nullptr;
    }
    // The handle stays open for the process's life: the block's name ends with the last one, the launcher's ends soon, and a copy of this DLL that
    // is loaded later has to find the block as well.
    return block;
}

// The launcher's block for this process, or the one of a launcher that had a mod loader make it; null when there is none. Kept mapped for the
// process's life.
launch::Shared* launcher_block() {
    if (launch::Shared* own = open_block(GetCurrentProcessId())) return own;
    wchar_t number[16];
    const DWORD n = GetEnvironmentVariableW(launch::kLauncherVariable, number, 16);
    launch::Shared* block = n && n < 16 ? open_block(wcstoul(number, nullptr, 10)) : nullptr;
    if (!block || block->loader != launch::kMe3) return nullptr;
    // (A process that the game starts has the variable too, and is not the one.)
    const LONG self = static_cast<LONG>(GetCurrentProcessId());
    const LONG was = InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(&block->process), self, 0);
    return was == 0 || was == self ? block : nullptr;
}

// Whether two paths are the same file, however each is written (a mod loader may put \\?\ in front, or take another way there).
bool same_file(const std::wstring& a, const std::wstring& b) {
    if (_wcsicmp(a.c_str(), b.c_str()) == 0) return true;
    BY_HANDLE_FILE_INFORMATION of[2] = {};
    const std::wstring* const paths[2] = {&a, &b};
    for (int i = 0; i < 2; ++i) {
        const HANDLE f = CreateFileW(paths[i]->c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (f == INVALID_HANDLE_VALUE) return false;
        const BOOL ok = GetFileInformationByHandle(f, &of[i]);
        CloseHandle(f);
        if (!ok) return false;
    }
    return of[0].dwVolumeSerialNumber == of[1].dwVolumeSerialNumber && of[0].nFileIndexHigh == of[1].nFileIndexHigh && of[0].nFileIndexLow == of[1].nFileIndexLow;
}

void answer(launch::Shared* block, launch::State state, const char* why) {
    strncpy_s(block->why, why, _TRUNCATE);
    MemoryBarrier();
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&block->state), static_cast<LONG>(state));
    // A process that the launcher did not make ends here: nobody else holds it, and it would go on without the guards.
    if (state == launch::kRefused && block->loader == launch::kMe3) TerminateProcess(GetCurrentProcess(), 1);
}

void open_log(const wchar_t* dll_path) {
    // A second start while the game runs: a log of its own, as opening the other copy's would empty it (secondcopy.h).
    log_init(dll_path, core::secondcopy::other_running() ? PRODUCT_SECOND_LOG_W : PRODUCT_LOG_W);
    LOG_INFO("%s, build %s%s", dsr_extension()->name, PTC_COMMIT,
             FPSU_DIAGNOSTICS     ? " (diagnostics build) " PTC_BRANCH  // (the harness looks for the words in the brackets)
             : PTC_TEST_NO_AWARDS ? " (release build with the test's achievement swallow)"
                                  : "");
}

DWORD WINAPI worker(void*) {
    wchar_t dll_path[MAX_PATH];
    GetModuleFileNameW(g_self, dll_path, MAX_PATH);
    open_log(dll_path);
    diag_install(dll_path, PRODUCT_DUMP_W);
    const DsrExtension* ext = dsr_extension();

    wchar_t exe_path[MAX_PATH];
    GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    char exe_narrow[MAX_PATH * 3];
    WideCharToMultiByte(CP_UTF8, 0, exe_path, -1, exe_narrow, sizeof(exe_narrow), nullptr, nullptr);
    LOG_INFO("EXE: %s", exe_narrow);

    Settings settings = settings_load(dll_path);
    // Blocks until dearxan's callback has finished (the co-op's early hooks are in); true: the game may be changed.
    const bool change = ext->wait_patching && ext->wait_patching();
    if (change) {
        // The page reads and writes the INI as plain text: without it, there is no page (settings.h).
        if (!settings_make_plain(dll_path)) settings.settings_menu = false;
        // The mod's own text follows the game's language, or the INI's Language (gamelang.cpp).
        std::wstring dll_dir = dll_path;
        dll_dir.resize(dll_dir.find_last_of(L'\\') + 1);
        gamelang_init(settings.language, dll_dir.c_str());
        settingsmenu_install(dll_path, settings);
        framerate::install(settings.settings_menu);
    } else {
        LOG_INFO(PRODUCT_DOES_NOT_START " in this run: no settings page, no hook of it in the game");
    }
    // A test asks what the guards did also in a run without the co-op.
    if (settings.remote_control) {
        remote_start(dll_path);
    } else if (FPSU_DIAGNOSTICS) {
        LOG_INFO("Remote control: off (RemoteControl = false); fpsu-cmd.txt is not read");
    }
    // After the settings page, so that the co-op can add its page.
    if (ext->start) ext->start(g_self);
    return 0;
}

// The host's own changes to the game once it may be changed, before the game makes its window's swap chain: the overlay's
// hook on its present function (overlay.cpp), the frame rate and the fullscreen refresh rate (framerate.cpp), and the mend of
// a crash of the game's own at a start (startfault.cpp).
void early() {
    startfault::early();
    overlay_early();
    wchar_t dll_path[MAX_PATH];
    GetModuleFileNameW(g_self, dll_path, MAX_PATH);
    framerate::early(dll_path);
}

// An Easy Anti-Cheat process that is not the launcher's: somebody put this DLL where a normal start loads it. The box
// comes from DllMain: no thread of ours could run before the game's own start goes on.
[[noreturn]] void end_protected_start(const std::string& why) {
    const std::string text = PRODUCT_NAME " does not work together with Easy Anti-Cheat, so this start ends here (" + why +
                             ").\n\nTo " PRODUCT_TO_PLAY ": start " PRODUCT_EXE ".\nTo play normally: take "
                             PRODUCT_DLL " out of the game's files and start Elden Ring from Steam.";
    const std::wstring wide(text.begin(), text.end());  // (plain ASCII)
    MessageBoxW(nullptr, wide.c_str(), PRODUCT_NAME_W, MB_OK | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
    TerminateProcess(GetCurrentProcess(), 0x0FF1EA);
    for (;;) Sleep(1000);
}

// Loaded into the game by something else than our launcher (a mod loader's list of DLLs): that way the game cannot be kept away from FromSoftware's
// servers in time. Our launcher starts it once more, with the same mod; or a box says what to do.
[[noreturn]] void end_other_start() {
#if PRODUCT_TAKES_MODS
    std::wstring text;
    const bool handed = handover::hand_over(file_of(g_self), file_of(nullptr), &text);
#else
    const bool handed = false;
    const std::wstring text = L"" PRODUCT_NAME_W L" was loaded by another program (a mod loader, as a rule). That way it cannot keep the game away from "
                              L"FromSoftware's servers in time, so this start ends here.\n\nStart " PRODUCT_EXE_W L" instead, and take " PRODUCT_DLL_W
                              L" out of the other program's list.";
#endif
    if (!handed) MessageBoxW(nullptr, text.c_str(), PRODUCT_NAME_W, MB_OK | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
    TerminateProcess(GetCurrentProcess(), handed ? 0 : 1);
    for (;;) Sleep(1000);
}

}  // namespace

bool launch::seamless() { return g_block && g_block->seamless == 1; }
const launch::Shared* launch::block() { return g_block; }

namespace {

// The guards, dearxan and the start-up thread, and the word to the launcher.
void begin(launch::Shared* block) {
    dsr_extension()->attach(g_self, &early);
    const char* not_guarded = extension_not_guarded();
    if (not_guarded[0]) {
        wchar_t dll_path[MAX_PATH];
        GetModuleFileNameW(g_self, dll_path, MAX_PATH);
        open_log(dll_path);
        core::startlog::flush();
        log_close();
        answer(block, launch::kRefused, not_guarded);
        return;
    }
    if (!core::codepages::watch()) core::startlog::error(PRODUCT_TAG "Windows took no handler for code that another mod is just changing (codepages.h)");
    const HANDLE thread = CreateThread(nullptr, 0, worker, nullptr, 0, nullptr);
    if (!thread) {
        answer(block, launch::kRefused, "Windows gave no thread for " PRODUCT_THE "'s start");
        return;
    }
    CloseHandle(thread);
    answer(block, launch::kGuarded, "");
}

}  // namespace

// me3 calls this on the game's own thread, at its entry point, once it has loaded this DLL (the profile says so: modstart.cpp, kStartFunction).
// Not from DllMain: what is done here takes threads, which cannot run while Windows loads a DLL.
extern "C" __declspec(dllexport) bool prepare_to_coop_start() {
    if (!g_block || g_block->loader != launch::kMe3 || g_block->state != launch::kLoading) return false;
    begin(g_block);
    return true;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    g_self = instance;
    DisableThreadLibraryCalls(instance);
    if (!process_is_game()) return FALSE;
    launch::Shared* block = launcher_block();
    if (block && !same_file(block->dll, file_of(instance))) return TRUE;  // a copy: the launcher's own is the one
    std::string why;
    if (core::eac::protected_start(&why, block ? block->launcher : 0)) {
        if (!block) end_protected_start(why);
        answer(block, launch::kRefused, why.c_str());  // the launcher ends the process and says it
        return TRUE;
    }
    if (!block) end_other_start();
    g_block = block;
    if (block->loader != launch::kMe3) begin(block);
    return TRUE;
}
