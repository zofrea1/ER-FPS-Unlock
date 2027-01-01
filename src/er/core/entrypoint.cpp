// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "entrypoint.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace core::entrypoint {
namespace {

constexpr size_t kEntry = 15;    // the four instructions
constexpr size_t kCallTo = 5;    // the call's distance in them
constexpr size_t kJump = 14;     // jmp [rip+0] and the address
constexpr size_t kHeaders = 0x1000;

std::string g_found;
uint8_t* g_cookie = nullptr;          // __security_init_cookie
uint8_t g_cookie_bytes[kJump];
void (*g_dearxan)() = nullptr;

bool put(uint8_t* at, const void* bytes, size_t n) {
    DWORD old = 0;
    if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old)) return false;
    std::memcpy(at, bytes, n);
    VirtualProtect(at, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, n);
    return true;
}

uint8_t* call_target(const uint8_t* entry) {
    int32_t by = 0;
    std::memcpy(&by, entry + kCallTo, 4);
    return const_cast<uint8_t*>(entry) + kCallTo + 4 + by;
}

// The game's main thread, at the entry point's call: first the function is itself again, then dearxan's turn, which runs it.
void on_cookie() {
    if (!put(g_cookie, g_cookie_bytes, kJump)) TerminateProcess(GetCurrentProcess(), 0xE47);  // (it would call itself for ever)
    g_dearxan();
}

bool from_file(uint32_t rva, uint8_t* out) {
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return false;
    const HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    static uint8_t headers[kHeaders];
    DWORD got = 0;
    size_t at = 0;
    bool ok = ReadFile(f, headers, kHeaders, &got, nullptr) && (at = file_offset(headers, got, rva)) != 0;
    LARGE_INTEGER to{};
    to.QuadPart = static_cast<LONGLONG>(at);
    ok = ok && SetFilePointerEx(f, to, nullptr, FILE_BEGIN) && ReadFile(f, out, kEntry, &got, nullptr) && got == kEntry;
    CloseHandle(f);
    return ok;
}

// "modengine2.dll+1234": where a jump at the entry point leads, through the jumps of a hook library. "": no jump.
std::string leads_to(const uint8_t* at) {
    for (int i = 0; i < 4; ++i) {
        MEMORY_BASIC_INFORMATION m{};
        if (!VirtualQuery(at, &m, sizeof(m)) || m.State != MEM_COMMIT) return "";
        if (at[0] == 0xE9) {
            int32_t by = 0;
            std::memcpy(&by, at + 1, 4);
            at += 5 + by;
        } else if (at[0] == 0xFF && at[1] == 0x25) {
            int32_t by = 0;
            std::memcpy(&by, at + 2, 4);
            const uint8_t* to = nullptr;
            SIZE_T n = 0;
            if (!ReadProcessMemory(GetCurrentProcess(), at + 6 + by, &to, sizeof(to), &n)) return "";
            at = to;
        } else {
            if (i == 0) return "";
            break;
        }
    }
    HMODULE module = nullptr;
    wchar_t path[MAX_PATH] = L"";
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(at), &module) || !GetModuleFileNameW(module, path, MAX_PATH)) {
        return "memory of no module";
    }
    const wchar_t* name = std::wcsrchr(path, L'\\');
    char out[MAX_PATH * 3 + 24], utf8[MAX_PATH * 3] = "";
    WideCharToMultiByte(CP_UTF8, 0, name ? name + 1 : path, -1, utf8, sizeof(utf8), nullptr, nullptr);
    std::snprintf(out, sizeof(out), "%s+%llX", utf8, static_cast<unsigned long long>(at - reinterpret_cast<uint8_t*>(module)));
    return out;
}

}  // namespace

bool is_crt_entry(const unsigned char* b, size_t size) {
    static const uint8_t kSub[] = {0x48, 0x83, 0xEC, 0x28, 0xE8}, kAdd[] = {0x48, 0x83, 0xC4, 0x28};
    return size >= kEntry && !std::memcmp(b, kSub, 5) && !std::memcmp(b + 9, kAdd, 4) && (b[13] == 0xE9 || b[13] == 0xEB);
}

size_t file_offset(const unsigned char* h, size_t size, unsigned rva) {
    const auto at = [&](size_t i, size_t n) -> uint32_t {
        uint32_t v = 0;
        if (i + n <= size) std::memcpy(&v, h + i, n);
        return v;
    };
    const size_t pe = at(0x3C, 4);
    if (at(0, 2) != 0x5A4D || at(pe, 4) != 0x4550) return 0;
    const uint32_t sections = at(pe + 6, 2);
    size_t s = pe + 24 + at(pe + 20, 2);
    for (uint32_t i = 0; i < sections; ++i, s += 40) {
        const uint32_t from = at(s + 12, 4), raw_size = at(s + 16, 4), raw = at(s + 20, 4);
        if (raw && rva >= from && rva - from < raw_size) return raw + (rva - from);
    }
    return 0;
}

bool with_games_own(void (*start_dearxan)()) {
    auto* const base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const uint32_t rva = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew)->OptionalHeader.AddressOfEntryPoint;
    uint8_t* const entry = base + rva;
    uint8_t games[kEntry], now[kEntry];
    std::memcpy(now, entry, kEntry);
    if (is_crt_entry(now, kEntry) || !from_file(rva, games) || !std::memcmp(games, now, kEntry)) {
        start_dearxan();
        return true;
    }
    const std::string to = leads_to(entry);
    g_found = to.empty() ? "another mod has changed the game's first instructions" : "another mod has put a jump to " + to + " at the game's entry point";
    if (!is_crt_entry(games, kEntry) || !put(entry, games, kEntry)) {
        start_dearxan();
        return false;
    }
    start_dearxan();
    uint8_t* const cookie = entry + (call_target(games) - games);
    uint8_t* const hooked = call_target(entry);
    bool ok = hooked != cookie;  // (else dearxan has not turned the call to itself: it has called back already, or will on a thread)
    if (ok) {
        g_cookie = cookie;
        g_dearxan = reinterpret_cast<void (*)()>(hooked);
        std::memcpy(g_cookie_bytes, cookie, kJump);
        uint8_t jump[kJump] = {0xFF, 0x25};
        void (*const ours)() = &on_cookie;
        std::memcpy(jump + 6, &ours, 8);
        ok = put(cookie, jump, kJump);
    }
    // (Failed: dearxan's call stays in, and the other mod's jump is gone. Better than a game without its protection's end.)
    if (ok || hooked == cookie) put(entry, now, kEntry);
    return ok;
}

std::string found() { return g_found; }

}  // namespace core::entrypoint
