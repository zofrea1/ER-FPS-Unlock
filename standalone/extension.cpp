// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
//
// The FPS Unlock by itself: what a mod that bundles it does behind the same interface (src/common/extension.h). The order:
//   1. DllMain, before any code of the game: the cut-off from FromSoftware's servers (core/cutoff.h). Without it the launcher
//      does not let the game run. Then the executable's version, read only, and dearxan is started.
//   2. dearxan's callback, at the game's entry point: Arxan is neutered; the cut-off's second part; the ownership check's
//      gate (core/ownership.h: dearxan switches SteamStub's own question off, so it is asked again).
//   3. Steam has said the account owns the game: the frame rate's changes go in (`early`, dllmain.cpp), and from the game's first
//      frame on its main thread runs framerate::tick (the cap, the speed, faster loads, the frame rate really held).
// Any step that does not work leaves the game as it is, still cut off, and a message box says why.
// Beside Seamless Co-op (beside.h: started by ER-FPS-Unlock-Seamless.exe) the order is another: its DLL is in the process
// already, 2 is left out but for the gate, which goes in in DllMain, and 3 waits for Steam without a limit.
#include "addr.h"
#include "beside.h"
#include "core/arxan.h"
#include "core/cutoff.h"
#include "core/entrypoint.h"
#include "core/exitdlc.h"
#include "core/gamestate.h"
#include "core/hook.h"
#include "core/imports.h"
#include "core/ownership.h"
#include "core/secondcopy.h"
#include "core/startlog.h"
#include "core/testawards.h"
#include "extension.h"
#include "fpsu_buildcfg.h"
#include "framerate.h"
#include "gamelang_er.h"
#include "lang.h"
#include "launch.h"
#include "log.h"
#include "product.h"
#include "refusal.h"
#include "remote.h"
#include "settings.h"
#include "shell.h"
#include "testfolder.h"
#include "version.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

extern const LangBlob kFrameRateLang[];  // lang_er_data.cpp: lang/<code>.txt, packed by tools/lang_er.py

