// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "modstart.h"

#include "launch.h"
#include "toml.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "modmark.h"

#include <algorithm>
#include <cwctype>
#include <fstream>
#include <iterator>

namespace modstart {
namespace {

using List = std::vector<std::wstring>;

std::string utf8(const std::wstring& s) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    if (n) WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &out[0], n, nullptr, nullptr);
    return out;
}
std::wstring wide(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    if (n) MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &out[0], n);
    return out;
}
std::wstring lower(std::wstring s) {
    for (wchar_t& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}
bool is_file(const std::wstring& p) {
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
bool is_folder(const std::wstring& p) {
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
std::wstring full(const std::wstring& p) {
    std::wstring out(32768, L'\0');
    const DWORD n = GetFullPathNameW(p.c_str(), static_cast<DWORD>(out.size()), &out[0], nullptr);
    out.resize(n && n < out.size() ? n : 0);
    while (out.size() > 3 && (out.back() == L'\\' || out.back() == L'/')) out.pop_back();
    return out.empty() ? p : out;
}
std::wstring above(const std::wstring& p) {
    const size_t at = p.find_last_of(L"\\/");
    return at == std::wstring::npos ? L"" : p.substr(0, at);
}
std::wstring last(const std::wstring& p) { return p.substr(p.find_last_of(L"\\/") + 1); }
std::wstring stem(const std::wstring& p) {
    const std::wstring n = last(p);
    const size_t dot = n.find_last_of(L'.');
    return dot == std::wstring::npos || !dot ? n : n.substr(0, dot);
}
bool ends(const std::wstring& s, const wchar_t* end) {
    const size_t n = std::wcslen(end);
    return s.size() >= n && _wcsicmp(s.c_str() + s.size() - n, end) == 0;
}
bool absolute(const std::wstring& p) { return (p.size() > 2 && p[1] == L':') || (p.size() > 1 && (p[0] == L'\\' || p[0] == L'/') && (p[1] == L'\\' || p[1] == L'/')); }
std::wstring placed(const std::string& path, const std::wstring& folder) {
    std::wstring p = wide(path);
    std::replace(p.begin(), p.end(), L'/', L'\\');
    return full(absolute(p) ? p : folder + L"\\" + p);
}

bool read(const std::wstring& path, std::string* out) {
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f) return false;
    out->assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}
List files(const std::wstring& folder, const wchar_t* pattern) {
    List out;
    WIN32_FIND_DATAW d;
    const HANDLE h = FindFirstFileW((folder + L"\\" + pattern).c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) out.push_back(folder + L"\\" + d.cFileName);
    } while (FindNextFileW(h, &d));
    FindClose(h);
    std::sort(out.begin(), out.end());
    return out;
}

// Another co-op mod, or one that gives the game's save file another name (ours has one of its own already).
bool left_out(const std::wstring& dll) {
    static constexpr const wchar_t* kThese[] = {L"ersc.dll", L"elden_ring_seamless_coop.dll", L"eldenring_alt_saves.dll", L"er_prepare_to_coop.dll",
                                                L"er_fps_unlock.dll"};
    const std::wstring n = lower(last(dll));
    return std::any_of(std::begin(kThese), std::end(kThese), [&](const wchar_t* t) { return n == t; });
}

// What a folder of files for the game has in it.
bool looks_like_files(const std::wstring& folder) {
    if (is_file(folder + L"\\regulation.bin")) return true;
    static constexpr const wchar_t* kParts[] = {L"action", L"asset", L"chr", L"event", L"facegen", L"map", L"material", L"menu", L"msg", L"param", L"parts",
                                                L"script", L"sd", L"sfx", L"shader"};
    return std::any_of(std::begin(kParts), std::end(kParts), [&](const wchar_t* p) { return is_folder(folder + L"\\" + p); });
}

std::wstring installed_me3() {
    for (const wchar_t* key_name : {L"Software\\garyttierney\\me3", L"Software\\me3"}) {
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, key_name, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) continue;
        wchar_t path[1024] = {};
        DWORD size = sizeof(path) - sizeof(wchar_t), type = 0;
        const bool ok = RegQueryValueExW(key, L"Install_Dir", nullptr, &type, reinterpret_cast<BYTE*>(path), &size) == ERROR_SUCCESS && type == REG_SZ;
        RegCloseKey(key);
        if (ok && is_file(std::wstring(path) + L"\\bin\\me3.exe")) return std::wstring(path) + L"\\bin\\me3.exe";
    }
    wchar_t local[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    for (const wchar_t* at : {L"\\Programs\\garyttierney\\me3\\bin\\me3.exe", L"\\Programs\\me3\\bin\\me3.exe"}) {
        if (n && n < MAX_PATH && is_file(std::wstring(local) + at)) return std::wstring(local) + at;
    }
    return {};
}

// The me3 that belongs to what lies in `folder`: beside it, or up to three folders further up.
std::wstring me3_for(std::wstring folder) {
    for (int up = 0; up < 4 && !folder.empty(); ++up, folder = above(folder)) {
        for (const wchar_t* at : {L"\\me3.exe", L"\\Windows\\me3.exe", L"\\bin\\me3.exe", L"\\bin\\win64\\me3.exe", L"\\me3\\Windows\\me3.exe", L"\\me3\\bin\\me3.exe",
                                  L"\\me3\\me3.exe"}) {
            if (is_file(folder + at)) return folder + at;
        }
    }
    return installed_me3();
}

std::wstring engine2_for(std::wstring folder) {
    for (int up = 0; up < 3 && !folder.empty(); ++up, folder = above(folder)) {
        for (const wchar_t* at : {L"\\modengine2\\bin\\modengine2.dll", L"\\bin\\modengine2.dll", L"\\modengine2.dll"}) {
            if (is_file(folder + at)) return folder + at;
        }
    }
    return {};
}

bool start_file(const std::wstring& file, const std::wstring& our_dll, Plan* out, std::string* why, std::string* fix) {
    std::string text;
    if (!read(file, &text)) {
        *why = "the mod's file " + utf8(file) + " could not be read";
        return false;
    }
    out->from = file;
    out->name = stem(file);
    std::string error;
    const toml::Value root = toml::Reader().read(text, &error);
    if (error.empty() && (root.find("modengine") || root.find("extension")) && !root.find("profileVersion")) {
        out->kind = Kind::kModEngine2;
        out->name = last(above(file));
        if (!from_engine2(text, above(file), out, &error)) {
            *why = "the mod's file " + utf8(file) + " could not be read: " + error;
            return false;
        }
        out->loader = engine2_for(above(file));
        if (!out->loader.empty()) return true;
        *why = "Mod Engine 2 was not found beside " + utf8(file);
        *fix = "Keep the modengine2 folder of the mod beside its settings file";
        return false;
    }
    if (!from_me3(text, above(file), our_dll, out, &error)) {
        *why = "the mod's file " + utf8(file) + " could not be read: " + error;
        return false;
    }
    out->loader = me3_for(above(file));
    if (!out->loader.empty()) return true;
    *why = "the mod needs the mod loader me3, and it was not found, neither with the mod nor installed";
    *fix = "Install me3, or keep the me3 that came with the mod beside its files";
    return false;
}

}  // namespace

