// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "product.h"
#include "cutoff.h"

#include "addr.h"
#include "bytekeep.h"
#include "fpsu_buildcfg.h"
#include "hook.h"
#include "imports.h"
#include "startlog.h"

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>

#include <intrin.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <cwchar>

namespace core::cutoff {

void report();

namespace {

const char* g_why = "";
std::atomic<int> g_lookups{0};
std::atomic<int> g_http{0};
std::atomic<int> g_sockets{0};
std::atomic<int> g_logins{0};
std::atomic<int> g_leaks{0};
std::atomic<int> g_lookups_passed{0};
std::atomic<int> g_http_passed{0};
std::atomic<int> g_destinations{0};
// Set in DllMain as soon as the name lookups are followed, before anything else is checked, and never cleared: whatever
// fails after that, the refusals already in stay for the run (D42: doubt means offline).
std::atomic<bool> g_armed{false};
bool g_names_in = false;   // every name lookup function there is refuses
bool g_other_exe = false;  // the executable is not the one the co-op is made for
bool g_socket_guard = true;
// Whole, with nothing left out by a test key: what allow_steam_sessions() asks.
std::atomic<bool> g_layer1{false};  // the names, WinHTTP and the sockets of the game's own code are refused
std::atomic<bool> g_layer2{false};  // the login's connection, the offline switch and the watch are in

// ------------------------------------------------------------------ the modules
uintptr_t g_exe_lo = 0, g_exe_hi = 0;  // eldenring.exe's image
uintptr_t g_ws2_lo = 0, g_ws2_hi = 0;  // ws2_32.dll's (its functions call one another: not callers of interest)

bool module_range(HMODULE m, uintptr_t* lo, uintptr_t* hi) {
    if (!m) return false;
    const auto base = reinterpret_cast<uintptr_t>(m);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    *lo = base;
    *hi = base + nt->OptionalHeader.SizeOfImage;
    return true;
}

bool from_game(const void* ret) {
    const auto a = reinterpret_cast<uintptr_t>(ret);
    return a >= g_exe_lo && a < g_exe_hi;
}

bool from_ws2(const void* ret) {
    const auto a = reinterpret_cast<uintptr_t>(ret);
    return a >= g_ws2_lo && a < g_ws2_hi;
}

// "eldenring+1234ABC" / "steamclient64.dll+5678" for a log line.
void describe_caller(const void* ret, char* out, size_t size) {
    const auto a = reinterpret_cast<uintptr_t>(ret);
    if (from_game(ret)) {
        std::snprintf(out, size, "eldenring+%llX", static_cast<unsigned long long>(a - g_exe_lo));
        return;
    }
    void* base = nullptr;
    wchar_t path[MAX_PATH] = {};
    if (!RtlPcToFileHeader(const_cast<void*>(ret), &base) || !base ||
        !GetModuleFileNameW(static_cast<HMODULE>(base), path, MAX_PATH)) {
        std::snprintf(out, size, "%p (no module)", ret);
        return;
    }
    const wchar_t* slash = std::wcsrchr(path, L'\\');
    char name[128];
    WideCharToMultiByte(CP_UTF8, 0, slash ? slash + 1 : path, -1, name, sizeof(name), nullptr, nullptr);
    std::snprintf(out, size, "%s+%llX", name, static_cast<unsigned long long>(a - reinterpret_cast<uintptr_t>(base)));
}

// ------------------------------------------------------------------ 1a. name lookups
// Refused whoever asks: any FromSoftware name (the server is gr-prod-steam.fromsoftware-game.net), Epic's (EOS and Easy
// Anti-Cheat, through eossdk-win64-shipping.dll, which the game starts with every run), and the .invalid names (RFC 6761:
// never resolve). With the socket guard, every lookup of the game's own code as well (below). What kind it is, for the
// log; null: not refused.
const char* refused_name(const char* name) {
    if (!name) return nullptr;
    char low[256];
    size_t n = 0;
    for (; name[n] && n + 1 < sizeof(low); ++n) {
        const char c = name[n];
        low[n] = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }
    low[n] = 0;
    if (std::strstr(low, "fromsoft")) return "a FromSoftware name";
    // The test builds' alone: a big mod's own server (Elden Ring Reforged asks it for its news at each start). A player's game may ask it.
    if (FPSU_DIAGNOSTICS && std::strstr(low, "erreforged")) return "a name of Elden Ring Reforged's, which no test game asks";
    if (std::strstr(low, "epicgames") || std::strstr(low, "easyanticheat") || std::strstr(low, "eac-cdn")) {
        return "a name of Epic's (EOS, Easy Anti-Cheat)";
    }
    return n >= 8 && std::strcmp(low + n - 8, ".invalid") == 0 ? "a name that never resolves" : nullptr;
}

void narrow(const wchar_t* name, char* out, size_t size) {
    size_t n = 0;
    for (; name && name[n] && n + 1 < size; ++n) out[n] = name[n] < 0x80 ? static_cast<char>(name[n]) : '?';
    out[n] = 0;
}

// True: refuse this lookup. Logs it either way (the first 200 of each kind, then every hundredth).
bool refuse_lookup(const char* api, const char* name, const void* ret) {
    if (!g_armed.load() || !name || !name[0]) return false;
    const char* kind = refused_name(name);
    const bool game = from_game(ret);
    char who[192];
    if (kind || (game && g_socket_guard)) {
        const int n = ++g_lookups;
        if (n <= 200 || n % 100 == 0) {
            describe_caller(ret, who, sizeof(who));
            startlog::info(PRODUCT_TAG "FromSoftware server cut-off: REFUSED the name lookup of %s (%s by %s; %s; %d refused "
                           "so far)", name, api, who,
                           kind ? kind : "the game's own code looks up no other server", n);
        }
        return true;
    }
    if (from_ws2(ret)) return false;  // one lookup function calling the next: already noted
    if (game) {
        // Only with the socket guard off.
        ++g_leaks;
        describe_caller(ret, who, sizeof(who));
        startlog::error(PRODUCT_TAG "CUT-OFF LEAK: the game's own code looked up %s (%s by %s), which is not a FromSoftware "
                        "name, and SocketGuard is off: the lookup passed", name, api, who);
        return false;
    }
    const int n = ++g_lookups_passed;
    if (n <= 100 || n % 100 == 0) {
        describe_caller(ret, who, sizeof(who));
        startlog::info(PRODUCT_TAG "FromSoftware server cut-off: name lookup passed: %s (%s by %s, not the game's own code; %d "
                       "passed so far)", name, api, who, n);
    }
    return false;
}

bool refuse_lookup(const char* api, const wchar_t* name, const void* ret) {
    if (!name) return false;
    char text[256];
    narrow(name, text, sizeof(text));
    return refuse_lookup(api, text, ret);
}

using GetAddrInfoAFn = INT(WSAAPI*)(PCSTR, PCSTR, const ADDRINFOA*, PADDRINFOA*);
using GetAddrInfoWFn = INT(WSAAPI*)(PCWSTR, PCWSTR, const ADDRINFOW*, PADDRINFOW*);
using GetAddrInfoExAFn = INT(WSAAPI*)(PCSTR, PCSTR, DWORD, LPGUID, const ADDRINFOEXA*, PADDRINFOEXA*, timeval*,
                                      LPOVERLAPPED, LPLOOKUPSERVICE_COMPLETION_ROUTINE, LPHANDLE);
using GetAddrInfoExWFn = INT(WSAAPI*)(PCWSTR, PCWSTR, DWORD, LPGUID, const ADDRINFOEXW*, PADDRINFOEXW*, timeval*,
                                      LPOVERLAPPED, LPLOOKUPSERVICE_COMPLETION_ROUTINE, LPHANDLE);
using GetHostByNameFn = hostent*(WSAAPI*)(const char*);
GetAddrInfoAFn g_getaddrinfo = nullptr;
GetAddrInfoWFn g_getaddrinfo_w = nullptr;
GetAddrInfoExAFn g_getaddrinfo_ex_a = nullptr;
GetAddrInfoExWFn g_getaddrinfo_ex_w = nullptr;
GetHostByNameFn g_gethostbyname = nullptr;

INT WSAAPI hk_getaddrinfo(PCSTR node, PCSTR service, const ADDRINFOA* hints, PADDRINFOA* result) {
    if (refuse_lookup("getaddrinfo", node, _ReturnAddress())) {
        if (result) *result = nullptr;
        WSASetLastError(WSAHOST_NOT_FOUND);
        return WSAHOST_NOT_FOUND;
    }
    return g_getaddrinfo(node, service, hints, result);
}

INT WSAAPI hk_getaddrinfo_w(PCWSTR node, PCWSTR service, const ADDRINFOW* hints, PADDRINFOW* result) {
    if (refuse_lookup("GetAddrInfoW", node, _ReturnAddress())) {
        if (result) *result = nullptr;
        WSASetLastError(WSAHOST_NOT_FOUND);
        return WSAHOST_NOT_FOUND;
    }
    return g_getaddrinfo_w(node, service, hints, result);
}

INT WSAAPI hk_getaddrinfo_ex_a(PCSTR name, PCSTR service, DWORD ns, LPGUID id, const ADDRINFOEXA* hints,
                               PADDRINFOEXA* result, timeval* timeout, LPOVERLAPPED ov,
                               LPLOOKUPSERVICE_COMPLETION_ROUTINE done, LPHANDLE handle) {
    if (refuse_lookup("GetAddrInfoExA", name, _ReturnAddress())) {
        if (result) *result = nullptr;
        WSASetLastError(WSAHOST_NOT_FOUND);
        return WSAHOST_NOT_FOUND;
    }
    return g_getaddrinfo_ex_a(name, service, ns, id, hints, result, timeout, ov, done, handle);
}

INT WSAAPI hk_getaddrinfo_ex_w(PCWSTR name, PCWSTR service, DWORD ns, LPGUID id, const ADDRINFOEXW* hints,
                               PADDRINFOEXW* result, timeval* timeout, LPOVERLAPPED ov,
                               LPLOOKUPSERVICE_COMPLETION_ROUTINE done, LPHANDLE handle) {
    if (refuse_lookup("GetAddrInfoExW", name, _ReturnAddress())) {
        if (result) *result = nullptr;
        WSASetLastError(WSAHOST_NOT_FOUND);
        return WSAHOST_NOT_FOUND;
    }
    return g_getaddrinfo_ex_w(name, service, ns, id, hints, result, timeout, ov, done, handle);
}

hostent* WSAAPI hk_gethostbyname(const char* name) {
    if (refuse_lookup("gethostbyname", name, _ReturnAddress())) {
        WSASetLastError(WSAHOST_NOT_FOUND);
        return nullptr;
    }
    return g_gethostbyname(name);
}

// ------------------------------------------------------------------ 1b. WinHTTP
// The game's one way to FromSoftware's server is a WebSocket through WinHTTP (0x1E64E50), opened with the automatic proxy:
// behind a proxy the name goes to it and is never looked up here. So WinHttpConnect, which every WinHTTP connection needs
// and which is given the host, is refused for the same names whoever asks, and for the game's own code whatever the host.
// It sends nothing itself: a refusal here is before the first packet.
using WinHttpConnectFn = HINTERNET(WINAPI*)(HINTERNET, LPCWSTR, INTERNET_PORT, DWORD);
WinHttpConnectFn g_http_connect = nullptr;

HINTERNET WINAPI hk_http_connect(HINTERNET session, LPCWSTR server, INTERNET_PORT port, DWORD reserved) {
    char host[256];
    narrow(server, host, sizeof(host));
    const void* ret = _ReturnAddress();
    const char* kind = refused_name(host);
    const bool game = from_game(ret);
    char who[192];
    if (kind || (game && g_socket_guard)) {
        const int n = ++g_http;
        if (n <= 200 || n % 100 == 0) {
            describe_caller(ret, who, sizeof(who));
            startlog::info(PRODUCT_TAG "FromSoftware server cut-off: REFUSED the WinHTTP connection to %s:%u (%s; %s; %d refused "
                           "so far)", host, port, who, kind ? kind : "the game's own code needs no other server", n);
        }
        SetLastError(ERROR_WINHTTP_NAME_NOT_RESOLVED);
        return nullptr;
    }
    describe_caller(ret, who, sizeof(who));
    if (game) {
        ++g_leaks;  // only with the socket guard off
        startlog::error(PRODUCT_TAG "CUT-OFF LEAK: the game's own WinHTTP connection to %s:%u passed (%s; SocketGuard is off)",
                        host, port, who);
    } else if (++g_http_passed <= 100) {
        startlog::info(PRODUCT_TAG "FromSoftware server cut-off: WinHTTP connection passed: %s:%u (%s, not the game's own code)",
                       host, port, who);
    }
    return g_http_connect(session, server, port, reserved);
}

// ------------------------------------------------------------------ 1c. the socket guard
// The game's executable has sockets of its own linked in: libcurl's, FromSoftware's SVFW library's and three more, none of
// them seen in use for play. The co-op's play, as the game's own, goes through Steam's client library, another module. So
// an outgoing connection or datagram from the game's own code is refused, whatever its address; other modules' pass, and
// each new destination is logged (the first 256).
// The address a call names; false for none, a family that is not the internet's, or loopback (which reaches nobody).
bool destination(const sockaddr* to, int len, char* text, size_t size, uint64_t* key) {
    if (!to || len < static_cast<int>(sizeof(sockaddr_in))) return false;
    if (to->sa_family == AF_INET) {
        const auto* a = reinterpret_cast<const sockaddr_in*>(to);
        const auto* b = reinterpret_cast<const uint8_t*>(&a->sin_addr);
        if (b[0] == 127) return false;
        std::snprintf(text, size, "%u.%u.%u.%u:%u", b[0], b[1], b[2], b[3], ntohs(a->sin_port));
        *key = (static_cast<uint64_t>(a->sin_addr.s_addr) << 16) | a->sin_port | (1ull << 62);
        return true;
    }
    if (to->sa_family == AF_INET6 && len >= static_cast<int>(sizeof(sockaddr_in6))) {
        const auto* a = reinterpret_cast<const sockaddr_in6*>(to);
        static const uint8_t kLoop[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
        if (std::memcmp(&a->sin6_addr, kLoop, 16) == 0) return false;
        char ip[64] = "?";
        inet_ntop(AF_INET6, const_cast<in6_addr*>(&a->sin6_addr), ip, sizeof(ip));
        std::snprintf(text, size, "[%s]:%u", ip, ntohs(a->sin6_port));
        uint64_t h = 1469598103934665603ull;
        for (int i = 0; i < 16; ++i) h = (h ^ a->sin6_addr.u.Byte[i]) * 1099511628211ull;
        *key = ((h ^ a->sin6_port) & ~(3ull << 62)) | (2ull << 62);
        return true;
    }
    return false;
}

// The destinations other modules reached, each noted once (no lock: a slot is claimed by compare-exchange).
constexpr int kNoted = 256;
std::atomic<uint64_t> g_noted[kNoted];

bool note_once(uint64_t key) {
    for (int i = 0; i < kNoted; ++i) {
        uint64_t held = g_noted[i].load(std::memory_order_relaxed);
        if (held == key) return false;
        if (held == 0) {
            if (g_noted[i].compare_exchange_strong(held, key)) return true;
            if (held == key) return false;
        }
    }
    return false;  // full: no more lines
}

// True: refuse this connection or datagram.
bool refuse_socket(const char* api, const sockaddr* to, int len, const void* ret) {
    if (!g_armed.load(std::memory_order_relaxed)) return false;
    char where[96];
    uint64_t key = 0;
    if (!from_game(ret)) {
        if (!destination(to, len, where, sizeof(where), &key) || !note_once(key)) return false;
        char who[192];
        describe_caller(ret, who, sizeof(who));
        startlog::info(PRODUCT_TAG "FromSoftware server cut-off: %s to %s passed (by %s, not the game's own code; "
                       "destination %d)", api, where, who, ++g_destinations);
        return false;
    }
    if (!destination(to, len, where, sizeof(where), &key)) return false;
    char who[64];
    describe_caller(ret, who, sizeof(who));
    if (!g_socket_guard) {
        const int n = ++g_leaks;
        if (n <= 200 || n % 1000 == 0) {
            startlog::error(PRODUCT_TAG "CUT-OFF LEAK: the game's own %s to %s passed (%s; SocketGuard is off; %d so far)",
                            api, where, who, n);
        }
        return false;
    }
    const int n = ++g_sockets;
    if (n <= 200 || n % 1000 == 0) {
        startlog::info(PRODUCT_TAG "FromSoftware server cut-off: REFUSED the game's own %s to %s (%s; %d refused so far)",
                       api, where, who, n);
    }
    return true;
}

using ConnectFn = int(WSAAPI*)(SOCKET, const sockaddr*, int);
using WsaConnectFn = int(WSAAPI*)(SOCKET, const sockaddr*, int, LPWSABUF, LPWSABUF, LPQOS, LPQOS);
using SendToFn = int(WSAAPI*)(SOCKET, const char*, int, int, const sockaddr*, int);
using WsaSendToFn = int(WSAAPI*)(SOCKET, LPWSABUF, DWORD, LPDWORD, DWORD, const sockaddr*, int, LPWSAOVERLAPPED,
                                 LPWSAOVERLAPPED_COMPLETION_ROUTINE);
ConnectFn g_connect = nullptr;
WsaConnectFn g_wsa_connect = nullptr;
SendToFn g_sendto = nullptr;
WsaSendToFn g_wsa_sendto = nullptr;

int WSAAPI hk_connect(SOCKET s, const sockaddr* name, int len) {
    if (refuse_socket("connect", name, len, _ReturnAddress())) {
        WSASetLastError(WSAENETUNREACH);
        return SOCKET_ERROR;
    }
    return g_connect(s, name, len);
}

int WSAAPI hk_wsa_connect(SOCKET s, const sockaddr* name, int len, LPWSABUF caller, LPWSABUF callee, LPQOS sqos,
                          LPQOS gqos) {
    if (refuse_socket("WSAConnect", name, len, _ReturnAddress())) {
        WSASetLastError(WSAENETUNREACH);
        return SOCKET_ERROR;
    }
    return g_wsa_connect(s, name, len, caller, callee, sqos, gqos);
}

int WSAAPI hk_sendto(SOCKET s, const char* buf, int len, int flags, const sockaddr* to, int tolen) {
    if (refuse_socket("sendto", to, tolen, _ReturnAddress())) {
        WSASetLastError(WSAENETUNREACH);
        return SOCKET_ERROR;
    }
    return g_sendto(s, buf, len, flags, to, tolen);
}

int WSAAPI hk_wsa_sendto(SOCKET s, LPWSABUF bufs, DWORD count, LPDWORD sent, DWORD flags, const sockaddr* to, int tolen,
                         LPWSAOVERLAPPED ov, LPWSAOVERLAPPED_COMPLETION_ROUTINE done) {
    if (refuse_socket("WSASendTo", to, tolen, _ReturnAddress())) {
        WSASetLastError(WSAENETUNREACH);
        return SOCKET_ERROR;
    }
    return g_wsa_sendto(s, bufs, count, sent, flags, to, tolen, ov, done);
}

// A function ws2_32.dll or winhttp.dll does not export cannot be called by anything in the process (an import of it would have kept
// the game from starting, and GetProcAddress finds nothing), so there is nothing to refuse there: it is noted and
// skipped. Wine/Proton's ws2_32.dll (the Steam Deck) has no GetAddrInfoExA, and this kept Prepare to Co-op off there
// on Remastered. A function that exists and cannot be hooked still keeps Prepare to Co-op off; the others stay in.
char g_absent[160] = {};
int g_hooked = 0;

template <typename Fn>
bool hook_export(HMODULE dll, const char* name, void* hook, Fn* original) {
    const auto at = reinterpret_cast<uintptr_t>(GetProcAddress(dll, name));
    if (!at) {
        if (g_absent[0]) strncat_s(g_absent, ", ", _TRUNCATE);
        strncat_s(g_absent, name, _TRUNCATE);
        return true;
    }
    // System code: its bytes differ between Windows builds, so none are expected; SafetyHook decodes the instructions
    // it moves and refuses what it cannot move.
    void* trampoline = detour_abs(at, nullptr, 0, hook);
    if (!trampoline) {
        static char why[200];
        if (!g_why[0]) {  // the first one is told
            std::snprintf(why, sizeof(why), "Windows' network function %s could not be taken over (%s)", name, last_error());
            g_why = why;
        }
        startlog::error(PRODUCT_TAG "FromSoftware server cut-off: %s could not be hooked (%s)", name, last_error());
        return false;
    }
    *original = reinterpret_cast<Fn>(trampoline);
    ++g_hooked;
    return true;
}

// ------------------------------------------------------------------ 4. the login (layer 2)
// Elden Ring logs in through FNClientServant and SVFW's RPC manager over one WebSocket. Its connect (kWsConnect; DS3's
// place was the login server's Resolve, 0x1B6A1F0) takes the server's address, "wss://gr-prod-steam.fromsoftware-game.net:
// 10901" (the only FromSoftware name in the executable), and gives it to WinHttpCrackUrl before it opens anything. Every
// login and reconnect comes through it. Layer 2 gives it an address whose scheme WinHTTP does not know: the game's own
// function then lets go of what it holds and answers as with an address that is no good, so nothing is left half made.
// (connection**, const char* url, and four more it hands on) -> an error number, 0 for none.
using WsConnectFn = int(__fastcall*)(void*, const char*, void*, void*, void*, void*);
WsConnectFn g_ws_connect = nullptr;
constexpr char kNoServer[] = PRODUCT_REFUSED ":";

int __fastcall hk_ws_connect(void* connection, const char* url, void* a3, void* a4, void* a5, void* a6) {
    const int n = ++g_logins;
    if (n <= 50 || n % 100 == 0) {
        char who[64];
        describe_caller(_ReturnAddress(), who, sizeof(who));
        char name[160] = "";
        __try {
            if (url) strncpy_s(name, url, _TRUNCATE);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            strcpy_s(name, "?");
        }
        startlog::info(PRODUCT_TAG "FromSoftware server cut-off: LOGIN BLOCKED in the game's code (layer 2): no connection to %s "
                       "(%s; %d blocked so far)", name, who, n);
    }
    return g_ws_connect(connection, kNoServer, a3, a4, a5, a6);
}

// ------------------------------------------------------------------ 5. the game's own offline switch
// Elden Ring's is Dark Souls III's, moved to functions of its own:
//   - kIsEnableOnlineMode (DS3 0x814100) answers the property Menu.IsEnableOnlineMode, true as shipped. The title's context
//     (0x82E570) and its menu ask it.
//   - kIsPlayOnline (DS3 0x5A0BB0) = online mode enabled and the player's launch setting is Play Online. The title's step
//     kTitleLaunchStep asks it and goes offline on a no. Both answer false here, so the stored setting is neither read nor
//     changed (DS3 set it: its options' constructor was hooked).
//   - kSetOnline is the one place that writes the online byte, of three managers' objects (DS3: one byte, five places).
//     Its four callers may ask for a 1 (the title's context with the answer above; the map change's flow, by its kind; and
//     0xAF3124, a constant 1): it is only ever run with a 0.
//   - the byte starts at 1 in the constructor of the object it is in (kOnlineByteStart): it starts at 0.
using BoolFn = bool(__fastcall*)();
using PlayOnlineFn = bool(__fastcall*)(void*);
using SetOnlineFn = void(__fastcall*)(bool);
BoolFn g_enable_online = nullptr;
PlayOnlineFn g_play_online = nullptr;
SetOnlineFn g_set_online = nullptr;
std::atomic<bool> g_sessions{false};  // allow_steam_sessions
std::atomic<int> g_asked_online{0};

// The login's own switch: the byte [CSServerInterface]+144h. LoginJob (0xA257E0) asks it before it sends anything: 0 = no
// login. The constructor leaves it at 1 (the property Game.Network.Server.Login), and the map-move flow writes it
// (kLoginSwitchSet), then calls SetOnline. It is held at 0 for good, sessions or not: by the watch from the object's
// creation on, and by hk_set_online, which runs right behind that write on the same thread.
constexpr uintptr_t kLoginSwitch = 0x144;
std::atomic<bool> g_hold_login{false};  // from step 5 on
std::atomic<int> g_login_switch_put_back{0};

// What the switch reads now, after it was put to 0 if it was not: 0. -1: the game has not made the object.
int hold_login_switch(const char* seen_by) {
    uintptr_t server = 0;
    uint8_t is = 0;
    if (!read_ptr(image() + addr::kCSServerInterface, &server) || !server || !read8(server + kLoginSwitch, &is)) return -1;
    if (!is) return 0;
    const uint8_t was = is, off = 0;
    const bool held = write(server + kLoginSwitch, &off, 1) && read8(server + kLoginSwitch, &is) && is == 0;
    const int n = ++g_login_switch_put_back;
    if (n <= 20 || n % 100 == 0) {
        startlog::info(PRODUCT_TAG "FromSoftware server cut-off: the game's login switch ([CSServerInterface]+144) read %d, seen by "
                       "%s%s: %s (%d so far)", was, seen_by, n == 1 ? " (the game makes it with a 1)" : ": somebody has set it",
                       held ? "put to 0" : "IT COULD NOT BE PUT TO 0", n);
    }
    return held ? 0 : was;
}

bool __fastcall hk_enable_online() { return false; }
bool __fastcall hk_play_online(void*) { return false; }
void set_online_first_two();
void __fastcall hk_set_online(bool on) {
    if (g_hold_login.load(std::memory_order_acquire)) hold_login_switch("the game's SetOnline");
    if (on && g_asked_online.fetch_add(1) < 20) {
        char who[64];
        describe_caller(_ReturnAddress(), who, sizeof(who));
        startlog::info(PRODUCT_TAG "FromSoftware server cut-off: the game asked for its online state to be on (%s): it stays off",
                       who);
    }
    if (g_sessions.load(std::memory_order_acquire)) {
        // The game's own function would sign the session library out of Steam too (a map move calls it).
        set_online_first_two();
        return;
    }
    g_set_online(false);
}

// mov byte [rbx+20h],1 -> 0 (the rest of the site as it is)
constexpr uint8_t kOnlineByteStartOffline[] = {0xC6, 0x43, 0x20, 0x00};

// ------------------------------------------------------------------ 6. the watch
constexpr uintptr_t kLoginState = 0x8;  // [CSServerInterface]+8, dword: 1 = logged in (kLoggedIn asks it)
// Each of the three managers holds one sign-in object, each with a session library of its own: at +20h its online byte,
// at +10h its state. A session's connection uses the third alone; "who am I"
// (ownid.cpp) and "is this player blocked" are asked of the other two, during a session as well.
struct OnlineByte {
    const addr::Site* manager;
    uintptr_t object;
    const char* name;
};
const OnlineByte kOnlineBytes[] = {
    {&addr::kCSNetworkUserManager, 0x60, "CSNetworkUserManager"},
    {&addr::kCSBlockPlayerList, 0x18, "CSBlockPlayerList"},
    {&addr::kCSSessionManager, 0x48, "CSSessionManager"},
};
constexpr int kSessionLibrary = 2;
constexpr uintptr_t kSignInByte = 0x20, kSignInState = 0x10;

// The sign-in object number `i`; 0 while its manager is not there.
uintptr_t sign_in_object(int i) {
    uintptr_t manager = 0;
    return read_ptr(image() + *kOnlineBytes[i].manager, &manager) && manager ? manager + kOnlineBytes[i].object : 0;
}

using SetByteFn = void __fastcall(uintptr_t object, uint8_t on);
using SignInFn = void __fastcall(uintptr_t object);

// SetOnline(0) without the third object: what hk_set_online does once the session library may be signed in.
void set_online_first_two() {
    for (int i = 0; i < kSessionLibrary; ++i) {
        if (const uintptr_t object = sign_in_object(i)) at<SetByteFn>(addr::kSignInSetByte)(object, 0);
    }
}

// What the game counts itself as: `logged_in` and the online bytes, each -1 while its object is not there.
struct State {
    int login = -1;
    int online[3] = {-1, -1, -1};
};
State read_state() {
    State s;
    uintptr_t p = 0;
    uint32_t login = 0;
    if (read_ptr(image() + addr::kCSServerInterface, &p) && p && read32(p + kLoginState, &login)) s.login = static_cast<int>(login);
    for (int i = 0; i < 3; ++i) {
        uint8_t b = 0;
        const uintptr_t object = sign_in_object(i);
        if (object && read8(object + kSignInByte, &b)) s.online[i] = b;
    }
    return s;
}

// The box about it comes from another process, the launcher (launcher.cpp, --say), so that this one need not wait for it.
// Started on a thread of its own: were Windows slow with it (a virus scanner), the game ends after a second all the same.
struct Say {
    wchar_t exe[1024];
    wchar_t command[1200];
    volatile LONG started;
};
DWORD WINAPI say_thread(void* p) {
    auto* say = static_cast<Say*>(p);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(say->exe, say->command, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        InterlockedExchange(&say->started, 1);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    return 0;
}
bool say(const wchar_t* word) {
    static Say s;
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&say_thread), &self)) {
        return false;
    }
    const DWORD n = GetModuleFileNameW(self, s.exe, 1024);
    if (!n || n >= 1000) return false;
    // ...\PrepareToCoop\er_prepare_to_coop.dll -> ...\PrepareToCoop-ER.exe
    for (int up = 0; up < 2; ++up) {
        wchar_t* slash = std::wcsrchr(s.exe, L'\\');
        if (!slash) return false;
        *slash = 0;
    }
    wcscat_s(s.exe, L"\\" PRODUCT_EXE_W);
    _snwprintf_s(s.command, _TRUNCATE, L"\"%ls\" --say %ls", s.exe, word);
    const HANDLE t = CreateThread(nullptr, 0, say_thread, &s, 0, nullptr);
    if (!t) return false;
    WaitForSingleObject(t, 1000);
    CloseHandle(t);
    return s.started != 0;
}

// The game is closed by our own code, at once: it counts itself as online although every step to offline play is in, or a
// patch of layer 2 is gone and could not be put back. `word`: what the launcher says afterwards (refusal.h, said_text).
[[noreturn]] void close_game(const char* why, const wchar_t* word = L"went-online") {
    startlog::error(PRODUCT_TAG "CUT-OFF ALARM: %s. " PRODUCT_NAME " closes the game now; layer 1 kept FromSoftware's servers "
                    "away meanwhile (see the REFUSED lines)", why);
    report();
    const bool said = say(word);
    startlog::info(PRODUCT_TAG "CUT-OFF ALARM: the game ends here; its message box %s", said ? "is the launcher's (--say)"
                   : "could not be shown: " PRODUCT_EXE " did not start");
    TerminateProcess(GetCurrentProcess(), 0x0FF11E);
    for (;;) Sleep(1000);
}

// The title's step whose decision is forced above: its first run is told in the log, with what the game made of it.
using TitleStepFn = void(__fastcall*)(void*);
TitleStepFn g_title_step = nullptr;
std::atomic<int> g_title_steps{0};
void __fastcall hk_title_step(void* closure) {
    g_title_step(closure);
    if (g_title_steps.fetch_add(1) == 0) {
        const State s = read_state();
        startlog::info(PRODUCT_TAG "FromSoftware server cut-off: the title decided for offline: login state %d, online bytes %d "
                       "%d %d", s.login, s.online[0], s.online[1], s.online[2]);
    }
}

// Layer 2's own bytes, every three seconds, on the watch's thread (bytekeep.h).
void keep_bytes() {
    static ULONGLONG next = 0;
    const ULONGLONG now = GetTickCount64();
    if (now < next) return;
    next = now + 3000;
    if (const char* gone = bytekeep::check()) {
        char why[200];
        std::snprintf(why, sizeof(why), "layer 2's change to the game's code (%s) is gone and could not be put back", gone);
        close_game(why, L"patch-gone");
    }
}

// TestPutBack (diagnostics builds): once the game's CSSessionManager is there, the game's own bytes are written over one
// of layer 2's patches, as Arxan would: the one in the online byte's constructor, which has done its work by then. The
// next check has to put it back.
bool g_test_put_back = false;
void test_put_back(const State& s) {
    if (!g_test_put_back || s.online[2] < 0) return;
    g_test_put_back = false;
    const bool ok = patch(addr::kOnlineByteStart, nullptr, addr::kOnlineByteStart.code, sizeof(kOnlineByteStartOffline));
    startlog::info(PRODUCT_TAG "FromSoftware server cut-off: TestPutBack: the game's own bytes %s at 0x%llX; the watch has to "
                   "put layer 2's back within 3 s", ok ? "are" : "COULD NOT BE WRITTEN",
                   static_cast<unsigned long long>(addr::kOnlineByteStart.rva));
}

// TestLoginAttempt (diagnostics builds): the watch only reports, and the game is never closed by it.
bool g_watch_reports_only = false;

DWORD WINAPI watch_thread(void*) {
    State last;
    for (;;) {
        Sleep(4);
        const State s = read_state();
        if (g_hold_login.load(std::memory_order_acquire)) hold_login_switch("the watch");
        if (FPSU_DIAGNOSTICS) test_put_back(s);
        keep_bytes();
        if (std::memcmp(&s, &last, sizeof(s)) != 0) {
            startlog::info(PRODUCT_TAG "FromSoftware server cut-off: watch: login state %d, online bytes %d %d %d (-1: the game "
                           "has not made the object)", s.login, s.online[0], s.online[1], s.online[2]);
            last = s;
        }
        if (g_watch_reports_only) continue;
        char why[200];
        if (s.login == 1) {
            std::snprintf(why, sizeof(why), "the game counts itself as logged in to FromSoftware's server "
                          "([CSServerInterface]+8 is 1); %d login(s) were blocked in the game's code so far", g_logins.load());
            close_game(why);
        }
        for (int i = 0; i < 3; ++i) {
            if (s.online[i] <= 0) continue;
            // The session library's own byte may be 1 once the co-op was allowed its Steam sessions; the other two never.
            if (i == kSessionLibrary && s.online[i] == 1 && g_sessions.load(std::memory_order_acquire)) continue;
            std::snprintf(why, sizeof(why), "%s's online byte reads %d; %d login(s) were blocked in the game's code so far",
                          kOnlineBytes[i].name, s.online[i], g_logins.load());
            close_game(why);
        }
    }
}

const char* keep_why(const char* what) {
    static char why[200];
    std::snprintf(why, sizeof(why), "%s (%s)", what, last_error());
    return why;
}

// One detour of layer 2, kept by the watch from then on.
template <typename Fn>
bool hook_game(const addr::Site& site, void* hook, Fn* original, const char* what) {
    *original = reinterpret_cast<Fn>(addr::detour(site, hook));
    if (!*original) {
        g_why = keep_why(what);
        return false;
    }
    if (!bytekeep::keep(site, site.size, site.name)) {
        g_why = "the watch on the cut-off's own patches could not be started";
        return false;
    }
    return true;
}

// The Steam app. The launcher puts SteamAppId in the environment. Without it the game asks Steam to start it again
// (SteamAPI_RestartAppIfNecessary(1245620) at 0xE8DDA0), which starts the installed game under Easy Anti-Cheat instead of
// this one. So the id is set when it is missing or is not the one wanted (another app's, left there by a launcher).
bool set_steam_app(uint32_t app_id) {
    wchar_t id[16];
    _snwprintf_s(id, _TRUNCATE, L"%u", app_id ? app_id : 1245620u);
    wchar_t given[32] = L"";
    if (GetEnvironmentVariableW(L"SteamAppId", given, 32) >= 32) wcscpy_s(given, L"(too long)");
    if (std::wcscmp(given, id) == 0) {
        startlog::info(PRODUCT_TAG "FromSoftware server cut-off: Steam app left as it is (SteamAppId in the environment: %ls)",
                       given);
        return true;
    }
    if (!SetEnvironmentVariableW(L"SteamAppId", id) || !SetEnvironmentVariableW(L"SteamGameId", id)) return false;
    startlog::info(PRODUCT_TAG "FromSoftware server cut-off: Steam app %ls set (SteamAppId and SteamGameId; it was %ls)", id,
                   given[0] ? given : L"not set");
    return true;
}

}  // namespace

