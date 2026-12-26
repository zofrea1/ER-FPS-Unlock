// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "product.h"
#include "bytekeep.h"

#include "hook.h"
#include "startlog.h"

#include <atomic>
#include <cstdio>
#include <cstring>

namespace core::bytekeep {

namespace {

constexpr size_t kMost = 32;
struct Place {
    uintptr_t rva;
    size_t n;
    const char* what;
    uint8_t bytes[kMost];
    int times;
};
Place g_places[16];
int g_count = 0;  // set before the watch's thread starts
std::atomic<int> g_put_back{0};

void hex(const uint8_t* bytes, size_t n, char* out) {
    for (size_t i = 0; i < n; ++i) std::snprintf(out + i * 2, 3, "%02X", bytes[i]);
}

}  // namespace

bool keep(uintptr_t rva, size_t n, const char* what) {
    if (g_count >= static_cast<int>(sizeof(g_places) / sizeof(g_places[0])) || n == 0 || n > kMost) return false;
    Place& p = g_places[g_count];
    if (!core::read(core::va(rva), p.bytes, n)) return false;
    p.rva = rva;
    p.n = n;
    p.what = what;
    p.times = 0;
    ++g_count;
    return true;
}

const char* check() {
    for (int i = 0; i < g_count; ++i) {
        Place& p = g_places[i];
        if (core::bytes_match(p.rva, p.bytes, p.n)) continue;
        uint8_t now[kMost] = {};
        core::read(core::va(p.rva), now, p.n);
        if (!core::patch(p.rva, nullptr, p.bytes, p.n) || !core::bytes_match(p.rva, p.bytes, p.n)) {
            core::startlog::error(PRODUCT_TAG "FromSoftware server cut-off: the patched code at 0x%llX (%s) was changed and "
                                  "could not be put back (%s)", static_cast<unsigned long long>(p.rva), p.what,
                                  core::last_error());
            return p.what;
        }
        ++g_put_back;
        if (++p.times <= 5 || p.times % 100 == 0) {
            char was[kMost * 2 + 1] = {};
            hex(now, p.n, was);
            core::startlog::error(PRODUCT_TAG "FromSoftware server cut-off: the patched code at 0x%llX (%s) had been changed "
                                  "(to %s) and was put back (%d times so far); layer 1 held meanwhile",
                                  static_cast<unsigned long long>(p.rva), p.what, was, p.times);
        }
    }
    return nullptr;
}

int kept() { return g_count; }
int put_back() { return g_put_back.load(); }

}  // namespace core::bytekeep
