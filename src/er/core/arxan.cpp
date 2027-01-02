// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "arxan.h"

#include "entrypoint.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstddef>
#include <cstdio>

// dearxan's C interface (third_party/dearxan/include/dearxan.h). Its C++ wrapper (namespace dearxan) is not used: the
// plain callback is all this needs.
#include "dearxan.h"

#pragma comment(lib, "synchronization.lib")  // WakeByAddressAll

namespace core::arxan {

namespace {

void (*g_done)(const Status&) = nullptr;
volatile bool g_neutered = false;

void __cdecl callback(const dearxan::detail::DearxanResult* r, void*) {
    Status s;
    if (r) {
        // Fields past the size dearxan reports are not read (its ABI rule).
        const size_t size = r->result_size;
        auto has = [size](size_t end) { return end <= size; };
        if (has(offsetof(dearxan::detail::DearxanResult, status) + sizeof(int))) s.status = r->status;
        s.success = s.status == dearxan::detail::DearxanSuccess;
        if (!s.success && has(offsetof(dearxan::detail::DearxanResult, error_msg_size) + sizeof(size_t)) &&
            r->error_msg && r->error_msg_size) {
            s.error.assign(r->error_msg, r->error_msg_size);
        }
        if (has(offsetof(dearxan::detail::DearxanResult, is_arxan_detected) + 1)) s.detected = r->is_arxan_detected;
        if (has(offsetof(dearxan::detail::DearxanResult, is_executing_entrypoint) + 1)) {
            s.at_entry_point = r->is_executing_entrypoint;
        }
    }
    g_neutered = s.success && s.detected;
    if (g_done) g_done(s);
}

// A dearxan keeps a list of what is to be called after Arxan's stub, in a mapping named after the process that every dearxan from 0.5.3 on
// shares (me3 has such a one, or an older one that we do not see). The first of them patches the entry point; each later call adds to the list.
// Called once the entry point has been passed it starts a thread for its entry, and that one waits for the end of the first round: too late for
// us, and it says that no Arxan was seen. Standing at the entry point ourselves (another program's dearxan has called here and waits) we do
// what its first round does: see to it that the list is there with the round not yet over, take our entry out, call it, and end the round.
struct alignas(16) Round {
    SLIST_HEADER list;
    volatile LONG done;
    bool arxan;
};
struct Shared {  // the mapping
    Round* round;
    size_t size;
    SRWLOCK lock;
    bool poisoned;
};
Round g_round;

bool readable(const void* p, size_t bytes, bool code) {
    MEMORY_BASIC_INFORMATION m{};
    if (!p || !VirtualQuery(p, &m, sizeof(m)) || m.State != MEM_COMMIT || (m.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return false;
    if (reinterpret_cast<uintptr_t>(p) + bytes > reinterpret_cast<uintptr_t>(m.BaseAddress) + m.RegionSize) return false;
    return !code || (m.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}

// The list that our dearxan will use; null: it is not as known.
Round* open_round() {
    wchar_t name[64];
    swprintf_s(name, L"Local\\DEARXAN_SCHEDULED_AFTER_ARXAN_%lu", GetCurrentProcessId());
    // (Its handle and its view stay open: the mapping lasts as long as the process.)
    const HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Shared), name);
    auto* shared = map ? static_cast<Shared*>(MapViewOfFile(map, FILE_MAP_WRITE | FILE_MAP_READ, 0, 0, sizeof(Shared))) : nullptr;
    if (!shared) return nullptr;
    AcquireSRWLockExclusive(&shared->lock);
    if (!shared->round && !shared->poisoned) {
        InitializeSListHead(&g_round.list);
        g_round.arxan = true;
        shared->round = &g_round;
        shared->size = sizeof(Round);
    }
    Round* const r = shared->size >= sizeof(Round) && !shared->poisoned ? shared->round : nullptr;
    ReleaseSRWLockExclusive(&shared->lock);
    return r && reinterpret_cast<uintptr_t>(r) % alignof(Round) == 0 && readable(r, sizeof(Round), false) ? r : nullptr;
}

void run_round(void (*add)()) {
    Round* const r = open_round();
    if (!r) return add();  // (then the callback comes on a thread, and the co-op says that it does not start)
    const LONG was = InterlockedExchange(&r->done, 0);
    add();
    for (SLIST_ENTRY* e = InterlockedFlushSList(&r->list); e && readable(e, 2 * sizeof(void*), false); e = e->Next) {
        void* const call = reinterpret_cast<void**>(e)[1];  // (the entry: the next one, and the function)
        if (readable(call, 1, true)) reinterpret_cast<void (*)(bool, bool)>(call)(true, true);
    }
    // Ours alone: over. Another's: as it was, its own round goes on when we return.
    InterlockedExchange(&r->done, r == &g_round ? 1 : was);
    WakeByAddressAll(const_cast<LONG*>(&r->done));
}

}  // namespace

void neuter(void (*done)(const Status& status), bool at_entry) {
    g_done = done;
    const auto add = [] { dearxan::detail::dearxan_neuter_arxan(&callback, nullptr); };
    if (at_entry) run_round(add);
    else entrypoint::with_games_own(add);
}

bool neutered() { return g_neutered; }

std::string describe(const Status& s) {
    char line[512];
    const char* what = s.status == dearxan::detail::DearxanSuccess ? "success"
                       : s.status == dearxan::detail::DearxanError ? "error"
                       : s.status == dearxan::detail::DearxanPanic ? "panic"
                                                                    : "unknown status";
    std::snprintf(line, sizeof(line), "dearxan %s (status %d): Arxan %s, callback %s%s%s", what, s.status,
                  s.detected ? "detected" : "not detected",
                  s.at_entry_point ? "at the game's entry point" : "on a thread of its own",
                  s.error.empty() ? "" : ": ", s.error.c_str());
    const std::string found = entrypoint::found();
    return found.empty() ? line : line + (" (" + found + ")");
}

}  // namespace core::arxan