// ws2_32.dll and winhttp.dll are among the game's own imports, so the loader has them in before any DllMain runs. This
// runs on the loader lock (attach, from DllMain), where LoadLibrary must not be called.
bool install_network(bool socket_guard) {
    g_why = "";
    g_socket_guard = socket_guard;
    module_range(GetModuleHandleW(nullptr), &g_exe_lo, &g_exe_hi);
    const HMODULE ws2 = GetModuleHandleW(L"ws2_32.dll");
    const HMODULE http = GetModuleHandleW(L"winhttp.dll");
    if (!ws2 || !http || !module_range(ws2, &g_ws2_lo, &g_ws2_hi)) {
        g_why = "Windows' network libraries (ws2_32.dll and winhttp.dll) are not both loaded, although the game needs them";
        return false;
    }
    // Refusing starts with the first hook that goes in.
    g_armed = true;
    // a. The names. Each function is tried although one before it failed: those that are in refuse.
    bool names = hook_export(ws2, "getaddrinfo", reinterpret_cast<void*>(&hk_getaddrinfo), &g_getaddrinfo);
    names &= hook_export(ws2, "GetAddrInfoW", reinterpret_cast<void*>(&hk_getaddrinfo_w), &g_getaddrinfo_w);
    names &= hook_export(ws2, "GetAddrInfoExA", reinterpret_cast<void*>(&hk_getaddrinfo_ex_a), &g_getaddrinfo_ex_a);
    names &= hook_export(ws2, "GetAddrInfoExW", reinterpret_cast<void*>(&hk_getaddrinfo_ex_w), &g_getaddrinfo_ex_w);
    names &= hook_export(ws2, "gethostbyname", reinterpret_cast<void*>(&hk_gethostbyname), &g_gethostbyname);
    const int lookups = g_hooked;
    if (names && !g_getaddrinfo) {
        g_why = "Windows' network library has no getaddrinfo";
        names = false;
    }
    // b. WinHTTP.
    bool web = hook_export(http, "WinHttpConnect", reinterpret_cast<void*>(&hk_http_connect), &g_http_connect);
    if (web && !g_http_connect) {
        g_why = "Windows' WinHTTP has no WinHttpConnect";
        web = false;
    }
    g_names_in = names && web;
    // c. The sockets.
    const int before = g_hooked;
    bool sockets = hook_export(ws2, "connect", reinterpret_cast<void*>(&hk_connect), &g_connect);
    sockets &= hook_export(ws2, "WSAConnect", reinterpret_cast<void*>(&hk_wsa_connect), &g_wsa_connect);
    sockets &= hook_export(ws2, "sendto", reinterpret_cast<void*>(&hk_sendto), &g_sendto);
    sockets &= hook_export(ws2, "WSASendTo", reinterpret_cast<void*>(&hk_wsa_sendto), &g_wsa_sendto);
    if (sockets && (!g_connect || !g_sendto)) {
        if (!g_why[0]) g_why = "Windows' network library has no connect or sendto";
        sockets = false;
    }
    startlog::info(PRODUCT_TAG "FromSoftware server cut-off: %d name lookup functions and %d socket functions of ws2_32.dll and "
                   "WinHTTP's connect are watched", lookups, g_hooked - before);
    if (g_absent[0]) {
        startlog::info(PRODUCT_TAG "FromSoftware server cut-off: this Windows has no %s (as under Wine/Proton): nothing can call "
                       "it, so there is nothing to refuse there", g_absent);
    }
    if (names && web && sockets) {
        g_layer1.store(g_socket_guard);
        startlog::info(PRODUCT_TAG "FromSoftware server cut-off: LAYER 1 ARMED in DllMain, before any game code: lookups of and "
                       "WinHTTP connections to FromSoftware's and Epic's names are refused%s", g_socket_guard
                           ? ", and so is every lookup, connection and datagram of the game's own code (SocketGuard)"
                           : "; SocketGuard is OFF: the game's own sockets are only watched (a CUT-OFF LEAK line for each)");
        return true;
    }
    startlog::error(PRODUCT_TAG "FromSoftware server cut-off: LAYER 1 IS NOT COMPLETE: the name lookups are %s, WinHTTP is %s, the "
                    "game's own sockets are %s", names ? "refused" : "NOT all refused", web ? "refused" : "NOT refused",
                    sockets ? "refused" : "NOT all refused");
    return false;
}