namespace {

constexpr uint32_t kAppId = 1245620;

std::string g_not_guarded;       // why the game must not run at all (the launcher ends it)
std::string g_refusal;           // why the FPS Unlock is off for this run (the message box)
bool g_seamless = false;         // Seamless Co-op is in the game (beside.h)
bool g_started = false;          // dearxan was started, or is not wanted
bool g_cutoff_complete = false;  // Arxan is neutered and both parts of the cut-off are in; beside Seamless Co-op the first part
volatile bool g_on = false;      // the game may be changed, and `early` has run
HANDLE g_patch_ok = nullptr;     // set once dearxan's callback has finished
void (*g_early)() = nullptr;

void refuse(const std::string& why) {
    g_refusal = why;
    core::startlog::error("The FPS Unlock is OFF: %s. The game stays cut off from FromSoftware's servers for this run",
                          why.c_str());
}

// Beside Seamless Co-op, once a minute: the places with a change of ours in them, against those of the start. Only told: nothing is
// written over the protection's work. (The frame cap's number is written again by framerate::tick.)
void look_over() {
    static ULONGLONG next = 0;
    static std::string ours, told;
    const ULONGLONG now = GetTickCount64();
    if (now < next) return;
    next = now + 60000;
    const std::string there = addr::changed_list();
    if (ours.empty()) {
        ours = there;
        LOG_INFO("[beside] Places with a change of the FPS Unlock: %s", ours.c_str());
        return;
    }
    const std::string gone = beside::gone(ours, there);
    if (gone == told) return;
    told = gone;
    if (gone.empty()) LOG_INFO("[beside] All changes of the FPS Unlock are in the game again");
    else LOG_ERROR("[beside] The game has its own code back at: %s. What the FPS Unlock does there is off", gone.c_str());
}

// Each frame on the game's main thread: the game calls SteamAPI_RunCallbacks once a frame, first thing. The import slot points here.
void (*g_run_callbacks)() = nullptr;
void hk_run_callbacks() {
    g_run_callbacks();
    static bool told = false;
    if (!told) {
        told = true;
        LOG_INFO("[fps] The game's frame is watched: the settings page's changes count at once");
    }
    framerate::tick(core::gamestate::in_company());
    if (g_seamless) look_over();
}

void install_tick() {
    const HMODULE api = GetModuleHandleW(L"steam_api64.dll");
    const auto real = api ? reinterpret_cast<uintptr_t>(GetProcAddress(api, "SteamAPI_RunCallbacks")) : 0;
    const uintptr_t slot = core::import_slot("steam_api64.dll", "SteamAPI_RunCallbacks");
    uintptr_t old = 0;
    g_run_callbacks = reinterpret_cast<void (*)()>(real);
    if (!real || !slot || !core::swap_pointer_abs(slot, real, reinterpret_cast<const void*>(&hk_run_callbacks), &old)) {
        core::startlog::error("[fps] The game's frame is NOT watched: what the settings page changes counts from the next start, and "
                              "what the game counts in frames is put right for 60 frames a second only");
    }
}

// Steam has said the account owns the game: the game's main thread right after its SteamAPI_Init, or the start-up thread when
// the gate could not go in.
void owned() {
    core::secondcopy::passed();
    core::testawards::steam("right after the game's SteamAPI_Init, before the game goes on");
    if (!g_cutoff_complete) return;
    if (g_seamless) {
        // Its changes went in as it was loaded. If they are not there, it may still be at work: both would change the game's code at once.
        for (int i = 0; i < 60 && beside::changes_in() == 0; ++i) Sleep(50);
        core::startlog::info("Seamless Co-op: %s", beside::describe().c_str());
    }
    if (beside::parts(g_seamless).own_end) {
        core::exitdlc::install([](bool here) {
            const HMODULE steam = here ? GetModuleHandleW(L"steam_api64.dll") : nullptr;
            if (const auto down = steam ? reinterpret_cast<void (*)()>(GetProcAddress(steam, "SteamAPI_Shutdown")) : nullptr) down();
        });
    }
    if (g_early) g_early();
    install_tick();
    g_on = true;
}

void on_neutered(const core::arxan::Status& s) {
    core::startlog::info("Arxan: %s", core::arxan::describe(s).c_str());
    if (!s.success) {
        refuse("dearxan could not neuter Arxan (" + core::arxan::describe(s) + ")");
    } else if (!s.detected) {
        const std::string other = core::entrypoint::found();
        refuse(other.empty() ? "dearxan found no Arxan in this executable: it is not the Steam build the FPS Unlock is made for"
                             : other + ", and the FPS Unlock cannot start behind it");
    } else if (!s.at_entry_point) {
        refuse("dearxan's callback did not come at the game's entry point, so the game may already be running");
    } else if (!core::cutoff::install_after_neuter(false, false)) {
        refuse(std::string("the second part of the FromSoftware server cut-off is not complete: ") + core::cutoff::why());
    } else {
        g_cutoff_complete = true;
    }
    if (!core::ownership::install_gate(kAppId, false, &owned)) {
        core::startlog::error("Ownership: no gate (%s): Steam is asked from the start-up thread instead", core::ownership::why());
    }
    SetEvent(g_patch_ok);
}

// DllMain, beside Seamless Co-op: the game's protection and the login are Seamless Co-op's own affair, so the gate is all.
bool attach_beside() {
    core::startlog::info("Seamless Co-op: %s. The FPS Unlock runs beside it: no dearxan, the cut-off's first part alone, the game's own "
                         "speed and end", beside::describe().c_str());
    if (!core::ownership::install_gate(kAppId, false, &owned)) {
        refuse(std::string("Steam cannot be asked whether the account owns the game: ") + core::ownership::why());
        return false;
    }
    g_cutoff_complete = core::cutoff::names_refused();
    g_started = true;
    SetEvent(g_patch_ok);
    return true;
}

bool attach(HMODULE dll, void (*early)()) {
    g_early = early;
    g_seamless = launch::seamless();
    if (PTC_TEST_NO_AWARDS || FPSU_DIAGNOSTICS) core::testawards::start();
    if (!core::cutoff::install_network(true)) {
        g_not_guarded = std::string("the cut-off from FromSoftware's servers could not be put in place: ") + core::cutoff::why();
    } else if (PTC_TEST_NO_AWARDS || FPSU_DIAGNOSTICS) {
        g_not_guarded = testfolder::install(dll);
    }
    if (!g_not_guarded.empty()) {
        core::startlog::error("The game is NOT STARTED: %s", g_not_guarded.c_str());
        return false;
    }
    core::secondcopy::install();
    if (!core::cutoff::check_game(kAppId)) {
        refuse(core::cutoff::why());
        return false;
    }
    g_patch_ok = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!g_patch_ok) {
        refuse("Windows gave no event for the start-up order");
        return false;
    }
    if (!beside::parts(g_seamless).dearxan) return attach_beside();
    g_started = true;
    core::startlog::info("Arxan: starting dearxan 0.5.8 (it calls back at the game's entry point)");
    core::arxan::neuter(&on_neutered);
    return true;
}

