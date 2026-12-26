// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
//
// Elden Ring: the remote control for development (diagnostics builds), the Remastered FPS Unlock's
// (fps-unlock/src/dsr/remote.cpp, the same author's; its interface is that file's remote.h, unchanged) without the
// commands that call Remastered's own functions by address (flag, setflag, the protection probe). Commands are lines
// written to fpsu-cmd.txt beside the DLL (the PrepareToCoop folder); answers go to the log and fpsu-remote.txt.
#include "remote.h"

#include "core/hookwatch.h"
#include "fpsu_buildcfg.h"
#include "log.h"
#include "settingsmenu.h"

#include <windows.h>
#include <tlhelp32.h>

#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

// The game-thread commands (coop/testcmd.cpp).
bool er_is_game_command(const std::string& line);
void er_game_command(const std::string& line, const char* where);

namespace {

std::wstring g_dir;  // the DLL's folder, with its trailing backslash
std::atomic<bool> g_on{false};
std::atomic<RemoteExtension> g_ext{nullptr};
std::mutex g_out_lock;
std::mutex g_queue_lock;
std::string g_queued;  // remote_queue's, for the poll thread

// Commands that touch game state wait here for the game thread's update (remote_game_frame); if no update takes them
// within a second (the simulation hook is not in, or the game is stuck), the poll thread runs them itself.
struct GameCommand {
    std::string line;
    ULONGLONG at;
};
std::mutex g_game_lock;
std::vector<GameCommand> g_game;

void append_out(const std::string& text) {
    std::lock_guard<std::mutex> lock(g_out_lock);
    FILE* f = _wfsopen((g_dir + L"fpsu-remote.txt").c_str(), L"ab", _SH_DENYNO);
    if (!f) return;
    std::fwrite(text.data(), 1, text.size(), f);
    std::fclose(f);
}

// ---------------------------------------------------------------- game-thread commands
// Elden Ring: the commands that touch game state are the host's (coop/testcmd.cpp, er_game_command;
// Remastered's flag and setflag call that game's own functions by address and are not here).

void game_command(const std::string& line, const char* where) { er_game_command(line, where); }

bool is_game_command(const std::string& line) { return er_is_game_command(line); }

void run_game(const std::vector<GameCommand>& list, const char* where) {
    for (const auto& c : list) {
        std::string cap;
        log_capture(&cap);
        game_command(c.line, where);
        log_capture(nullptr);
        append_out(cap);
    }
}

// ---------------------------------------------------------------- stacks
// Each thread is suspended only while its stack is walked into a fixed array (nothing allocated meanwhile: the thread
// may hold the heap's lock), then resumed before anything is written.
int walk(CONTEXT* c, uintptr_t* out, int max) {
    int n = 0;
    while (n < max && c->Rip) {
        out[n++] = static_cast<uintptr_t>(c->Rip);
        DWORD64 base = 0;
        PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c->Rip, &base, nullptr);
        __try {
            if (f) {
                PVOID handler = nullptr;
                DWORD64 frame = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c->Rip, f, c, &handler, &frame, nullptr);
            } else {
                // A leaf (or code without unwind data, such as the protection's): the return address on top.
                c->Rip = *reinterpret_cast<const DWORD64*>(c->Rsp);
                c->Rsp += 8;
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            break;
        }
    }
    return n;
}

std::string where(uintptr_t a) {
    HMODULE m = nullptr;
    char buf[300];
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(a), &m) ||
        !m) {
        std::snprintf(buf, sizeof(buf), "%llX", static_cast<unsigned long long>(a));
        return buf;
    }
    const uintptr_t off = a - reinterpret_cast<uintptr_t>(m);
    if (m == GetModuleHandleW(nullptr)) {
        std::snprintf(buf, sizeof(buf), "game+%llX", static_cast<unsigned long long>(off));
        return buf;
    }
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(m, path, MAX_PATH);
    const wchar_t* name = wcsrchr(path, L'\\');
    std::snprintf(buf, sizeof(buf), "%ls+%llX", name ? name + 1 : path, static_cast<unsigned long long>(off));
    return buf;
}