bool check_game(uint32_t app_id, bool test_other_exe) {
    g_why = "";
    if (!set_steam_app(app_id)) {
        g_why = "the Steam app id could not be set";
        return false;
    }
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const uint32_t stamp = nt->FileHeader.TimeDateStamp, size = nt->OptionalHeader.SizeOfImage;
    static char why[320];
    if (test_other_exe || !addr::select(stamp, size)) {
        g_other_exe = true;
        startlog::error(PRODUCT_TAG "FromSoftware server cut-off: this eldenring.exe is no version " PRODUCT_NAME " knows (time "
                        "stamp %08X, image size %X; known: %s)%s", stamp, size, addr::supported_versions(),
                        test_other_exe ? " (TestRefusal = version)" : "");
        std::snprintf(why, sizeof(why), "this version of Elden Ring is not one " PRODUCT_NAME " knows (it knows %s). After an "
                      "update of the game, " PRODUCT_NAME " needs one too", addr::supported_versions());
        g_why = why;
        return false;
    }
    if (const addr::Site* s = addr::first_changed(false)) {
        g_other_exe = true;
        std::snprintf(why, sizeof(why), "the game's code is not that of version %s where " PRODUCT_NAME " uses it (%s): the "
                      "file is damaged, or another mod changed it", addr::version(), s->name);
        g_why = why;
        return false;
    }
    startlog::info(PRODUCT_TAG "FromSoftware server cut-off: eldenring.exe %s, and its code is the expected one", addr::version());
    return true;
}

