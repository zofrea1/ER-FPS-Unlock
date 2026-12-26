// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "startfault.h"

#include <cstdio>
#include <string>

#include "addr.h"
#include "core/hook.h"
#include "core/startlog.h"

namespace startfault {
namespace {

struct Guarded {
    bool read(uintptr_t at, void* out, size_t n) const { return core::read(at, out, n); }
    bool write(uintptr_t at, const void* in, size_t n) const { return core::write(at, in, n); }
};

std::string say(const char* name, uint32_t size, const Ended& e) {
    static const char* const kWhat[] = {"ends with a zero now", "not there, left alone", "not readable, left alone",
                                        "no line end: left alone", "could not be written"};
    char s[128];
    if (e.what == Ended::NotThere || e.what == Ended::Unreadable) {
        std::snprintf(s, sizeof(s), "%s %u bytes, %s", name, size, kWhat[e.what]);
    } else {
        std::snprintf(s, sizeof(s), "%s %u bytes, last byte %02X, %s", name, size, e.last, kWhat[e.what]);
    }
    return s;
}

using UnicodeListsFn = uint32_t (*)(char*, uint32_t, char*, uint32_t);
UnicodeListsFn g_unicode_lists = nullptr;

// Once in a process, when both files are there (CSScaleformStep::STEP_WaitUnicodeLoad).
uint32_t hk_unicode_lists(char* data, uint32_t data_size, char* brackets, uint32_t brackets_size) {
    const Ended a = end_text(Guarded{}, reinterpret_cast<uintptr_t>(data), data_size);
    const Ended b = end_text(Guarded{}, reinterpret_cast<uintptr_t>(brackets), brackets_size);
    uintptr_t end = 0;
    char heap[32] = "not read";
    if (addr::kMainHeap.rva && core::read_ptr(core::va(addr::kMainHeap) + 0x30, &end)) {
        std::snprintf(heap, sizeof(heap), "%llX", static_cast<unsigned long long>(end));
    }
    const bool fine = a.what == Ended::Mended && b.what == Ended::Mended;
    (fine ? core::startlog::info : core::startlog::error)(
        "[start] The game's lists for text from right to left: %s; %s. The heap's end: %s. Its crash at a start: would have been hit: %s",
        say("UnicodeData", data_size, a).c_str(), say("BidiBrackets", brackets_size, b).c_str(), heap, a.hit || b.hit ? "yes" : "no");
    return g_unicode_lists(data, data_size, brackets, brackets_size);
}

}  // namespace

void early() {
    g_unicode_lists = reinterpret_cast<UnicodeListsFn>(addr::detour(addr::kUnicodeLists, reinterpret_cast<void*>(&hk_unicode_lists)));
    if (!g_unicode_lists) {
        core::startlog::error("[start] The game's crash at a start is NOT mended (about one start in 128 can meet it): %s", core::last_error());
    }
}

}  // namespace startfault