void stacks() {
    const DWORD self = GetCurrentThreadId(), pid = GetCurrentProcessId();
    std::vector<DWORD> ids;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        THREADENTRY32 te{};
        te.dwSize = sizeof(te);
        for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
            if (te.th32OwnerProcessID == pid && te.th32ThreadID != self) ids.push_back(te.th32ThreadID);
        }
        CloseHandle(snap);
    }
    using DescFn = HRESULT(WINAPI*)(HANDLE, PWSTR*);
    const auto desc_fn = reinterpret_cast<DescFn>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetThreadDescription"));
    LOG_INFO("[cmd] stacks: %zu threads (the first is normally the game's main thread)", ids.size());
    for (const DWORD id : ids) {
        HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION, FALSE, id);
        if (!t) continue;
        uintptr_t frames[40];
        int n = 0;
        if (SuspendThread(t) != static_cast<DWORD>(-1)) {
            CONTEXT c{};
            c.ContextFlags = CONTEXT_FULL;
            if (GetThreadContext(t, &c)) n = walk(&c, frames, 40);
            ResumeThread(t);
        }
        std::string name;
        PWSTR d = nullptr;
        if (desc_fn && SUCCEEDED(desc_fn(t, &d)) && d) {
            if (*d) {
                char nb[128];
                std::snprintf(nb, sizeof(nb), " \"%ls\"", d);
                name = nb;
            }
            LocalFree(d);
        }
        CloseHandle(t);
        std::string line;
        for (int i = 0; i < n; ++i) {
            if (i) line += " < ";
            line += where(frames[i]);
        }
        LOG_INFO("[cmd] thread %lu%s: %s", static_cast<unsigned long>(id), name.c_str(), line.c_str());
    }
}

// ---------------------------------------------------------------- one command
bool dispatch(const std::string& line) {
    char name[64] = {};
    int v[5] = {};
    if (line.rfind("say ", 0) == 0 || line == "say") {
        LOG_INFO("[cmd] say %s", line.size() > 4 ? line.c_str() + 4 : "");
        return true;
    }
    if (line == "stacks") {
        stacks();
        return true;
    }
#ifdef PTC_WATCH_HOOKS
    if (line == "coophooks" || line == "coophooks all") {  // which of our hooks have not run (core/hookwatch.h); at any time, the title too
        char first[120];
        core::hookwatch::report(line != "coophooks", first, sizeof(first));
        return true;
    }
#endif
    if (is_game_command(line)) {
        std::lock_guard<std::mutex> lock(g_game_lock);
        g_game.push_back({line, GetTickCount64()});
        return true;
    }
    // PTDE's forms; the older Remastered ones (stick LX LY MS with -1..1, pad BUTTONS MS) are settingsmenu.cpp's.
    if (std::sscanf(line.c_str(), "stick %d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4]) == 5) {
        settingsmenu_inject(0, v[0], v[1], v[2], v[3], 0, 0, v[4]);
        LOG_INFO("[cmd] stick %d %d %d %d for %d ms", v[0], v[1], v[2], v[3], v[4]);
        return true;
    }
    if (std::sscanf(line.c_str(), "pad %63s %d %d %d", name, &v[0], &v[1], &v[2]) == 4) {
        settingsmenu_inject(settingsmenu_buttons(name), 0, 0, 0, 0, v[1], v[2], v[0]);
        LOG_INFO("[cmd] pad %s for %d ms (triggers %d %d)", name, v[0], v[1], v[2]);
        return true;
    }
    return settingsmenu_command(line);
}

void run(std::string line) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
    size_t lead = 0;
    while (lead < line.size() && (line[lead] == ' ' || line[lead] == '\t')) ++lead;
    line.erase(0, lead);
    if (line.empty()) return;
    std::string cap;
    log_capture(&cap);
    bool known = dispatch(line);
    if (!known) {
        if (const RemoteExtension fn = g_ext.load()) {
            char reply[8192] = {};
            if (fn(line.c_str(), reply, sizeof(reply))) {
                known = true;
                const char* at = reply;
                while (*at) {
                    const char* end = std::strchr(at, '\n');
                    const size_t len = end ? static_cast<size_t>(end - at) : std::strlen(at);
                    LOG_INFO("%.*s", static_cast<int>(len), at);
                    at += len + (end ? 1 : 0);
                }
            }
        }
    }
    if (!known) LOG_INFO("[cmd] unknown: %s", line.c_str());
    log_capture(nullptr);
    append_out("> " + line + "\n" + cap);
}