bool wait_patching() {
    core::startlog::flush();  // DllMain's lines: the log is open now
    if (!g_started) return false;
    if (WaitForSingleObject(g_patch_ok, 60000) != WAIT_OBJECT_0) refuse("dearxan's callback has not come after a minute");
    // Beside Seamless Co-op without a limit: it may hold the game up with a message of its own.
    while (g_seamless && !core::ownership::owned()) Sleep(50);
    core::ownership::wait(120000);  // owned, or the game has been closed
    return g_on;
}

DWORD WINAPI refusal_box(void*) {
    const std::string text = refusal::text(g_refusal, g_seamless);
    std::string line = text;
    std::replace(line.begin(), line.end(), '\n', ' ');
    LOG_INFO("The message box says: %s", line.c_str());
    const std::wstring wide(text.begin(), text.end());  // (plain ASCII)
    MessageBoxW(nullptr, wide.c_str(), PRODUCT_NAME_W, MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST);
    return 0;
}

bool remote_command(const char* line, char* reply, size_t size) {
    if (framerate::command(line, reply, static_cast<unsigned>(size))) return true;
    if (std::strcmp(line, "cutoff") == 0) {
        core::cutoff::report();
        std::snprintf(reply, size, "cutoff: %s, %d lookups refused, %d WinHTTP connections refused, %d game sockets refused, %d "
                      "logins blocked, %d leaks", core::cutoff::armed() ? "armed" : "NOT ARMED", core::cutoff::lookups_blocked(),
                      core::cutoff::http_blocked(), core::cutoff::sockets_blocked(), core::cutoff::logins_blocked(),
                      core::cutoff::leaks());
        return true;
    }
    if (std::strcmp(line, "beside") == 0) {
        std::snprintf(reply, size, "beside: %s", g_seamless ? beside::describe().c_str() : "Seamless Co-op is not in this run");
        return true;
    }
    if (std::strcmp(line, "addrs") == 0) {
        std::snprintf(reply, size, "addrs: version %s; changed code at: %s", addr::version(), addr::changed_list().c_str());
        return true;
    }
    return false;
}

void start(HMODULE) {
    core::startlog::flush();
    lang_register(kFrameRateLang);
    if (!g_refusal.empty()) {
        if (const HANDLE t = CreateThread(nullptr, 0, refusal_box, nullptr, 0, nullptr)) CloseHandle(t);
    }
    core::cutoff::report();
    if (FPSU_DIAGNOSTICS) remote_set_extension(&remote_command);
}

bool wants_present() { return true; }

// The game's render thread, each frame: the page follows the game's language.
void present(IDXGISwapChain*) {
    gamelang_tick();
    if (PTC_TEST_NO_AWARDS || FPSU_DIAGNOSTICS) core::testawards::keep();
}

bool arxan_neutered() { return core::arxan::neutered(); }

const DsrExtension kExtension = {PRODUCT_NAME " v" ER_FPS_UNLOCK_VERSION, &attach, &wait_patching, &start, &wants_present,
                                 nullptr, &present, nullptr, &arxan_neutered, nullptr, nullptr};

}  // namespace

const DsrExtension* dsr_extension() { return &kExtension; }

const char* extension_not_guarded() { return g_not_guarded.c_str(); }

// Diagnostics (src/er/remote.cpp): commands that have to run on the game's own thread. None here.
bool er_is_game_command(const std::string&) { return false; }
void er_game_command(const std::string&, const char*) {}
