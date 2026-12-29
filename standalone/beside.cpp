// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "beside.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "core/hook.h"

#include <cstdint>
#include <cstdio>

namespace beside {
namespace {

// The bytes are the game's own (2.7.2.0).
struct Place {
    uintptr_t rva;
    size_t size;
    uint8_t game[6];
};
constexpr Place kPlaces[] = {
    {0x3C10AD, 5, {0xE8, 0x9E, 0x7C, 0x02, 0x00}},
    {0x5739BB, 6, {0x0F, 0x85, 0x97, 0x00, 0x00, 0x00}},
    {0x8D2E72, 1, {0x7E}},
};
constexpr int kCount = static_cast<int>(sizeof(kPlaces) / sizeof(kPlaces[0]));

// The name that starts at `from`, up to the next ", ".
std::string name_at(const std::string& list, size_t from) {
    const size_t end = list.find(", ", from);
    return list.substr(from, end == std::string::npos ? std::string::npos : end - from);
}

bool holds(const std::string& list, const std::string& name) {
    for (size_t at = 0; at < list.size();) {
        const std::string one = name_at(list, at);
        if (one == name) return true;
        at += one.size() + 2;
    }
    return false;
}

}  // namespace

bool loaded() { return GetModuleHandleW(L"ersc.dll") != nullptr; }

int changes_in() {
    int in = 0;
    for (const Place& p : kPlaces) in += !core::bytes_match(p.rva, p.game, p.size);
    return in;
}

std::string describe() {
    char out[120];
    std::snprintf(out, sizeof(out), "ersc.dll is %s, and %d of the %d changes looked for are in the game's code",
                  loaded() ? "in the game" : "NOT in the game", changes_in(), kCount);
    return out;
}

std::string gone(const std::string& before, const std::string& now) {
    std::string out;
    if (before == "none") return out;
    for (size_t at = 0; at < before.size();) {
        const std::string one = name_at(before, at);
        at += one.size() + 2;
        if (one == "kFrameTarget" || holds(now, one)) continue;
        if (!out.empty()) out += ", ";
        out += one;
    }
    return out;
}

}  // namespace beside
