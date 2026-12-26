// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "product.h"
#include "exitdlc.h"

#include "addr.h"
#include "hook.h"
#include "log.h"
#include "startlog.h"

#include <windows.h>

#include <cstdint>

namespace core::exitdlc {
namespace {

void (*g_finish)(uintptr_t step) = nullptr;
void (*g_at_end)(bool here) = nullptr;

constexpr uintptr_t kSaveMachine = 0xB80, kSaveAsked = 0xB72, kProfileAsked = 0xB73;  // of GameMan

bool all_saved() {
    const auto game = *core::at<uintptr_t>(addr::kGameMan);
    if (!game) return false;
    const int machine = *core::ptr<int>(game + kSaveMachine), asked = *core::ptr<uint8_t>(game + kSaveAsked), profile = *core::ptr<uint8_t>(game + kProfileAsked);
    if (!machine && !asked && !profile) return true;
    LOG_INFO(PRODUCT_TAG "The game ends: a save is still under way (%d, %d, %d), so it takes itself down as it always does", machine, asked, profile);
    return false;
}

void hk_finish(uintptr_t step) {
    if (all_saved()) {
        core::at<void __fastcall()>(addr::kSaveShaders)();
        LOG_INFO(PRODUCT_TAG "The game ends: everything is saved, its finished shaders too, and the process ends here (exitdlc.h)");
        if (g_at_end) g_at_end(true);
        TerminateProcess(GetCurrentProcess(), 0);
    }
    if (const auto dlc = *core::at<uintptr_t>(addr::kCSDlc)) {
        core::at<void __fastcall(uintptr_t, bool)>(addr::kDlcTakeOff)(dlc, true);
        LOG_INFO(PRODUCT_TAG "The game ends: it has taken the DLC's archive off first (exitdlc.h)");
    } else {
        LOG_INFO(PRODUCT_TAG "The game ends: its DLC object is gone already, nothing done (exitdlc.h)");
    }
    if (g_at_end) g_at_end(false);
    g_finish(step);
}

}  // namespace

void install(void (*at_end)(bool here)) {
    g_at_end = at_end;
    g_finish = reinterpret_cast<decltype(g_finish)>(addr::detour(addr::kGameFlowFinish, reinterpret_cast<void*>(&hk_finish)));
    if (!g_finish) startlog::error(PRODUCT_TAG "The game's end: HOOK NOT IN: %s; it may crash as it closes, after everything is saved", addr::kGameFlowFinish.name);
}

bool installed() { return g_finish != nullptr; }

}  // namespace core::exitdlc
