// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "modstart.h"

#include "launch.h"
#include "product.h"
#include "toml.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "modmark.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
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

// Our own DLL, or a copy of it: the launcher loads the one beside it, and that one alone does anything (launch.h).
bool is_ours(const std::wstring& dll) { return _wcsicmp(last(dll).c_str(), PRODUCT_DLL_W) == 0; }

// Another co-op mod, or one that gives the game's save file another name (ours has one of its own already).
bool left_out(const std::wstring& dll) {
    static constexpr const wchar_t* kThese[] = {L"ersc.dll", L"elden_ring_seamless_coop.dll", L"eldenring_alt_saves.dll", L"er_fps_unlock.dll"};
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

// A profile with nothing in it yet.
toml::Value empty_profile() {
    toml::Value root = toml::Value::group(), game = toml::Value::group();
    game.set("game", toml::Value::of("eldenring"));
    root.set("profileVersion", toml::Value::of("v1"));
    root.set("supports", toml::Value::tables());
    root.find("supports")->list.push_back(game);
    return root;
}

bool start_file(const std::wstring& file, const Asked& asked, const std::wstring& our_dll, Plan* out, std::string* why, std::string* fix) {
    // Elden Ring Reforged in its own online mode: another multiplayer, by its makers' servers. Its launcher writes this profile for it.
    if (_wcsicmp(last(file).c_str(), L"err.me3") == 0 && is_file(above(above(file)) + L"\\launcher\\ReforgedLauncher.exe")) {
        *why = "this is Elden Ring Reforged in its own online mode, which cannot be used together with this mod";
        *fix = "Start Reforged with its file \"2 - Launch ELDEN RING Reforged - Offline or Seamless\" instead";
        return false;
    }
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
        out->loader = is_file(asked.loader) ? asked.loader : engine2_for(above(file));
        if (!out->loader.empty()) return true;
        *why = "Mod Engine 2 was not found beside " + utf8(file);
        *fix = "Keep the modengine2 folder of the mod beside its settings file";
        return false;
    }
    if (!from_me3(text, above(file), our_dll, out, &error, &asked)) {
        *why = "the mod's file " + utf8(file) + " could not be read: " + error;
        return false;
    }
    out->loader = is_file(asked.loader) ? asked.loader : me3_for(above(file));
    if (!out->loader.empty()) return true;
    *why = "the mod needs the mod loader me3, and it was not found, neither with the mod nor installed";
    *fix = "Install me3, or keep the me3 that came with the mod beside its files";
    return false;
}

}  // namespace

std::string save_ending(const std::string& file) {
    std::string name = file.substr(file.find_last_of("\\/") + 1);
    for (char& c : name) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    if (name.size() >= 3 && name.compare(name.size() - 3, 3, "co2") == 0) {
        name.resize(name.size() - 3);
        if (!name.empty() && name.back() == '.') name += "sl2";
    }
    if (name.empty() || name == "er0000.sl2") return {};
    if (name.rfind("er0000.", 0) == 0) {
        const std::string out = name.substr(7);
        const bool plain = std::all_of(out.begin(), out.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); });
        if (plain && !out.empty() && out.size() <= 8 && out.rfind("sl2", 0) != 0 && out.rfind("co2", 0) != 0) return out;
    }
    uint32_t h = 2166136261u;  // (FNV-1a)
    for (char c : name) h = (h ^ static_cast<unsigned char>(c)) * 16777619u;
    char out[9];
    std::snprintf(out, sizeof(out), "m%07x", (h ^ h >> 28) & 0xFFFFFFFu);
    return out;
}

