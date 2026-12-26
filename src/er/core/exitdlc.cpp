// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "product.h"
#include "exitdlc.h"

#include "addr.h"
#include "hook.h"
#include "log.h"
#include "startlog.h"

#include <windows.h>

#include <atomic>
#include <cstdint>

namespace core::exitdlc {
namespace {

void (*g_finish)(uintptr_t step) = nullptr;
void (*g_at_end)() = nullptr;
void (*g_release)(uintptr_t texture) = nullptr;
uint64_t (*g_run)(uintptr_t queue, uint32_t which) = nullptr;
void (*g_graphics_end)(uintptr_t graphics) = nullptr;

constexpr ULONGLONG kMostWait = 5000;  // ms; a job that waits for the main thread would never end
std::atomic<int> g_jobs{0};            // loading jobs that run now
std::atomic<bool> g_closed{false};

// The loading threads: 0 sends them back to sleep.
uint64_t hk_run(uintptr_t queue, uint32_t which) {
    struct Job {
        Job() { ++g_jobs; }
        ~Job() { --g_jobs; }
    } job;
    return g_closed ? 0 : g_run(queue, which);
}

// The main thread, before anything of the graphics goes.
void hk_graphics_end(uintptr_t graphics) {
    g_closed = true;
    if (const int jobs = g_jobs) {
        const ULONGLONG begun = GetTickCount64();
        while (g_jobs && GetTickCount64() - begun < kMostWait) Sleep(1);
        LOG_INFO(PRODUCT_TAG "The game ends: %d loading job(s) still ran; waited %llu ms, %d left (exitdlc.h)", jobs, GetTickCount64() - begun, g_jobs.load());
    }
    g_graphics_end(graphics);
}

// Any thread that lets go of a texture; without the graphics object only as the game ends.
void hk_release(uintptr_t texture) {
    if (*core::at<uintptr_t>(addr::kGxDevice)) return g_release(texture);
    static std::atomic<bool> told{false};
    if (!told.exchange(true)) LOG_INFO(PRODUCT_TAG "The game ends: a texture was still loading, and the graphics are gone: left as it is (exitdlc.h)");
}

void hk_finish(uintptr_t step) {
    if (const auto dlc = *core::at<uintptr_t>(addr::kCSDlc)) {
        core::at<void __fastcall(uintptr_t, bool)>(addr::kDlcTakeOff)(dlc, true);
        LOG_INFO(PRODUCT_TAG "The game ends: it has taken the DLC's archive off first (exitdlc.h)");
    } else {
        LOG_INFO(PRODUCT_TAG "The game ends: its DLC object is gone already, nothing done (exitdlc.h)");
    }
    if (g_at_end) g_at_end();
    g_finish(step);
}

}  // namespace

void install(void (*at_end)()) {
    g_at_end = at_end;
    g_finish = reinterpret_cast<decltype(g_finish)>(addr::detour(addr::kGameFlowFinish, reinterpret_cast<void*>(&hk_finish)));
    if (!g_finish) startlog::error(PRODUCT_TAG "The game's end: HOOK NOT IN: %s; it may crash as it closes, after everything is saved", addr::kGameFlowFinish.name);
    g_run = reinterpret_cast<decltype(g_run)>(addr::detour(addr::kEzWorkRun, reinterpret_cast<void*>(&hk_run)));
    if (g_run) g_graphics_end = reinterpret_cast<decltype(g_graphics_end)>(addr::detour(addr::kGraphicsEnd, reinterpret_cast<void*>(&hk_graphics_end)));
    if (!g_graphics_end) startlog::error(PRODUCT_TAG "The game's end: HOOK NOT IN: %s; it may crash as it closes, after everything is saved", g_run ? addr::kGraphicsEnd.name : addr::kEzWorkRun.name);
    g_release = reinterpret_cast<decltype(g_release)>(addr::detour(addr::kTextureRelease, reinterpret_cast<void*>(&hk_release)));
    if (!g_release) startlog::error(PRODUCT_TAG "The game's end: HOOK NOT IN: %s; it may crash as it closes, after everything is saved", addr::kTextureRelease.name);
}

bool installed() { return g_finish != nullptr; }

}  // namespace core::exitdlc
