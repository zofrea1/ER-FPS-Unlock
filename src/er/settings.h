// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring (as Dark Souls III): the INI beside the DLL, ER-Prepare-to-Coop.ini. On the DS1 editions the FPS Unlock reads the file
// (fps-unlock/src/dsr/settings.h) and the co-op reads its own keys through the same reader; there is no Elden Ring
// FPS Unlock of this kind, so the host has this reader of its own, with the same functions (config.cpp is the Remastered one's
// twin) and the few keys of the host itself. Section headers carry no meaning, as there; '#' starts a comment.
//
// What it takes that the DS1 editions' reader does not: UTF-8 with a byte order mark and UTF-16 (Notepad's other
// choices), quotes around a value, and a ';' comment after one. The text a player makes up (Password, UploadLogsTo,
// UploadLogsName, DumpImage) is taken as it stands up to a '#', quotes and ';' included: a password may hold them, and
// FPS Unlock Settings writes it so.

#include <cstddef>
#include <functional>
#include <string>

// The host's own keys.
struct Settings {
    // The in-game settings page (fps-unlock/src/common/settingspage.h), where the co-op has its page.
    bool settings_menu = true;
    int settings_menu_key = 0x70;  // VK_F1
    // The language of the mod's own text: auto (English until the game's language is read), or a code (lang.h).
    char language[32] = "auto";
    // [Diagnostics], diagnostics builds only: the remote control (fps-unlock/src/dsr/remote.h).
    bool remote_control = false;
    // ... and the hidden key TestOnlyOurInput, with RemoteControl only: the game and the page see no controller, keyboard
    // or mouse but the remote control's `pad`, `stick` and `key`, so that somebody at the PC does not play into a test; and
    // the menus take those while another window is in front.
    bool test_only_our_input = false;
};

// Reads the host's keys (missing keys keep their defaults) and logs the file's path.
Settings settings_load(const wchar_t* dll_path);

// The INI's full path: ER-Prepare-to-Coop.ini in the DLL's folder.
void settings_ini_path(const wchar_t* dll_path, wchar_t* full, size_t size);

// Every `key = value` line of the INI: the key in lower case, both trimmed. False when the file gives none.
bool settings_read_keys(const wchar_t* dll_path,
                        const std::function<void(const std::string& key, const std::string& value)>& fn);
bool settings_parse_bool(const std::string& value);
// A value as settings_read_keys gives it, from the text behind the '=' (the settings page hands on what the file says,
// comment and quotes included). `text`: one the player makes up, taken as it stands up to a '#'.
std::string settings_value(const std::string& raw, bool text = false);

enum class IniState {
    read,        // the file was read and holds settings
    missing,     // there is no such file
    unreadable,  // Windows did not let it be read (IniSwitch::error)
    empty,       // no `key = value` line in it: an empty file, or one of zeros after a power cut
};

// The switch, PrepareToCoop: only a plain 0, false, no or off turns the mod off (D42: doubt means offline and a box).
struct IniSwitch {
    IniState state = IniState::read;
    unsigned long error = 0;
    bool on = true;          // a file that does not name the key means on
    bool understood = true;  // false: a value that is neither, two lines that say different things, no '='
    std::string said;        // the line that was not understood; empty: two lines that say different things
};
// `key`: its name in lower case, letters and digits alone; `old_name`: another name it may have ("": none).
IniSwitch settings_read_switch(const wchar_t* dll_path, const char* key, const char* old_name);

// FPS Unlock Settings (fps-unlock/src/common/settingspage.cpp) reads and writes the file's bytes as plain text: a file
// in UTF-16, or with a byte order mark, is written again as UTF-8 without one, its text unchanged. False: it could not
// be, and the page must not write to it. Not in DllMain.
bool settings_make_plain(const wchar_t* dll_path);