bool from_me3(const std::string& text, const std::wstring& folder, const std::wstring& our_dll, Plan* out, std::string* why, const Asked* more) {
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
    if (more) {  // (what the command line names comes before the profile's own, as in me3)
        const auto before = [](toml::Value* to, const List& paths) {
            std::vector<toml::Value> all;
            for (const std::wstring& p : paths) {
                all.push_back(toml::Value::group());
                all.back().set("path", toml::Value::of(utf8(p)));
            }
            to->list.insert(to->list.begin(), all.begin(), all.end());
        };
        before(&packages, more->packages);
        before(&natives, more->natives);
        if (!more->savefile.empty()) root.set("savefile", toml::Value::of(more->savefile));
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
    // me3 ends when one that another has to come before or after is not there, or when one that is loaded later has to come before an early one
    // (ours is): what names ours, which is the first in any case, or one that is left out goes out as well.
    const auto no_order = [](toml::Value* n) {
        for (const char* key : {"load_before", "load_after"}) {
            toml::Value* const names = n->find(key);
            if (!names || names->kind != toml::Value::kList) continue;
            auto& l = names->list;
            l.erase(std::remove_if(l.begin(), l.end(), [](const toml::Value& v) { return is_ours(wide(v.text_of("id"))) || left_out(wide(v.text_of("id"))); }), l.end());
            if (l.empty()) n->erase(key);
        }
    };
    for (toml::Value& n : natives.list) {
        const std::wstring at = placed(n.text_of("path"), folder);
        if (is_ours(at)) continue;
        if (left_out(at)) {
            out->without.push_back(at);
            continue;
        }
        no_order(&n);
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
        for (const toml::Value& d : dlls->list) {
            // (Ours in its list: Mod Engine 2 asks for it once the launcher has loaded it, and Windows gives it the same one; a copy does nothing.)
            if (!d.text.empty() && !is_ours(wide(d.text))) out->dlls.push_back(placed(d.text, folder));
        }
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
            *why = utf8(last(d)) + " is in its external_dlls, and cannot be loaded together with this mod: take it out of that list";
            return false;
        }
    }
    return true;
}