bool names_refused() { return g_names_in; }
bool other_exe() { return g_other_exe; }

bool install_after_neuter(bool test_login_attempt, bool test_put_back_once) {
    g_why = "";
    static char changed[200];
    // The bytes are checked again: Arxan is neutered now, and what is patched is what was read in DllMain; the places it
    // keeps encrypted are readable only now.
    if (const addr::Site* s = addr::first_changed(true)) {
        std::snprintf(changed, sizeof(changed), "the game's code is not the expected one any more (%s)", s->name);
        g_why = changed;
        return false;
    }
    // 4. The login.
    if (!hook_game(addr::kWsConnect, reinterpret_cast<void*>(&hk_ws_connect), &g_ws_connect,
                   "the game's login could not be blocked in its code")) {
        return false;
    }
    startlog::info(PRODUCT_TAG "FromSoftware server cut-off: LAYER 2 in: the game's connection to its server is refused in its code");
    if (test_login_attempt) {
        // Diagnostics (TestLoginAttempt): step 5 is left out so that the game really tries to log in, and the refusals
        // under it are exercised: the connection's above and layer 1. The watch reports instead of closing the game.
        g_watch_reports_only = true;
        startlog::info(PRODUCT_TAG "FromSoftware server cut-off: TestLoginAttempt = true: the game's own offline switch is NOT set "
                       "in this run and the watch only reports. The game may try to log in; the attempt is refused where it "
                       "connects, and layer 1 refuses its names, WinHTTP and sockets");
    } else {
        // 5. The offline switch.
        if (!hook_game(addr::kIsEnableOnlineMode, reinterpret_cast<void*>(&hk_enable_online), &g_enable_online,
                       "the game's online mode could not be switched off") ||
            !hook_game(addr::kIsPlayOnline, reinterpret_cast<void*>(&hk_play_online), &g_play_online,
                       "the title's online decision could not be set to offline") ||
            !hook_game(addr::kSetOnline, reinterpret_cast<void*>(&hk_set_online), &g_set_online,
                       "the game's online state could not be held off") ||
            !hook_game(addr::kTitleLaunchStep, reinterpret_cast<void*>(&hk_title_step), &g_title_step,
                       "the title's decision could not be followed")) {
            return false;
        }
        if (!addr::patch(addr::kOnlineByteStart, kOnlineByteStartOffline, sizeof(kOnlineByteStartOffline))) {
            g_why = keep_why("the game's online state could not be started off");
            return false;
        }
        if (!bytekeep::keep(addr::kOnlineByteStart, addr::kOnlineByteStart.size, addr::kOnlineByteStart.name)) {
            g_why = "the watch on the cut-off's own patches could not be started";
            return false;
        }
        startlog::info(PRODUCT_TAG "FromSoftware server cut-off: the game's own offline switch is set: its online mode is off, its "
                       "title decides for offline whatever the stored setting says, and its online state starts and stays 0");
        g_hold_login.store(true, std::memory_order_release);  // the login's switch: held by the watch, which starts now
    }
    // 6. The watch.
    g_test_put_back = FPSU_DIAGNOSTICS && test_put_back_once && !test_login_attempt;
    const HANDLE thread = CreateThread(nullptr, 0, watch_thread, nullptr, 0, nullptr);
    if (!thread) {
        g_why = "the watch on the game's online state could not be started";
        return false;
    }
    CloseHandle(thread);
    startlog::info(PRODUCT_TAG "FromSoftware server cut-off: the game's login and online state are watched from their creation on "
                   "(%s), and layer 2's %d places in the game's code are compared every 3 s",
                   g_watch_reports_only ? "reported only" : "the game is closed if one ever is on", bytekeep::kept());
    g_layer2.store(!g_watch_reports_only);
    return true;
}

