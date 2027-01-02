// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "codepages.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <atomic>

namespace core::codepages {
namespace {

uintptr_t g_from = 0, g_to = 0;  // the game's code
std::atomic<unsigned> g_waited{0};

constexpr ULONG_PTR kExecuted = 8;      // ExceptionInformation[0]: the page may not be run
constexpr ULONGLONG kLongestMs = 1000;  // it is not coming back: a real fault, and the game's affair

bool runs(uintptr_t at) {
    MEMORY_BASIC_INFORMATION m{};
    return VirtualQuery(reinterpret_cast<const void*>(at), &m, sizeof(m)) && m.State == MEM_COMMIT && !(m.Protect & PAGE_GUARD) &&
           (m.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}

LONG CALLBACK on_exception(EXCEPTION_POINTERS* e) {
    const EXCEPTION_RECORD& r = *e->ExceptionRecord;
    if (r.ExceptionCode != EXCEPTION_ACCESS_VIOLATION || r.NumberParameters < 2 || r.ExceptionInformation[0] != kExecuted) return EXCEPTION_CONTINUE_SEARCH;
    // (The page that is not to be run may be the next one, where an instruction goes over the edge.)
    const uintptr_t at = r.ExceptionInformation[1], ip = e->ContextRecord->Rip;
    if (ip < g_from || ip >= g_to || at < g_from || at >= g_to) return EXCEPTION_CONTINUE_SEARCH;
    for (const ULONGLONG from = GetTickCount64(); !runs(at) || !runs(ip);) {
        if (GetTickCount64() - from > kLongestMs) return EXCEPTION_CONTINUE_SEARCH;
        SwitchToThread();
    }
    g_waited.fetch_add(1, std::memory_order_relaxed);
    return EXCEPTION_CONTINUE_EXECUTION;
}

}  // namespace

bool watch(uintptr_t from, uintptr_t to) {
    g_from = from;
    g_to = to;
    return AddVectoredExceptionHandler(0, &on_exception) != nullptr;
}

bool watch() {
    const auto image = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(image + reinterpret_cast<const IMAGE_DOS_HEADER*>(image)->e_lfanew);
    uintptr_t from = 0, to = 0;
    const IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++s) {
        if (!(s->Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        const uintptr_t at = image + s->VirtualAddress;
        if (!from || at < from) from = at;
        if (at + s->Misc.VirtualSize > to) to = at + s->Misc.VirtualSize;
    }
    return from && watch(from, to);
}

unsigned waited() { return g_waited.load(std::memory_order_relaxed); }

}  // namespace core::codepages
