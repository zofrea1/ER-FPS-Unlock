// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "product.h"
#include "settings.h"

#include "fpsu_buildcfg.h"
#include "inivalue_base.h"
#include "lang.h"
#include "log.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cctype>
#include <cstdlib>
#include <cstring>

namespace {

std::string trim(std::string s) {
    size_t b = 0;
    while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    size_t e = s.size();
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// F1 .. F12 by name, or a virtual key number; "none", "off" or 0: no key. -1: none of these.
int parse_key(const std::string& v) {
    const std::string s = lower(trim(v));
    if (s == "none" || s == "off" || s == "0") return 0;
    if (s.size() >= 2 && s[0] == 'f') {
        const int n = std::atoi(s.c_str() + 1);
        if (n >= 1 && n <= 12) return VK_F1 + n - 1;
    }
    const int n = std::atoi(s.c_str());
    return n > VK_XBUTTON2 && n < 256 ? n : -1;  // (1 to 6 are the mouse's buttons)
}

}  // namespace

bool settings_parse_bool(const std::string& value) {
    const std::string s = lower(trim(value));
    return s == "1" || s == "true" || s == "yes" || s == "on";
}

void settings_ini_path(const wchar_t* dll_path, wchar_t* full, size_t size) {
    wchar_t path[MAX_PATH];
    lstrcpynW(path, dll_path, MAX_PATH);
    if (wchar_t* slash = wcsrchr(path, L'\\')) slash[1] = 0;
    _snwprintf_s(full, size, _TRUNCATE, L"%s" PRODUCT_INI_W, path);
}

namespace {

// The file's bytes. Shared with anyone who has it open (an editor); a short wait for one that has not shared it. This
// runs in DllMain first: kernel32 only.
IniState read_file(const wchar_t* path, std::string* bytes, DWORD* error) {
    HANDLE f = INVALID_HANDLE_VALUE;
    for (int i = 0; i < 10; ++i) {
        f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                        FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f != INVALID_HANDLE_VALUE) break;
        *error = GetLastError();
        if (*error == ERROR_FILE_NOT_FOUND || *error == ERROR_PATH_NOT_FOUND) return IniState::missing;
        if (*error != ERROR_SHARING_VIOLATION && *error != ERROR_LOCK_VIOLATION) return IniState::unreadable;
        Sleep(20);
    }
    if (f == INVALID_HANDLE_VALUE) return IniState::unreadable;
    LARGE_INTEGER size = {};
    bool ok = GetFileSizeEx(f, &size) != 0;
    if (!ok) *error = GetLastError();
    if (ok && size.QuadPart > (1 << 20)) {  // not this file: ours is a few KB
        ok = false;
        *error = ERROR_FILE_TOO_LARGE;
    }
    if (ok) {
        bytes->resize(static_cast<size_t>(size.QuadPart));
        DWORD got = 0;
        ok = bytes->empty() || ReadFile(f, &(*bytes)[0], static_cast<DWORD>(bytes->size()), &got, nullptr);
        if (!ok) *error = GetLastError();
        bytes->resize(ok ? got : 0);
    }
    CloseHandle(f);
    return ok ? IniState::read : IniState::unreadable;
}

// The text as UTF-8 without a byte order mark. *plain: the bytes were that already (or an old code page's, left as they
// are). UTF-16 without a mark is told by its zeros: the file's own text is ASCII.
std::string decode(const std::string& bytes, bool* plain) {
    *plain = false;
    const auto at = [&bytes](size_t i) { return static_cast<unsigned char>(bytes[i]); };
    const size_t n = bytes.size();
    if (n >= 3 && at(0) == 0xEF && at(1) == 0xBB && at(2) == 0xBF) return bytes.substr(3);
    size_t from = 0;
    bool little = n >= 2 && at(0) == 0xFF && at(1) == 0xFE;
    bool big = n >= 2 && at(0) == 0xFE && at(1) == 0xFF;
    if (little || big) {
        from = 2;
    } else {
        size_t zeros[2] = {};
        for (size_t i = 0; i < n; ++i) zeros[i & 1] += at(i) == 0;
        little = zeros[1] > n / 4 && zeros[0] < n / 16;
        big = zeros[0] > n / 4 && zeros[1] < n / 16;
    }
    if (!little && !big) {
        *plain = true;
        return bytes;
    }
    std::wstring wide;
    for (size_t i = from; i + 1 < n; i += 2) {
        wide += static_cast<wchar_t>(little ? at(i) | at(i + 1) << 8 : at(i + 1) | at(i) << 8);
    }
    const int chars = static_cast<int>(wide.size());
    const int size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), chars, nullptr, 0, nullptr, nullptr);
    std::string text(static_cast<size_t>(size), '\0');
    if (size) WideCharToMultiByte(CP_UTF8, 0, wide.data(), chars, &text[0], size, nullptr, nullptr);
    return text;
}