std::string save_ending(const std::string& file) {
    const size_t dot = file.find_last_of('.');
    if (dot == std::string::npos) return {};
    std::string out = file.substr(dot + 1);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) return {};
    }
    return out.size() > 8 || out == "sl2" ? std::string{} : out;
}

bool from_me3(const std::string& text, const std::wstring& folder, const std::wstring& our_dll, Plan* out, std::string* why) {
    toml::Value root = toml::Reader().read(text, why);
    if (!why->empty()) return false;
    // (each of the two lists has two names)
    const auto list = [&](const char* name, const char* other) {
        toml::Value v = root.find(name) ? *root.find(name) : root.find(other) ? *root.find(other) : toml::Value::tables();
        root.erase(name);
        root.erase(other);
        return v;
    };
    toml::Value packages = list("packages", "package"), natives = list("natives", "native"), loaded = toml::Value::tables();
    if (packages.kind != toml::Value::kList || natives.kind != toml::Value::kList) {
        *why = "its packages or natives are no list";
        return false;
    }
    for (toml::Value& p : packages.list) {
        const std::string path = p.text_of("path").empty() ? p.text_of("source") : p.text_of("path");
        const std::wstring at = placed(path, folder);
        p.erase("source");
        p.set("path", toml::Value::of(utf8(at)));
        if (p.is("enabled", true) && !path.empty()) out->folders.push_back(at);
    }
    toml::Value ours = toml::Value::group();
    ours.set("path", toml::Value::of(utf8(our_dll)));
    ours.set("load_early", toml::Value::of(true));
    toml::Value start = toml::Value::group();
    start.set("function", toml::Value::of(launch::kStartFunction));
    ours.set("initializer", start);
    loaded.list.push_back(ours);
    for (toml::Value& n : natives.list) {
        const std::wstring at = placed(n.text_of("path"), folder);
        if (left_out(at)) {
            if (_wcsicmp(last(at).c_str(), last(our_dll).c_str()) != 0) out->without.push_back(at);
            continue;
        }
        n.set("path", toml::Value::of(utf8(at)));
        if (n.is("enabled", true)) out->dlls.push_back(at);
        loaded.list.push_back(n);
    }
    out->kind = Kind::kMe3;
    out->save = save_ending(root.text_of("savefile"));
    root.erase("savefile");
    root.erase("savefile_exts");
    root.erase("start_online");
    root.erase("disable_arxan");
    if (!root.find("profileVersion")) root.set("profileVersion", toml::Value::of("v1"));
    root.set("start_online", toml::Value::of(false));    // (our cut-off holds all the same)
    root.set("disable_arxan", toml::Value::of(false));   // (our DLL does it, before the others are loaded)
    root.set("packages", packages);
    root.set("natives", loaded);
    out->profile = toml::write(root);
    return true;
}