void run_all(const std::string& text, char separator) {
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find(separator, at);
        if (end == std::string::npos) end = text.size();
        run(text.substr(at, end - at));
        at = end + 1;
    }
}

// Taken by renaming it first: a line appended between a read and a delete would be lost.
void take(const wchar_t* file) {
    const std::wstring path = g_dir + file;
    const std::wstring taken = path + L".taken";
    if (!MoveFileExW(path.c_str(), taken.c_str(), MOVEFILE_REPLACE_EXISTING)) return;
    std::string all;
    if (FILE* f = _wfopen(taken.c_str(), L"rb")) {
        char buf[4096];
        size_t n = 0;
        while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) all.append(buf, n);
        std::fclose(f);
    }
    DeleteFileW(taken.c_str());
    run_all(all, '\n');
}

DWORD WINAPI poll(void*) {
    for (;;) {
        take(L"fpsu-cmd.txt");
        std::string queued;
        {
            std::lock_guard<std::mutex> lock(g_queue_lock);
            queued.swap(g_queued);
        }
        if (!queued.empty()) run_all(queued, ';');
        std::vector<GameCommand> late;
        {
            std::lock_guard<std::mutex> lock(g_game_lock);
            const ULONGLONG now = GetTickCount64();
            if (!g_game.empty() && now - g_game.front().at > 1000) late.swap(g_game);
        }
        if (!late.empty()) run_game(late, " (no game update took it within 1 s: run on the remote control's thread)");
        Sleep(100);
    }
}

}  // namespace

void remote_start(const wchar_t* dll_path) {
    if (!FPSU_DIAGNOSTICS || g_on.load()) return;
    wchar_t dir[MAX_PATH];
    lstrcpynW(dir, dll_path, MAX_PATH);
    if (wchar_t* slash = wcsrchr(dir, L'\\')) slash[1] = 0;
    g_dir = dir;
    HANDLE t = CreateThread(nullptr, 0, &poll, nullptr, 0, nullptr);
    if (!t) {
        LOG_ERROR("Remote control: the thread did not start (%lu)", GetLastError());
        return;
    }
    CloseHandle(t);
    g_on = true;
    LOG_INFO("Remote control: commands in fpsu-cmd.txt, answers in fpsu-remote.txt (diagnostics build, RemoteControl = "
             "true)");
}

bool remote_enabled() { return g_on.load(); }

void remote_queue(const std::string& commands) {
    if (!FPSU_DIAGNOSTICS) return;
    std::lock_guard<std::mutex> lock(g_queue_lock);
    if (!g_queued.empty()) g_queued.push_back(';');
    g_queued += commands;
}

void remote_set_extension(RemoteExtension fn) { g_ext = fn; }

void remote_note(const char* fmt, ...) {
    if (!FPSU_DIAGNOSTICS || !g_on.load()) return;
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    LOG_INFO("[cmd] %s", line);
    append_out(std::string(line) + "\n");
}

namespace {
std::atomic<bool> g_present_frames{false};
}

void remote_frames_from_present() { g_present_frames = true; }

void remote_present_frame() {
    if (g_present_frames.load(std::memory_order_relaxed)) remote_game_frame();
}

void remote_game_frame() {
    if (!FPSU_DIAGNOSTICS || !g_on.load(std::memory_order_relaxed)) return;
    std::vector<GameCommand> list;
    {
        std::unique_lock<std::mutex> lock(g_game_lock, std::try_to_lock);
        if (!lock.owns_lock() || g_game.empty()) return;
        list.swap(g_game);
    }
    run_game(list, "");
}