// Text a player makes up: taken as it stands (settings.h).
bool is_text_key(const std::string& key) {
    for (const char* const* k = kProductTextKeys; *k; ++k) {
        if (key == *k) return true;
    }
    return false;
}

// Any other value: without a ';' comment, then without the quotes around it.
std::string plain_value(std::string v) {
    v = trim(v.substr(0, v.find(';')));
    if (v.size() >= 2 && (v[0] == '"' || v[0] == '\'') && v.back() == v[0]) v = trim(v.substr(1, v.size() - 2));
    return v;
}

// Every line without its '#' comment, trimmed; empty lines and those that start with ';' are left out.
void each_line(const std::string& text, const std::function<void(const std::string& line)>& fn) {
    for (size_t at = 0; at < text.size();) {
        size_t end = text.find_first_of("\r\n", at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        line = trim(line.substr(0, line.find('#')));
        if (!line.empty() && line[0] != ';') fn(line);
    }
}

// A `key = value` line's two sides. False: no '=' in it, or nothing before it.
bool split(const std::string& line, std::string* key, std::string* value) {
    const size_t eq = line.find('=');
    if (eq == std::string::npos) return false;
    *key = lower(trim(line.substr(0, eq)));
    *value = trim(line.substr(eq + 1));
    if (!is_text_key(*key)) *value = plain_value(*value);
    return !key->empty();
}

IniState read_text(const wchar_t* dll_path, std::string* text, DWORD* error) {
    wchar_t full[MAX_PATH];
    settings_ini_path(dll_path, full, MAX_PATH);
    std::string bytes;
    const IniState state = read_file(full, &bytes, error);
    if (state != IniState::read) return state;
    bool plain = false;
    *text = decode(bytes, &plain);
    bool any = false;
    each_line(*text, [&any](const std::string& line) {
        std::string key, value;
        any = any || split(line, &key, &value);
    });
    return any ? IniState::read : IniState::empty;
}

// The letters and digits of a name, in lower case: "Prepare to Co-op" is "preparetocoop".
std::string letters(const std::string& s) {
    std::string out;
    for (char c : lower(s)) {
        if (std::isalnum(static_cast<unsigned char>(c))) out += c;
    }
    return out;
}

}  // namespace

std::string settings_value(const std::string& raw, bool text) {
    const std::string v = trim(raw.substr(0, raw.find('#')));
    return text ? v : plain_value(v);
}

bool settings_read_keys(const wchar_t* dll_path,
                        const std::function<void(const std::string& key, const std::string& value)>& fn) {
    std::string text;
    DWORD error = 0;
    if (read_text(dll_path, &text, &error) != IniState::read) return false;
    each_line(text, [&fn](const std::string& line) {
        std::string key, value;
        if (split(line, &key, &value)) fn(key, value);
    });
    return true;
}