namespace {
// Mod Engine 2's settings file in a mod's folder. Some mods give theirs a longer name (config_eldenring...toml): taken when it is the only one.
std::wstring engine2_settings(const std::wstring& folder) {
    if (is_file(folder + L"\\config_eldenring.toml")) return folder + L"\\config_eldenring.toml";
    const List found = files(folder, L"config_eldenring*.toml");
    return found.size() == 1 ? found[0] : std::wstring();
}

// The same mod through me3: what Mod Engine 2's settings name, as a profile.
bool as_me3(const std::wstring& our_dll, Plan* plan) {
    toml::Value root = empty_profile();
    Asked all;
    all.packages = plan->folders;
    all.natives = plan->dlls;
    Plan other;
    std::string why;
    if (!from_me3(toml::write(root), L"", our_dll, &other, &why, &all)) return false;
    for (const std::wstring& f : plan->folders) {
        if (!*modmark::of_folder(f)) continue;
        other.loader = me3_for(f);
        break;
    }
    if (other.loader.empty()) return false;
    other.from = plan->from;
    *plan = other;
    return true;
}

bool find_it(const Asked& asked, const std::wstring& our_dll, Plan* out, std::string* why, std::string* fix) {
    if (asked.mod.empty()) {  // me3 without a profile: what its command line names is all
        if (!from_me3(toml::write(empty_profile()), L"", our_dll, out, why, &asked)) return false;
        out->name = last(asked.packages.empty() ? asked.natives.front() : asked.packages.back());
        out->loader = is_file(asked.loader) ? asked.loader : installed_me3();
        if (!out->loader.empty()) return true;
        *why = "the mod loader me3 was not found";
        *fix = "Install me3 and start this again";
        return false;
    }
    std::wstring at = full(asked.mod);
    if (is_file(at)) {
        if (ends(at, L".me3") || ends(at, L".toml")) return start_file(at, asked, our_dll, out, why, fix);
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
            return start_file(at + place, asked, our_dll, out, why, fix);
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
            return start_file(found[0], asked, our_dll, out, why, fix);
        }
    }
    const std::wstring engine2 = engine2_settings(at);
    if (!engine2.empty()) return start_file(engine2, asked, our_dll, out, why, fix);
    if (looks_like_files(at)) {
        toml::Value root = empty_profile(), package = toml::Value::group();
        package.set("path", toml::Value::of(utf8(at)));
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

bool find(const Asked& asked, const std::wstring& our_dll, Plan* out, std::string* why, std::string* fix) {
    if (!find_it(asked, our_dll, out, why, fix)) return false;
    // A big mod that is loaded in another way than its own launcher's has no save file named: its characters stay out of the plain game's all the same.
    const std::string mark = modmark::of_folders(out->folders);
    if (out->save.empty()) out->save = mark;
    if (!mark.empty()) out->name = mark == "cnv" ? L"The Convergence" : L"Elden Ring Reforged";
    // Measured: The Convergence in Mod Engine 2 comes to the title, and there the game cannot save ("Save data is corrupted"). me3 gives the game
    // more memory, which these two need; both bring it. So what Mod Engine 2's settings name is started through that.
    if (!mark.empty() && out->kind == Kind::kModEngine2) {
        const std::wstring name = out->name;
        if (!as_me3(our_dll, out)) {
            *why = utf8(name) + " does not work in Mod Engine 2, where the game cannot save, and the mod loader me3 was not found";
            *fix = "Name the folder of " + utf8(name) + " itself: it brings me3, which is used then";
            return false;
        }
        out->name = name;
        out->save = mark;
    }
    return true;
}

std::wstring me3_profiles() {
    wchar_t local[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    return n && n < MAX_PATH ? std::wstring(local) + L"\\garyttierney\\me3\\config\\profiles" : std::wstring();
}

Asked from_me3_line(const std::vector<std::wstring>& args, const std::wstring& folder, const std::wstring& profiles) {
    Asked out;
    std::wstring profile, dir = profiles;
    const auto at = [&](std::wstring p) {
        std::replace(p.begin(), p.end(), L'/', L'\\');
        return full(absolute(p) ? p : folder + L"\\" + p);
    };
    for (size_t i = 0; i < args.size() && args[i] != L"--"; ++i) {
        // -p X, -pX, -p=X, --profile X, --profile=X
        const auto is = [&](const wchar_t* brief, const wchar_t* name, std::wstring* value) {
            const std::wstring& a = args[i];
            const std::wstring whole = name;
            if (a == whole || (brief && a == brief)) {
                if (i + 1 >= args.size()) return false;
                *value = args[++i];
                return true;
            }
            if (!a.compare(0, whole.size() + 1, whole + L"=")) {
                *value = a.substr(whole.size() + 1);
                return true;
            }
            if (!brief || a.compare(0, 2, brief) != 0) return false;
            *value = a.substr(a[2] == L'=' ? 3 : 2);
            return true;
        };
        std::wstring v;
        if (is(L"-p", L"--profile", &v)) profile = v;
        else if (is(nullptr, L"--profile-dir", &v)) dir = at(v);
        else if (is(nullptr, L"--package", &v)) out.packages.push_back(at(v));
        else if (is(L"-n", L"--native", &v)) out.natives.push_back(at(v));
        else if (is(nullptr, L"--savefile", &v)) out.savefile = utf8(v);
    }
    out.natives.erase(std::remove_if(out.natives.begin(), out.natives.end(), &is_ours), out.natives.end());
    if (profile.empty()) return out;
    out.mod = at(profile);  // (when it is nowhere: what the message names)
    for (const std::wstring& p : {at(profile), at(profile + L".me3"), dir + L"\\" + profile, dir + L"\\" + profile + L".me3"}) {
        if (!is_file(p)) continue;
        out.mod = p;
        break;
    }
    return out;
}

bool is_mod_folder(const std::wstring& folder) {
    return is_file(folder + L"\\internals\\launcher\\ReforgedLauncher.exe") || !files(folder, L"*.me3").empty() || !files(folder + L"\\me3", L"*.me3").empty() ||
           !engine2_settings(folder).empty();
}

}  // namespace modstart