bool from_engine2(const std::string& text, const std::wstring& folder, Plan* out, std::string* why) {
    const toml::Value root = toml::Reader().read(text, why);
    if (!why->empty()) return false;
    const toml::Value *engine = root.find("modengine"), *extension = root.find("extension");
    if (const toml::Value* dlls = engine ? engine->find("external_dlls") : nullptr) {
        for (const toml::Value& d : dlls->list) if (!d.text.empty()) out->dlls.push_back(placed(d.text, folder));
    }
    const toml::Value* loader = extension ? extension->find("mod_loader") : nullptr;
    if (loader && loader->is("enabled", false)) {
        if (const toml::Value* mods = loader->find("mods")) {
            for (const toml::Value& m : mods->list) {
                if (m.is("enabled", true) && !m.text_of("path").empty()) out->folders.push_back(placed(m.text_of("path"), folder));
            }
        }
        // (of two mods with the same file the first in the list wins here)
        std::reverse(out->folders.begin(), out->folders.end());
    }
    for (const std::wstring& d : out->dlls) {
        if (left_out(d)) {
            *why = utf8(last(d)) + " is in its external_dlls, which cannot be loaded together with this mod: take it out of the list";
            return false;
        }
    }
    return true;
}

namespace {
bool find_it(const std::wstring& asked, const std::wstring& our_dll, Plan* out, std::string* why, std::string* fix) {
    std::wstring at = full(asked);
    if (is_file(at)) {
        if (ends(at, L".me3") || ends(at, L".toml")) return start_file(at, our_dll, out, why, fix);
        at = above(at);  // (a mod's own start file: its folder)
    }
    if (!is_folder(at)) {
        *why = "the mod was not found: there is no " + utf8(at);
        *fix = "Look at the Mod line in the settings file, or at the path of the shortcut";
        return false;
    }
    // Elden Ring Reforged: its own launcher prepares the mod's files and writes the profile for the mode without its servers.
    if (is_file(at + L"\\internals\\launcher\\ReforgedLauncher.exe")) {
        for (const wchar_t* place : {L"\\internals\\modengine\\err_offline.me3", L"\\internals\\launcher\\err_offline.me3", L"\\internals\\err_offline.me3", L"\\err_offline.me3"}) {
            if (!is_file(at + place)) continue;
            return start_file(at + place, our_dll, out, why, fix);
        }
        *why = "Elden Ring Reforged has not been prepared yet";
        *fix = "Start it once with its own file \"2 - Launch ELDEN RING Reforged - Offline or Seamless\", close the game on its title screen, and start "
               "this again. Do the same after each update of Reforged";
        return false;
    }
    for (const wchar_t* place : {L"", L"\\me3"}) {
        List found = files(at + place, L"*.me3");
        if (found.size() > 1) {  // a profile with another co-op mod is the same without it
            List other = found;
            other.erase(std::remove_if(other.begin(), other.end(), [](const std::wstring& f) { return lower(last(f)).find(L"seamless") != std::wstring::npos; }), other.end());
            if (!other.empty()) found = other;
        }
        if (found.size() > 1) {
            *why = "there is more than one .me3 file in " + utf8(at + place);
            *fix = "Name the one that you want to play instead of the folder";
            return false;
        }
        if (found.size() == 1) {
            return start_file(found[0], our_dll, out, why, fix);
        }
    }
    if (is_file(at + L"\\config_eldenring.toml")) return start_file(at + L"\\config_eldenring.toml", our_dll, out, why, fix);
    if (looks_like_files(at)) {
        toml::Value root = toml::Value::group(), package = toml::Value::group(), game = toml::Value::group();
        package.set("path", toml::Value::of(utf8(at)));
        game.set("game", toml::Value::of("eldenring"));
        root.set("supports", toml::Value::tables());
        root.find("supports")->list.push_back(game);
        root.set("packages", toml::Value::tables());
        root.find("packages")->list.push_back(package);
        if (!from_me3(toml::write(root), at, our_dll, out, why)) return false;
        out->name = last(at);
        out->loader = me3_for(at);
        if (!out->loader.empty()) return true;
        *why = "the mod is a folder of files, which needs the mod loader me3, and me3 is not installed";
        *fix = "Install me3 and start this again";
        return false;
    }
    *why = "nothing that can be started was found in " + utf8(at);
    *fix = "Name the mod's .me3 file, its config_eldenring.toml, or the folder that holds its files";
    return false;
}
}  // namespace

bool find(const std::wstring& asked, const std::wstring& our_dll, Plan* out, std::string* why, std::string* fix) {
    if (!find_it(asked, our_dll, out, why, fix)) return false;
    // A big mod that is loaded in another way than its own launcher's has no save file named: its characters stay out of the plain game's all the same.
    const std::string mark = modmark::of_folders(out->folders);
    if (out->save.empty()) out->save = mark;
    if (!mark.empty()) out->name = mark == "cnv" ? L"The Convergence" : L"Elden Ring Reforged";
    // Measured: The Convergence in Mod Engine 2 comes to the title, and there the game cannot save ("Save data is corrupted"). me3 gives the game
    // more memory, which these two need; both bring it.
    if (!mark.empty() && out->kind == Kind::kModEngine2) {
        *why = utf8(out->name) + " does not work in Mod Engine 2: the game cannot save there";
        *fix = "Name the folder of " + utf8(out->name) + " itself: it brings the mod loader me3, which is used then";
        return false;
    }
    return true;
}

}  // namespace modstart