// ------------------------------------------------------------------ the co-op's Steam sessions
bool allow_steam_sessions() {
    if (g_sessions.load(std::memory_order_acquire)) return true;
    const bool one = g_layer1.load(), two = g_layer2.load();
    // Nothing of the game is touched unless layer 2 is in: its addresses are known to be right only then.
    const bool held = two && hold_login_switch("the release of the Steam sessions") == 0;
    const int login = two ? read_state().login : -1;
    const bool out = login >= 0 && login != 1;
    static std::atomic<int> told{-1};  // the session code may ask again and again: each new answer is logged once
    const int answer = (one ? 1 : 0) | (two ? 2 : 0) | (held ? 4 : 0) | (out ? 8 : 0);
    if (told.exchange(answer) != answer) {
        const auto line = [](const char* what, bool yes) {
            startlog::info(PRODUCT_TAG "FromSoftware server cut-off: Steam sessions: %s: %s", what, yes ? "yes" : "NO");
        };
        line("layer 1 is in, SocketGuard with it, and stays", one);
        line("layer 2 is in", two);
        line("the login's switch was written 0 and reads 0", held);
        char state[80];
        std::snprintf(state, sizeof(state), "the game is not logged in (login state %d)", login);
        line(state, out);
        startlog::info(PRODUCT_TAG "FromSoftware server cut-off: Steam sessions %s", answer == 15
                           ? "allowed: the session library alone may sign in to Steam; the login to FromSoftware's server and "
                             "the two other online bytes stay at 0 and watched"
                           : "NOT allowed");
    }
    if (answer != 15) return false;
    g_sessions.store(true, std::memory_order_release);
    return true;
}

