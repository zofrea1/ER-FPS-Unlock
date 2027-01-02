// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// The launcher starts the game together with another mod: what it is given (a file or a folder) and what has to be started for it.
//
//   me3 (a .me3 profile): me3 makes the game's process itself and keeps the mod's files and DLLs for it. So we hand it a profile of our own,
//     made from the mod's: the same files and DLLs, with our DLL in front of them as one that is loaded early. me3 loads such a one at the
//     game's entry point, before any of the game's own code: early enough for our guards (dllmain.cpp). The mod's own me3 is used when it
//     brings one, else the one that is installed. Nothing of the mod is changed.
//   Mod Engine 2 (config_eldenring.toml): its DLL is loaded into the process that we hold, before ours, with the mod's settings file.
//   A folder with nothing but files of the game: a profile for the installed me3.
//
// Taken out of a profile: the DLL of another co-op mod (two cannot be in one game), one that renames the save file, and the profile's own
// name of the save file. Its ending goes in front of ours instead (ER0000.cnv: ER0000.cnvptc), so that an overhaul's characters and those of
// the plain game never come into each other's file.

#include <string>
#include <vector>

namespace modstart {

enum class Kind { kMe3, kModEngine2 };

struct Plan {
    Kind kind = Kind::kMe3;
    std::wstring from;      // the mod's file that says what belongs to it ("": a folder of files)
    std::wstring loader;    // me3.exe, or modengine2.dll
    std::string profile;    // kMe3: the contents of our profile
    std::string save;       // the ending of the mod's save file ("cnv"), "": it names none
    std::wstring name;      // for messages and the log: the profile's name, or the folder's
    std::vector<std::wstring> folders;  // of files that stand in for the game's: a later one over an earlier one
    std::vector<std::wstring> dlls;     // its DLLs that are loaded
    std::vector<std::wstring> without;  // ... and those left out
};

// What stands at `asked`. False: nothing that can be started, `why` (no full stop) and `fix` say it.
bool find(const std::wstring& asked, const std::wstring& our_dll, Plan* out, std::string* why, std::string* fix);

// The parts, for the tests. `folder`: where the file's relative paths begin.
bool from_me3(const std::string& text, const std::wstring& folder, const std::wstring& our_dll, Plan* out, std::string* why);
bool from_engine2(const std::string& text, const std::wstring& folder, Plan* out, std::string* why);
// "ER0000.cnv": "cnv". Letters and digits alone, eight at the most; the game's own and nothing: "".
std::string save_ending(const std::string& file);

}  // namespace modstart
