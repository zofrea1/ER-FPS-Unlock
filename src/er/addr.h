// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: every address in the game's executable, by name (BRIEF A2). The game still gets updates, so no RVA stands in
// the code: src/er/addresses.txt has one line for each, tools/er_addresses.py makes the tables from it (and finds them
// again in a new executable), and the DLL carries one table for each version it supports, picked by the executable's time
// stamp and size. An unknown version: nothing is known, and the co-op stays off (core/cutoff.h).
//
//   core::at<T>(addr::kFoo)                an address (converts to its RVA)
//   addr::detour(addr::kFoo, &hk_foo)      a hook at a site with expected bytes (`add ... --code N`)
//   addr::mid_hook(addr::kFoo, &on_foo)
//   addr::patch(addr::kFoo, bytes, n)      the first n of its bytes written over, all of them checked first
//
// The names start with k as constants do; they are filled in once, by select(), before anything uses them.

#include "core/hook.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace addr {

struct Site {
    uintptr_t rva;        // 0: no version selected
    const uint8_t* code;  // the bytes expected there; null: an address alone
    uint32_t size;        // of `code`
    bool encrypted;       // Arxan keeps the code encrypted until dearxan has run: `code` cannot be checked before
    const char* name;
    operator uintptr_t() const { return rva; }
};

#include "addresses.inc"
#define ER_DECLARE(name) extern Site name;
ER_ADDRESSES(ER_DECLARE)
#undef ER_DECLARE

// The table of the executable with this time stamp and image size. False: there is none, every address stays 0.
bool select(uint32_t stamp, uint32_t image_size);
const char* version();             // "2.7.2.0"; "" before select() or with an unknown executable
const char* supported_versions();  // "2.7.2.0" or "2.7.2.0, 2.8.0.0", for messages

// The first site whose bytes in the running game are not the expected ones, or null. `neutered`: dearxan has run, so the
// encrypted sites are checked too. Only before the first hook goes in.
const Site* first_changed(bool neutered);
// The site at `rva`, or the last one before it; null: none before it.
const Site* below(uintptr_t rva);
// The names of all sites whose bytes are not the expected ones now: those with a hook or a patch in. "none".
std::string changed_list();

// The hook toolkit (core/hook.h) with a site's own expected bytes. False / null for a site without them.
inline bool matches(const Site& s) { return s.rva && s.code && core::bytes_match(s.rva, s.code, s.size); }
inline void* detour(const Site& s, void* hook) {
    return s.rva && s.code ? core::detour(s.rva, s.code, s.size, hook) : nullptr;
}
inline bool mid_hook(const Site& s, core::MidFn fn) {
    return s.rva && s.code && core::mid_hook(s.rva, s.code, s.size, fn);
}
inline bool patch(const Site& s, const void* bytes, size_t n) {
    return n <= s.size && matches(s) && core::patch(s.rva, s.code, bytes, n);
}

}  // namespace addr
