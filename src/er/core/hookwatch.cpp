// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "hookwatch.h"

#ifdef PTC_WATCH_HOOKS  // (a release build has none of it)

#include "addr.h"
#include "log.h"

#undef mid_hook
#undef detour
#undef detour_abs
#undef redirect_call
#undef swap_pointer
#undef swap_pointer_abs
#undef patch

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace core {
namespace hookwatch {
namespace {

constexpr int kMost = 1024;
constexpr size_t kCodeSize = 32;
struct Hook {
    uintptr_t at;    // where it is: code, or the slot of a table or an import
    uintptr_t real;  // another module's function that is ours now, or 0
    const void* fn;  // our function; nullptr: a change of the code
    bool in;
    bool told;
};
// Plain memory: hooks are made from DllMain on, before any constructor of ours may have run.
Hook g_hooks[kMost];
volatile LONG g_count = 0;

// The notes on a page of their own: a write beside code that runs would cost the game its decoded instructions.
constexpr size_t kNotes = 0x1000;
static_assert(kNotes >= kMost);
uint8_t* pool() {
    static volatile PVOID made = nullptr;
    if (!made) {
        void* p = VirtualAlloc(nullptr, kNotes + kMost * kCodeSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        if (p && InterlockedCompareExchangePointer(&made, p, nullptr)) VirtualFree(p, 0, MEM_RELEASE);
    }
    return static_cast<uint8_t*>(made);
}

int known() { return (std::min)(static_cast<int>(g_count), kMost); }
int add(uintptr_t at, uintptr_t real, const void* fn) {
    const int i = static_cast<int>(InterlockedIncrement(&g_count)) - 1;
    if (i < kMost) g_hooks[i] = {at, real, fn, false, false};
    return i;
}
void in(int i, bool ok) {
    if (i < kMost) g_hooks[i].in = ok;
}
bool within(uintptr_t a, uintptr_t base) {
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    return a >= base && a - base < nt->OptionalHeader.SizeOfImage;
}
bool ours(const void* fn) { return within(reinterpret_cast<uintptr_t>(fn), reinterpret_cast<uintptr_t>(&__ImageBase)); }

// "KERNEL32.DLL!CreateFileW", or the module and how far in.
void export_name(uintptr_t a, char* out, size_t size) {
    HMODULE dll = nullptr;
    char path[MAX_PATH] = "";
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCSTR>(a), &dll) ||
        !GetModuleFileNameA(dll, path, sizeof(path))) {
        std::snprintf(out, size, "%llX", static_cast<unsigned long long>(a));
        return;
    }
    const char* name = std::strrchr(path, '\\') ? std::strrchr(path, '\\') + 1 : path;
    const auto base = reinterpret_cast<uintptr_t>(dll);
    __try {
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
        const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
        const auto* e = reinterpret_cast<const IMAGE_EXPORT_DIRECTORY*>(base + dir.VirtualAddress);
        const auto* names = reinterpret_cast<const uint32_t*>(base + e->AddressOfNames);
        const auto* places = reinterpret_cast<const uint16_t*>(base + e->AddressOfNameOrdinals);
        const auto* functions = reinterpret_cast<const uint32_t*>(base + e->AddressOfFunctions);
        for (uint32_t i = 0; dir.VirtualAddress && i < e->NumberOfNames; ++i) {
            if (base + functions[places[i]] != a) continue;
            std::snprintf(out, size, "%s!%s", name, reinterpret_cast<const char*>(base + names[i]));
            return;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    std::snprintf(out, size, "%s+%llX", name, static_cast<unsigned long long>(a - base));
}

std::string name_of(const Hook& h) {
    char text[MAX_PATH + 80];
    if (h.real || !within(h.at, image())) {
        export_name(h.real ? h.real : h.at, text, sizeof(text));
        return text;
    }
    const uintptr_t rva = h.at - image();
    const addr::Site* const s = addr::below(rva);
    if (s && s->rva == rva) return s->name;
    if (s && rva - s->rva < 0x400) {
        std::snprintf(text, sizeof(text), "%s+%llX", s->name, static_cast<unsigned long long>(rva - s->rva));
    } else {
        std::snprintf(text, sizeof(text), "%llX", static_cast<unsigned long long>(rva));
    }
    return text;
}

template <typename Want>
void list(const char* what, Want want) {
    std::string names;
    int n = 0;
    for (int i = 0; i < known(); ++i) {
        if (!g_hooks[i].in || !want(i)) continue;
        names += (n++ ? ", " : "") + name_of(g_hooks[i]);
    }
    if (n) LOG_INFO("[diag] coophooks: %s (%d): %s", what, n, names.c_str());
}

}  // namespace

const void* through(const void* fn, int i) {
    uint8_t* const p = pool();
    if (!p || i < 0 || i >= kMost) return fn;
    uint8_t* const code = p + kNotes + i * kCodeSize;
    const auto to_note = [&](size_t next) { return static_cast<int32_t>(p + i - (code + next)); };
    uint8_t made[kCodeSize] = {0x80, 0x3D, 0, 0, 0, 0, 0,      // cmp byte ptr [note], 0
                               0x75, 0x07,                     // jne on
                               0xC6, 0x05, 0, 0, 0, 0, 1,      // mov byte ptr [note], 1
                               0xFF, 0x25, 0, 0, 0, 0};        // on: jmp qword ptr [the next 8 bytes]
    const int32_t test = to_note(7), set = to_note(16);
    std::memcpy(made + 2, &test, 4);
    std::memcpy(made + 11, &set, 4);
    std::memcpy(made + 22, &fn, 8);
    std::memcpy(code, made, sizeof(made));
    FlushInstructionCache(GetCurrentProcess(), code, sizeof(made));
    return code;
}
bool ran(int i) {
    const uint8_t* const p = pool();
    return p && i >= 0 && i < kMost && p[i];
}

void report(bool all, char* out, size_t size) {
    int hooks = 0, run = 0;
    for (int i = 0; i < known(); ++i) {
        if (!g_hooks[i].in || !g_hooks[i].fn) continue;
        ++hooks;
        run += ran(i);
    }
    std::snprintf(out, size, "coophooks: %d of %d hooks have run since the start", run, hooks);
    LOG_INFO("[diag] %s", out);
    list("run for the first time since the last coophooks", [](int i) {
        Hook& h = g_hooks[i];
        const bool news = h.fn && !h.told && ran(i);
        h.told = h.told || news;
        return news;
    });
    if (all) list("have run", [](int i) { return g_hooks[i].fn && ran(i); });
    list("have NOT run", [](int i) { return g_hooks[i].fn && !ran(i); });
    list("changes of the code itself, nothing here can tell whether the game comes there", [](int i) { return !g_hooks[i].fn; });
}

}  // namespace hookwatch

using hookwatch::add;
using hookwatch::g_hooks;
using hookwatch::in;
using hookwatch::through;

bool watched_mid_hook(uintptr_t rva, const uint8_t* expect, size_t n, MidFn fn) {
    const int i = add(va(rva), 0, reinterpret_cast<const void*>(fn));
    const bool ok = mid_hook(rva, expect, n, reinterpret_cast<MidFn>(through(reinterpret_cast<const void*>(fn), i)));
    in(i, ok);
    return ok;
}
void* watched_detour(uintptr_t rva, const uint8_t* expect, size_t n, void* hook) {
    const int i = add(va(rva), 0, hook);
    void* const was = detour(rva, expect, n, const_cast<void*>(through(hook, i)));
    in(i, was != nullptr);
    return was;
}
void* watched_detour_abs(uintptr_t addr, const uint8_t* expect, size_t n, void* hook) {
    const int i = add(addr, 0, hook);
    void* const was = detour_abs(addr, expect, n, const_cast<void*>(through(hook, i)));
    in(i, was != nullptr);
    return was;
}
bool watched_redirect_call(uintptr_t site, uintptr_t target, const void* fn, uintptr_t* old) {
    const int i = add(va(site), 0, fn);
    const bool ok = redirect_call(site, target, through(fn, i), old);
    in(i, ok);
    return ok;
}
bool watched_swap_pointer_abs(uintptr_t slot, uintptr_t expect, const void* value, uintptr_t* old) {
    // One of ours is taken out again (savefile.cpp): what the slot holds is not the function it was given, but the way through.
    int before = -1;
    for (int i = 0; i < hookwatch::known(); ++i) {
        if (g_hooks[i].in && g_hooks[i].at == slot && g_hooks[i].fn == reinterpret_cast<const void*>(expect)) before = i;
    }
    if (before >= 0) expect = reinterpret_cast<uintptr_t>(through(g_hooks[before].fn, before));
    if (!hookwatch::ours(value)) {
        const bool ok = swap_pointer_abs(slot, expect, value, old);
        if (ok && before >= 0) in(before, false);
        return ok;
    }
    const int i = add(slot, before >= 0 ? g_hooks[before].real : hookwatch::within(expect, image()) ? 0 : expect, value);
    const bool ok = swap_pointer_abs(slot, expect, through(value, i), old);
    in(i, ok);
    if (ok && before >= 0) in(before, false);
    return ok;
}
bool watched_swap_pointer(uintptr_t slot, uintptr_t expect, const void* value, uintptr_t* old) {
    return watched_swap_pointer_abs(va(slot), va(expect), value, old);
}
bool watched_patch(uintptr_t rva, const void* expect, const void* repl, size_t n) {
    const bool ok = patch(rva, expect, repl, n);
    for (int i = 0; ok && i < hookwatch::known(); ++i) {
        if (g_hooks[i].in && g_hooks[i].at == va(rva)) return ok;  // in already, or put back (bytekeep.cpp)
    }
    if (ok) in(add(va(rva), 0, nullptr), true);
    return ok;
}

}  // namespace core

#endif
