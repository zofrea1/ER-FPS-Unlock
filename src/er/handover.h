// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Our DLL in the list of another mod loader: a player starts the game as they are used to (Mod Engine 2's .bat, a .me3 file, the start file of a
// big mod), with our DLL named there as any other co-op mod's would be.
//
// The guards cannot be put in that way: me3 loads an ordinary DLL once the game runs, others seconds later. So that start is not used. The DLL
// reads what the loader was asked to start, starts our launcher with it, and ends the process, 0.1 to 0.2 s after its beginning with me3 and Mod
// Engine 2, before it has a window. The launcher waits for that end and starts the same mod itself (modstart.h), in the one way that every start of ours goes.
//
// What the DLL has read goes to the launcher in the environment: one variable each, taken out again there. kHandedOn stays in it, for the game that
// is started then: a DLL that finds it and still no launcher's block (launch.h) does not hand the start over a second time.

#include <string>

namespace handover {

struct Handed {
    unsigned long process = 0;  // the one that ends; 0: nobody handed anything over
    std::wstring by;            // kMe3, kEngine2 or kOther
    std::wstring loader;        // me3.exe or modengine2.dll, in full ("": not found, as with the me3 of Linux, which is no process of Windows)
    std::wstring line;          // me3's command line
    std::wstring folder;        // ... and the folder that it runs in
    std::wstring config;        // Mod Engine 2's settings file ("": its usual one)
};

constexpr const wchar_t* kMe3 = L"me3";
constexpr const wchar_t* kEngine2 = L"Mod Engine 2";
constexpr const wchar_t* kOther = L"another program";

// The DLL's side, from DllMain: starts the launcher (beside our folder, else beside the game). True: it runs, and this process has to end now.
// False: `why` says what is missing, in a whole sentence.
bool hand_over(const std::wstring& our_dll, const std::wstring& game, std::wstring* why);

// The launcher's side: what it was handed, out of the environment.
Handed take();

}  // namespace handover