namespace {
std::atomic<DWORD> g_tick_thread{0};  // the game's main thread, from sign_in_tick
// The main thread's:
bool g_sign_in_wanted = false;
ULONGLONG g_sign_in_since = 0;  // the last try, or the last change of the state
constexpr ULONGLONG kSignInAgainMs = 30000;
}  // namespace

int sign_in_state() {
    const uintptr_t object = g_layer2.load() ? sign_in_object(kSessionLibrary) : 0;
    uint32_t state = 0;
    return object && read32(object + kSignInState, &state) ? static_cast<int>(state) : -1;
}

const char* sign_in_text(int state) {
    switch (state) {
        case -1: return "the game has not made its session manager";
        case 0: return "not started, or stopped by the game";
        case 1: return "signing in";
        case 2: return "signed in";
        case 3: return "failed at once";
        case 9: return "started while its byte was 0";
        default: return "failed";
    }
}

bool steam_sign_in() {
    const char* no = nullptr;
    const uintptr_t object = g_layer2.load() ? sign_in_object(kSessionLibrary) : 0;
    if (!g_sessions.load(std::memory_order_acquire)) no = "the Steam sessions are not allowed";
    else if (GetCurrentThreadId() != g_tick_thread.load()) no = "not on the game's main thread";
    else if (!object) no = "the game has not made its session manager";
    if (no) {
        startlog::error(PRODUCT_TAG "Steam sign-in of the session library: refused: %s", no);
        return false;
    }
    const int before = sign_in_state();
    at<SetByteFn>(addr::kSignInSetByte)(object, 1);
    if (before != 1 && before != 2) at<SignInFn>(addr::kSignInStart)(object);
    const int now = sign_in_state();
    g_sign_in_wanted = true;
    g_sign_in_since = GetTickCount64();
    startlog::info(PRODUCT_TAG "Steam sign-in of the session library: %s; state %d (%s), was %d (%s)",
                   before == 1 || before == 2 ? "already on its way" : "started", now, sign_in_text(now), before,
                   sign_in_text(before));
    return now == 1 || now == 2;
}

