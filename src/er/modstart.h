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
//
// A start that another mod loader has begun with our DLL in its list (handover.h) comes here too: what its command line names is the same mod.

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

// What is to be started.
struct Asked {
    std::wstring mod;                    // a file or a folder; "": only what follows
    std::wstring loader;                 // the me3.exe or modengine2.dll that the player's own start used; "": the mod's, else the installed one
    std::vector<std::wstring> packages;  // what me3's command line adds to the profile: folders of files ...
    std::vector<std::wstring> natives;   // ... and DLLs
    std::string savefile;                // ... and the save file's name

    bool nothing() const { return mod.empty() && packages.empty() && natives.empty(); }
};

// What stands at `asked`. False: nothing that can be started, `why` (no full stop) and `fix` say it.
bool find(const Asked& asked, const std::wstring& our_dll, Plan* out, std::string* why, std::string* fix);
inline bool find(const std::wstring& mod, const std::wstring& our_dll, Plan* out, std::string* why, std::string* fix) {
    Asked asked;
    asked.mod = mod;
    return find(asked, our_dll, out, why, fix);
}

// me3's command line, as it read it: `args` without the program itself, `folder` the one it ran in, `profiles` where it keeps profiles that are
// called by their name alone. Our own DLL is no mod: a line with nothing else is nothing().
Asked from_me3_line(const std::vector<std::wstring>& args, const std::wstring& folder, const std::wstring& profiles);
std::wstring me3_profiles();  // %LOCALAPPDATA%\garyttierney\me3\config\profiles

// Whether a mod's own start file lies in this folder (our launcher, unpacked into the mod's folder as other co-op mods are, starts that mod).
bool is_mod_folder(const std::wstring& folder);

// The parts, for the tests. `folder`: where the file's relative paths begin.
bool from_me3(const std::string& text, const std::wstring& folder, const std::wstring& our_dll, Plan* out, std::string* why, const Asked* more = nullptr);
bool from_engine2(const std::string& text, const std::wstring& folder, Plan* out, std::string* why);
// "ER0000.cnv": "cnv". The game's own and nothing: "". With Yui's co-op mod the same save has co2 behind its ending (ER0000.cnvco2), or in the
// place of the game's own: that is the same mod, so the same one of ours. Any other name (MyMod.sl2, a long ending): eight letters and digits
// made of it, never "": such a mod does not want its characters beside the plain game's.
std::string save_ending(const std::string& file);

}  // namespace modstart
