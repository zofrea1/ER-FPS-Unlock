// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the FromSoftware server cut-off (the twin of src/ds3/core/cutoff.h). A game whose code is changed, and that
// runs without Easy Anti-Cheat, must never reach FromSoftware's servers. So in every process the launcher makes, before
// dearxan runs and before any of the game's code runs (DllMain), in this order:
//   1. The network, independent of any game address (layer 1), so it goes in with every version of the game. What is in
//      stays in for the run, whatever fails after it. When any part of it does not go in, the launcher ends the process
//      before the game's first instruction (launch.h): there is no run without it. (DS3's DLL is loaded by the game
//      itself, which then ran with what was in.)
//      a. the process's name lookups (ws2_32: getaddrinfo, GetAddrInfoW, GetAddrInfoExA/W, gethostbyname) refuse every
//         FromSoftware host name, Epic's (EOS and Easy Anti-Cheat: Elden Ring's product there is FromSoftware's, and
//         nothing of the co-op needs it) and the .invalid names, whoever asks, each refusal logged; every other lookup
//         is logged as passed;
//      b. WinHTTP (winhttp.dll: WinHttpConnect): the same names refused, whoever asks, and every connection the game's
//         own code makes, whatever the host. Elden Ring reaches its server through WinHTTP, which may leave the name to
//         a proxy, so a. alone would not be enough. New here: Dark Souls III has no WinHTTP;
//      c. the socket guard: every name lookup, connection and datagram that the game's own code makes (connect,
//         WSAConnect, sendto, WSASendTo called from eldenring.exe itself) is refused, whatever the address: its own
//         sockets are libcurl's and FromSoftware's libraries', none of them Steam's. Other modules' (Steam's client
//         library, Windows) pass and their destinations are logged once each. Loopback passes.
//         Who calls is told by the return address. So a DLL that hooks one of these functions after us (an overlay, a
//         network tool) becomes the caller, and the game's call through it counts as that DLL's and passes: c is a
//         second line, not a wall. a and b's names do not ask who calls.
//      Anything of the game's own seen to get through is logged loudly ("CUT-OFF LEAK").
//   2. Steam: the app the game runs as (SteamAppId; the game's own, 1245620): the id is put in the environment when it is
//      missing or another, or the game would ask Steam to start it anew, which starts it under Easy Anti-Cheat.
//   3. The executable is a version the co-op knows (addr.h), and every place in its code that the co-op uses holds the
//      bytes expected (read only: Arxan is still on; the few it keeps encrypted are checked in 4).
// After dearxan's callback, first of all (layer 2, the game's own code; all of it or the co-op stays off):
//   4. The connection refused where every login makes it (SVFW's WebSocket connect: it is given an address that is none,
//      and the game takes its own failed-connection path).
//   5. The game's own offline switch: its online mode is off (IsEnableOnlineMode and IsPlayOnline answer false: what
//      its property Menu.IsEnableOnlineMode = false does), and the online bytes of its three network managers start at 0
//      and are only ever written 0. The login's own switch ([CSServerInterface]+144h, which the login asks before it sends
//      anything) is held at 0: put back whenever the game writes it.
//   6. The watch: a thread of the cut-off's reads, every 4 ms, whether the game counts itself as logged in to
//      FromSoftware's server (CSServerInterface) and the three online bytes. If one ever is set, a "CUT-OFF ALARM" line
//      is logged and the game is closed by this DLL. Every three seconds it also compares the bytes of 4 and 5 in the
//      game's code and puts back what changed (bytekeep.h: Arxan repairs code); when that fails, the alarm.
//      The third online byte is not FromSoftware's: it lets the game's session library sign in to Steam, which every
//      session needs (er-port/session-design.md 2). allow_steam_sessions() releases that byte alone; the login, its
//      switch and the two other bytes stay at 0 and watched, sessions or not.

#include <cstdint>

namespace core::cutoff {

// DllMain, first of all: layer 1. False when a part could not go in (why()): the launcher then ends the process.
bool install_network(bool socket_guard);
// DllMain, next: 2 and 3. False: the co-op stays off (why()), layer 1 stays. `test_other_exe` (diagnostics builds,
// TestRefusal = version): the executable counts as another version.
bool check_game(uint32_t app_id, bool test_other_exe = false);
// Every name lookup function of the process and WinHTTP refuse FromSoftware's names: the game is cut off.
bool names_refused();
// The last failure was the executable: another version of the game, or a changed file.
bool other_exe();
// dearxan's callback, before any other hook. False when it could not go in (why()).
// `test_login_attempt` (diagnostics builds, the hidden key TestLoginAttempt): step 5 is left out and the watch only
// reports, so that a test can make the game try to log in against step 4 and layer 1. `test_put_back` (TestPutBack): the
// game's own bytes are written over one of the patches once, for the watch to put back.
bool install_after_neuter(bool test_login_attempt = false, bool test_put_back = false);
// The co-op is about to use the game's own Steam sessions: from a yes on, the session library's online byte may be 1, and
// the game's SetOnline leaves that library alone. Nothing else opens. No unless layer 1 (with SocketGuard) and layer 2
// are in, the login's switch was written 0 and reads 0, and the login state is known and not 1; the log says each. A no
// may become a yes later: ask again. Not taken back in the run.
bool allow_steam_sessions();
// The session library's sign-in to Steam, after allow_steam_sessions(), on the game's main thread: its byte becomes 1 and
// the game's own start runs once (not when it is signing in or signed in already). The game's own tick carries it on.
// True: signing in or signed in. When it fails, sign_in_tick() says which state and starts it again after 30 s. When the
// game stops it (state 0: at every return to the title), it stays stopped until this is called again.
bool steam_sign_in();
// 0 not started or stopped by the game, 1 signing in, 2 signed in, 3..10 failed; -1: the game has not made its session manager.
int sign_in_state();
const char* sign_in_text(int state);
// The co-op's tick, every frame.
void sign_in_tick();
// Diagnostics builds, the hidden key TestLayer1: asks for the name of FromSoftware's server through the game's own import
// slot and through GetProcAddress, and for a connection through WinHTTP, and logs whether layer 1 refused each. Nothing is
// switched off for it, and nothing leaves the PC. Once the log is open.
void self_test();
// Diagnostics builds, the hidden key TestCloseGame: the watch's alarm as it would come ("went-online" or "patch-gone"), two
// seconds from now, on the caller's thread. It ends the process. Any other word: nothing.
void test_close(const char* word);
// Why the last install failed.
const char* why();
// True once layer 1 refuses (whatever of it could go in: names_refused() says whether the names are all in).
bool armed();
// The attempts blocked so far: name lookups, WinHTTP connections, the game's own sockets, the game's logins; and what got
// through of the game's own (0 unless something is wrong).
int lookups_blocked();
int http_blocked();
int sockets_blocked();
int logins_blocked();
int leaks();
// A line for the log with the counts above and the lookups and destinations that passed (the start-up thread, and the
// remote control's `cutoff`).
void report();

}  // namespace core::cutoff