IniSwitch settings_read_switch(const wchar_t* dll_path, const char* key_name, const char* old_name) {
    IniSwitch s;
    std::string text;
    s.state = read_text(dll_path, &text, &s.error);
    if (s.state != IniState::read) return s;
    int yes = 0, no = 0;
    each_line(text, [&](const std::string& line) {
        const std::string kName = key_name;
        std::string key, value;
        if (!split(line, &key, &value)) {
            // The key without a '=' ("PrepareToCoop false", "PrepareToCoop: false"). A section's header is not one.
            if (line[0] != '[' && letters(line.substr(0, line.find_first_of(" \t:"))) == kName) {
                s.understood = false;
                s.said = line;
            }
            return;
        }
        const std::string name = key == old_name ? kName : letters(key);
        if (name.compare(0, kName.size(), kName) != 0) return;
        const std::string v = lower(value);
        const bool off = v == "0" || v == "false" || v == "no" || v == "off";
        if (name != kName || (!off && !settings_parse_bool(v))) {
            s.understood = false;
            s.said = line;
        }
        ++(off ? no : yes);
    });
    if (s.understood && yes && no) s.understood = false;  // two lines that say different things: `said` stays empty
    s.on = !s.understood || no == 0;
    return s;
}

bool settings_make_plain(const wchar_t* dll_path) {
    wchar_t full[MAX_PATH], temp[MAX_PATH + 8];
    settings_ini_path(dll_path, full, MAX_PATH);
    std::string bytes;
    DWORD error = 0;
    if (read_file(full, &bytes, &error) != IniState::read) return false;
    bool plain = false;
    const std::string text = decode(bytes, &plain);
    if (plain) return true;
    _snwprintf_s(temp, _TRUNCATE, L"%s.new", full);
    HANDLE f = CreateFileW(temp, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD wrote = 0;
    bool ok = f != INVALID_HANDLE_VALUE &&
              WriteFile(f, text.data(), static_cast<DWORD>(text.size()), &wrote, nullptr) && wrote == text.size() &&
              FlushFileBuffers(f);
    if (!ok) error = GetLastError();
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    if (ok && !MoveFileExW(temp, full, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        ok = false;
        error = GetLastError();
    }
    if (ok) {
        LOG_INFO("Settings: the INI was not plain text (UTF-16, or a byte order mark): written again as UTF-8, its text "
                 "unchanged");
    } else {
        LOG_ERROR("Settings: the INI is not plain text (UTF-16, or a byte order mark) and could not be written again as "
                  "UTF-8 (error %lu)", error);
        DeleteFileW(temp);
    }
    return ok;
}

Settings settings_load(const wchar_t* dll_path) {
    Settings s;
    wchar_t full[MAX_PATH];
    settings_ini_path(dll_path, full, MAX_PATH);
    char narrow[MAX_PATH * 3];
    WideCharToMultiByte(CP_UTF8, 0, full, -1, narrow, sizeof(narrow), nullptr, nullptr);
    inivalue::Notes notes;
    const bool read = settings_read_keys(dll_path, [&](const std::string& key, const std::string& val) {
        if (key == "settingsmenu") {
            s.settings_menu = inivalue::yes_no("SettingsMenu", val, s.settings_menu, &notes);
        } else if (key == "settingsmenukey") {
            const int vk = parse_key(val);
            s.settings_menu_key = vk < 0 ? VK_F1 : vk;
            if (vk < 0) inivalue::note(&notes, "SettingsMenuKey", val, "is no key (F1 to F12, or none)", "F1");
        } else if (key == "language") {
            // (lang_from_name takes a name it does not know for English: here the game's language is the better guess)
            const char* code = lang_from_name(val.c_str());
            const bool known = !code || std::strcmp(code, "en") != 0 || lower(val).rfind("en", 0) == 0;
            strncpy_s(s.language, known ? val.c_str() : "auto", _TRUNCATE);
            if (!known) inivalue::note(&notes, "Language", val, "is none of the mod's languages", "auto");
        } else if (key == "remotecontrol") {
            s.remote_control = FPSU_DIAGNOSTICS && settings_parse_bool(val);
#if FPSU_DIAGNOSTICS
        } else if (key == "testonlyourinput") {
            s.test_only_our_input = settings_parse_bool(val);
#endif
        }
    });
    if (read) {
        LOG_INFO("Settings: read from %s", narrow);
    } else {
        LOG_ERROR("Settings: %s could not be read; every setting has its default", narrow);
    }
    for (const std::string& line : notes) LOG_INFO("Settings: %s", line.c_str());
    return s;
}
