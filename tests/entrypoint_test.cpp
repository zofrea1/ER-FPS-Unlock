// SPDX-License-Identifier: GPL-3.0-or-later
// src/er/core/entrypoint.cpp against this program itself: its C runtime's entry point is made like the game's. Another mod's jump is
// put there, a stand-in for dearxan turns the call to itself as dearxan does, and then the program's own __security_init_cookie is called.
#include "core/entrypoint.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {
int g_failed = 0, g_checks = 0;
void check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) ++g_failed, std::printf("FAILED: %s\n", what);
}
uint8_t* g_entry;
uint8_t g_games[15];
int g_starts = 0, g_turns = 0, g_saw_games = 0, g_cookie_whole = 0;
uint8_t g_cookie_games[14];
bool g_turn_it = true;

uint8_t* cookie() {
    int32_t by;
    std::memcpy(&by, g_games + 5, 4);
    return g_entry + 9 + by;
}
void write(uint8_t* at, const void* b, size_t n) {
    DWORD old;
    VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old);
    std::memcpy(at, b, n);
    VirtualProtect(at, n, old, &old);
}
__declspec(noinline) void dearxans_turn() {  // as dearxan: the call is itself again, the function runs, then the callback
    write(g_entry + 5, g_games + 5, 4);
    g_cookie_whole += !std::memcmp(cookie(), g_cookie_games, 14);
    reinterpret_cast<void (*)()>(cookie())();
    ++g_turns;
}
void start_dearxan() {
    ++g_starts;
    g_saw_games += !std::memcmp(g_entry, g_games, 15);
    if (!g_turn_it) return;
    const int32_t by = static_cast<int32_t>(reinterpret_cast<uint8_t*>(&dearxans_turn) - (g_entry + 9));
    write(g_entry + 5, &by, 4);
}
}  // namespace

int main() {
    using namespace core::entrypoint;
    auto* base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    g_entry = base + nt->OptionalHeader.AddressOfEntryPoint;
    std::memcpy(g_games, g_entry, 15);
    check(is_crt_entry(g_games, 15), "this program's entry point is made like the game's");
    std::memcpy(g_cookie_games, cookie(), 14);
    check(file_offset(base, 0x400, nt->OptionalHeader.AddressOfEntryPoint) != 0, "the entry point's place in the file");
    check(file_offset(base, 0x400, 0x7FFFFFF0) == 0 && file_offset(base, 0x10, 0x1000) == 0, "a place that is in no section, or half a header");

    check(with_games_own(&start_dearxan) && g_starts == 1 && found().empty(), "an untouched game: dearxan is started and nothing else");
    check(g_entry[5] != g_games[5] || g_entry[6] != g_games[6], "... and its call stays turned");
    write(g_entry, g_games, 15);

    uint8_t jumped[15];
    std::memset(jumped, 0xCC, sizeof(jumped));  // (Detours fills the rest of the instructions it covers)
    jumped[0] = 0xE9;
    const int32_t by = static_cast<int32_t>(reinterpret_cast<uint8_t*>(&check) - (g_entry + 5));
    std::memcpy(jumped + 1, &by, 4);
    std::memcpy(jumped + 9, g_games + 9, 6);
    write(g_entry, jumped, 15);
    g_starts = g_saw_games = 0;
    check(with_games_own(&start_dearxan), "behind another mod's jump: in");
    check(g_starts == 1 && g_saw_games == 1, "dearxan is shown the game's own bytes");
    check(!std::memcmp(g_entry, jumped, 15), "the other mod's jump is back");
    check(found().find("entrypoint_test.exe+") != std::string::npos, "the log names whose jump it is");
    check(std::memcmp(cookie(), g_cookie_games, 14) != 0, "the way to dearxan is in the function");
    write(g_entry, g_games, 15);  // the other mod takes its jump away and writes the game's bytes back
    reinterpret_cast<void (*)()>(cookie())();
    check(g_turns == 1 && g_cookie_whole == 1, "dearxan has its turn once, and the function's bytes are back before it");
    check(!std::memcmp(cookie(), g_cookie_games, 14) && !std::memcmp(g_entry, g_games, 15), "everything as the game has it");
    reinterpret_cast<void (*)()>(cookie())();
    check(g_turns == 1, "a second call is the game's own");

    write(g_entry, jumped, 15);
    g_turn_it = false;
    check(!with_games_own(&start_dearxan), "dearxan turned nothing: said so");
    check(!std::memcmp(g_entry, jumped, 15) && !std::memcmp(cookie(), g_cookie_games, 14), "... and all is as it was found");
    write(g_entry, g_games, 15);
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed != 0;
}
