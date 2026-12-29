// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "goldeneyes.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "addr.h"
#include "core/hook.h"
#include "fpsu_buildcfg.h"
#include "goldeneyes_rule.h"
#include "log.h"

namespace goldeneyes {
namespace {

std::atomic<bool> g_on{true};
bool g_in = false;
std::string g_why;
std::atomic<int> g_fell{0}, g_arcs{0};  // golden ones that fell while the setting was on, and those with a Rune Arc

const LotRow kRow = row();

// What the roll's look for a row leaves (5585C0).
struct Found {
    int lot;
    uint8_t table;
    const LotRow* row;
};
static_assert(offsetof(Found, row) == 8, "as the game has it");

using RowFn = void*(__fastcall*)(Found* out, int lot, uint8_t table, int journey);
void* __fastcall hk_row(Found* out, int lot, uint8_t table, int journey) {
    if (lot != kLot || table != 0) return core::at<std::remove_pointer_t<RowFn>>(addr::kDropRow)(out, lot, table, journey);
    out->lot = lot;
    out->table = table;
    out->row = &kRow;
    return out;
}

// ChrIns: its special effects are a list, first at [+178h]+8, each with its number at +8 and the next at +30h (4FA7F0).
bool has_effect(uintptr_t chr, bool (*wanted)(int)) {
    uintptr_t list = 0, at = 0;
    if (!chr || !core::read_ptr(chr + 0x178, &list) || !list || !core::read_ptr(list + 8, &at)) return false;
    for (int n = 0; at && n < 1000; ++n) {
        int effect = 0;
        if (!core::read(at + 8, &effect)) return false;
        if (wanted(effect)) return true;
        if (!core::read_ptr(at + 0x30, &at)) return false;
    }
    return false;
}

uintptr_t chr_of(uint64_t handle) {
    uintptr_t man = 0;
    if (!core::read_ptr(core::va(addr::kWorldChrMan), &man) || !man) return 0;
    return core::at<uintptr_t __fastcall(uintptr_t, const uint64_t*)>(addr::kChrByHandle)(man, &handle);
}

// (The last four go through as the game has them, whatever they are.)
using DropFn = int*(__fastcall*)(void* man, int* out, uint64_t handle, int lot, uint8_t table, uint8_t seen, uint32_t type, uint32_t value,
                                 uint32_t who, uint32_t dummy);
struct Drop {
    void* man;
    int* out;
    uint64_t handle;
    int lot;
    uint8_t table, seen;
    uint32_t type, value, who, dummy;

    int* call(int* to, int what, uint8_t from) const {
        return core::at<std::remove_pointer_t<DropFn>>(addr::kEnemyDrop)(man, to, handle, what, from, seen, type, value, who, dummy);
    }
    void enemys() const { call(out, lot, table); }
    bool golden() const { return has_effect(chr_of(handle), [](int effect) { return gold(effect); }); }
    bool ours() const {
        int dropped = 0;  // 0: nothing lies there
        call(&dropped, kLot, 0);
        return dropped != 0;
    }
};

int* __fastcall hk_drop(void* man, int* out, uint64_t handle, int lot, uint8_t table, uint8_t seen, uint32_t type, uint32_t value,
                        uint32_t who, uint32_t dummy) {
    const Drop drop{man, out, handle, lot, table, seen, type, value, who, dummy};
    const Fell what = fell(drop, g_on.load(std::memory_order_relaxed));
    if (what == Fell::kPlain) return out;
    const int all = ++g_fell, arcs = what == Fell::kArc ? ++g_arcs : g_arcs.load();
    if (all <= 300) {
        LOG_INFO("[golden] An enemy with golden eyes fell: %s (%d so far, %d with a Rune Arc)",
                 what == Fell::kArc ? "a Rune Arc lies there" : "no Rune Arc this time", all, arcs);
    }
    return out;
}

bool install() {
    if (!addr::matches(addr::kEnemyDropCall) || !addr::matches(addr::kDropRowCall1) || !addr::matches(addr::kDropRowCall2)) {
        g_why = "the game's code is not as expected";
        return false;
    }
    // The drop last: without our row in both places it must not ask for our lot.
    const bool in = core::redirect_call(addr::kDropRowCall1, addr::kDropRow, reinterpret_cast<const void*>(&hk_row)) &&
                    core::redirect_call(addr::kDropRowCall2, addr::kDropRow, reinterpret_cast<const void*>(&hk_row)) &&
                    core::redirect_call(addr::kEnemyDropCall, addr::kEnemyDrop, reinterpret_cast<const void*>(&hk_drop));
    if (!in) g_why = core::last_error();
    return in;
}

}  // namespace

void early() { g_in = install(); }

void report() {
    if (g_in) {
        LOG_INFO("[golden] Golden-eyed enemies may leave a Rune Arc: GoldenEyesRuneArc is %s", g_on ? "on" : "off");
    } else {
        LOG_ERROR("[golden] Golden-eyed enemies leave no Rune Arc: %s", g_why.c_str());
    }
}

void set_on(bool on) { g_on = on; }

bool command(const char* line, char* reply, unsigned size) {
    if (!FPSU_DIAGNOSTICS || std::strcmp(line, "golden") != 0) return false;
    std::snprintf(reply, size, "golden: %s, %s; %d golden ones fell, %d with a Rune Arc", g_in ? "in" : "NOT in", g_on ? "on" : "off", g_fell.load(),
                  g_arcs.load());
    return true;
}

}  // namespace goldeneyes