void sign_in_tick() {
    g_tick_thread.store(GetCurrentThreadId());
    if (!g_sign_in_wanted) return;
    static int last = 0;
    const int state = sign_in_state();
    const ULONGLONG now = GetTickCount64();
    if (state != last) {
        startlog::info(PRODUCT_TAG "Steam sign-in of the session library: state %d (%s), was %d (%s)", state, sign_in_text(state),
                       last, sign_in_text(last));
        last = state;
        g_sign_in_since = now;
    }
    if (state == 0) {
        // The game's "stop all three" (0xCAE0B0): at the title and on its way out. Nobody needs the sign-in there; whoever
        // wants a session asks for it again.
        g_sign_in_wanted = false;
        startlog::info(PRODUCT_TAG "Steam sign-in of the session library: the game stopped it; it starts again when a session is "
                       "wanted");
        return;
    }
    if (state >= 3 && now - g_sign_in_since >= kSignInAgainMs) steam_sign_in();
}

void test_close(const char* word) {
    const bool patch = std::strcmp(word, "patch-gone") == 0;
    if (!patch && std::strcmp(word, "went-online") != 0) return;
    startlog::info(PRODUCT_TAG "TestCloseGame = %s: the alarm is staged in two seconds; nothing went online", word);
    Sleep(2000);
    close_game("TestCloseGame (a diagnostics build's test of the alarm)", patch ? L"patch-gone" : L"went-online");
}

