// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// The names the shared files of src/er say in the log, in message boxes and for files. This is the FPS Unlock's own set, for
// the build that runs by itself. A mod that bundles the FPS Unlock (Prepare to Co-op) puts a product.h, a refusal.h and an
// addresses.inc of its own on the include path in the place of standalone/.
#define PRODUCT_NAME "Elden Ring FPS Unlock"
#define PRODUCT_NAME_W L"Elden Ring FPS Unlock"
#define PRODUCT_THE "the FPS Unlock"
#define PRODUCT_THE_W L"the FPS Unlock"
#define PRODUCT_TO_PLAY "play with the FPS Unlock"
#define PRODUCT_DOES_NOT_START "The FPS Unlock does not start"
#define PRODUCT_TAG ""  // before the log's lines of the start-up

#ifdef LAUNCHER_SEAMLESS  // the second launcher: with Seamless Co-op (launcher.cpp, build.bat)
#define PRODUCT_EXE "ER-FPS-Unlock-Seamless.exe"
#else
#define PRODUCT_EXE "ER-FPS-Unlock.exe"  // the launcher, beside eldenring.exe
#define PRODUCT_EXE_W L"ER-FPS-Unlock.exe"
#endif
#define PRODUCT_FOLDER "FPSUnlock"  // its folder, with the DLL, the INI and the log
#define PRODUCT_FOLDER_W L"FPSUnlock"
#define PRODUCT_DLL "er_fps_unlock.dll"
#define PRODUCT_DLL_W L"er_fps_unlock.dll"
#define PRODUCT_DLL_PATH "FPSUnlock\\er_fps_unlock.dll"
#define PRODUCT_DLL_PATH_W L"FPSUnlock\\er_fps_unlock.dll"
#define PRODUCT_INI_W L"ER-FPS-Unlock.ini"
#define PRODUCT_LOG "ER-FPS-Unlock.log"
#define PRODUCT_LOG_W L"ER-FPS-Unlock.log"
#define PRODUCT_SECOND_LOG "ER-FPS-Unlock-second.log"
#define PRODUCT_SECOND_LOG_W L"ER-FPS-Unlock-second.log"
#define PRODUCT_DUMP_W L"ER-FPS-Unlock-crash.dmp"

#define PRODUCT_TAKES_MODS 0  // the launcher starts other mods together with it (modstart.h)
#define PRODUCT_START_MUTEX_W L"Global\\ERFPSUnlockStart"
#define PRODUCT_LAUNCH_BLOCK_W L"Local\\ERFPSUnlock-%lu"
#define PRODUCT_REFUSED "refused-by-er-fps-unlock"  // the server name the game's login gets (core/cutoff.cpp)

#define PRODUCT_SPEED_HINT_W TR(L"How fast the game runs, in percent. Beside Seamless Co-op it is always the game's own.")

// INI keys whose values are text a player makes up: taken as they stand (settings.h).
constexpr const char* kProductTextKeys[] = {"testfolder", nullptr};