void self_test() {
    if (!FPSU_DIAGNOSTICS) return;
    if (!g_names_in) {
        startlog::error(PRODUCT_TAG "SELF-TEST of layer 1: not run: the names are not all refused in this run");
        return;
    }
    // The name the game logs in to. Each way has to answer "no such host" and to count as one more refusal of ours:
    // without a network Windows would answer the same.
    static const char kLogin[] = "gr-prod-steam.fromsoftware-game.net";
    static const wchar_t kLoginW[] = L"gr-prod-steam.fromsoftware-game.net";
    int good = 0, tried = 0;
    const auto told = [&](const char* way, bool refused, bool ours) {
        ++tried;
        if (refused && ours) {
            ++good;
            startlog::info(PRODUCT_TAG "SELF-TEST of layer 1: %s: refused", way);
        } else {
            startlog::error(PRODUCT_TAG "SELF-TEST of layer 1: %s: NOT REFUSED BY THE CUT-OFF (%s, %s)", way,
                            refused ? "no such host" : "an answer", ours ? "counted" : "not counted");
        }
    };
    const auto lookup = [&](const char* way, GetAddrInfoAFn fn, const char* name) {
        if (!fn) return;
        const int before = g_lookups.load();
        PADDRINFOA result = nullptr;
        const INT error = fn(name, "10901", nullptr, &result);
        told(way, error == WSAHOST_NOT_FOUND && !result, g_lookups.load() == before + 1);
        if (!error && result) freeaddrinfo(result);
    };
    uintptr_t slot = 0;
    const uintptr_t import = import_slot("WS2_32.dll", "getaddrinfo");
    if (!import || !read_ptr(import, &slot) || !slot) {
        startlog::error(PRODUCT_TAG "SELF-TEST of layer 1: the game's import slot of getaddrinfo was not found");
        ++tried;
    } else {
        lookup("getaddrinfo through the game's own import slot", reinterpret_cast<GetAddrInfoAFn>(slot), kLogin);
    }
    const HMODULE ws2 = GetModuleHandleW(L"ws2_32.dll");
    const auto by_name = reinterpret_cast<GetAddrInfoAFn>(GetProcAddress(ws2, "getaddrinfo"));
    lookup("getaddrinfo through GetProcAddress", by_name, kLogin);
    lookup("getaddrinfo of Epic's api.epicgames.dev", by_name, "api.epicgames.dev");
    if (const auto fn = reinterpret_cast<GetAddrInfoWFn>(GetProcAddress(ws2, "GetAddrInfoW"))) {
        const int before = g_lookups.load();
        PADDRINFOW result = nullptr;
        const INT error = fn(kLoginW, L"10901", nullptr, &result);
        told("GetAddrInfoW through GetProcAddress", error == WSAHOST_NOT_FOUND && !result, g_lookups.load() == before + 1);
        if (!error && result) FreeAddrInfoW(result);
    }
    if (const auto fn = reinterpret_cast<GetHostByNameFn>(GetProcAddress(ws2, "gethostbyname"))) {
        const int before = g_lookups.load();
        const bool none = fn(kLogin) == nullptr;  // (first: the order of a call's arguments is the compiler's)
        told("gethostbyname through GetProcAddress", none, g_lookups.load() == before + 1);
    }
    // WinHTTP, through the game's own import slot: a session is a local object, and the refused call sends nothing.
    const HMODULE http = GetModuleHandleW(L"winhttp.dll");
    using OpenFn = HINTERNET(WINAPI*)(LPCWSTR, DWORD, LPCWSTR, LPCWSTR, DWORD);
    using CloseFn = BOOL(WINAPI*)(HINTERNET);
    const auto open = reinterpret_cast<OpenFn>(GetProcAddress(http, "WinHttpOpen"));
    const auto close = reinterpret_cast<CloseFn>(GetProcAddress(http, "WinHttpCloseHandle"));
    const uintptr_t http_import = import_slot("WINHTTP.dll", "WinHttpConnect");
    if (open && close && http_import && read_ptr(http_import, &slot) && slot) {
        const HINTERNET session = open(L"SelfTest", WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0);
        const int before = g_http.load();
        const HINTERNET c = reinterpret_cast<WinHttpConnectFn>(slot)(session, kLoginW, 10901, 0);
        told("WinHttpConnect through the game's own import slot", !c, g_http.load() == before + 1);
        if (c) close(c);
        if (session) close(session);
    } else {
        startlog::error(PRODUCT_TAG "SELF-TEST of layer 1: the game's import slot of WinHttpConnect was not found");
        ++tried;
    }
    if (good == tried) {
        startlog::info(PRODUCT_TAG "SELF-TEST of layer 1 PASSED: %d of %d ways to FromSoftware's and Epic's servers were refused",
                       good, tried);
    } else {
        startlog::error(PRODUCT_TAG "SELF-TEST of layer 1 FAILED: %d of %d ways to FromSoftware's and Epic's servers were refused",
                        good, tried);
    }
}

const char* why() { return g_why; }
bool armed() { return g_armed.load(); }
int lookups_blocked() { return g_lookups.load(); }
int http_blocked() { return g_http.load(); }
int sockets_blocked() { return g_sockets.load(); }
int logins_blocked() { return g_logins.load(); }
int leaks() { return g_leaks.load(); }

void report() {
    const int leaked = g_leaks.load();
    startlog::info(PRODUCT_TAG "FromSoftware server cut-off: %s; so far %d name lookup(s), %d WinHTTP connection(s) and %d of the "
                   "game's own connection(s)/datagram(s) refused, %d login(s) blocked in the game's code; %d lookup(s), %d "
                   "WinHTTP connection(s) and %d destination(s) of other modules passed; %d change(s) of layer 2's code put "
                   "back; %d CUT-OFF LEAK(s)%s",
                   g_names_in ? "layer 1 armed" : "LAYER 1 NOT WHOLE", g_lookups.load(), g_http.load(), g_sockets.load(),
                   g_logins.load(), g_lookups_passed.load(), g_http_passed.load(), g_destinations.load(), bytekeep::put_back(),
                   leaked, leaked ? " (see the lines above: STOP)" : "");
}

}  // namespace core::cutoff
