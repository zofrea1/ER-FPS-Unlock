// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "handover.h"

#include "launch.h"
#include "product.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>

#include <vector>

namespace handover {
namespace {

constexpr const wchar_t* kProcess = L"PTC_HANDED_PROCESS";
constexpr const wchar_t* kBy = L"PTC_HANDED_BY";
constexpr const wchar_t* kLoader = L"PTC_HANDED_LOADER";
constexpr const wchar_t* kLine = L"PTC_HANDED_LINE";
constexpr const wchar_t* kFolder = L"PTC_HANDED_FOLDER";
constexpr const wchar_t* kConfig = L"PTC_HANDED_CONFIG";
constexpr const wchar_t* kHandedOn = L"PTC_HANDED_ON";

std::wstring variable(const wchar_t* name) {
    const DWORD size = GetEnvironmentVariableW(name, nullptr, 0);
    if (!size) return {};
    std::wstring out(size, L'\0');
    const DWORD n = GetEnvironmentVariableW(name, &out[0], size);
    out.resize(n < size ? n : 0);
    return out;
}

bool is_file(const std::wstring& p) {
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
std::wstring above(const std::wstring& p) {
    const size_t at = p.find_last_of(L"\\/");
    return at == std::wstring::npos ? L"" : p.substr(0, at);
}

std::wstring module_path(const wchar_t* name) {
    const HMODULE m = GetModuleHandleW(name);
    if (!m) return {};
    std::wstring out(32768, L'\0');
    out.resize(GetModuleFileNameW(m, &out[0], static_cast<DWORD>(out.size())));
    return out;
}

// What another process was started with. (Its own copy, in the memory that Windows gives each process: where it stands has been the same in every
// 64-bit Windows, and in Wine.)
class Started {
public:
    explicit Started(DWORD id) : process_(OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, id)) {
        using Query = LONG(NTAPI*)(HANDLE, int, void*, ULONG, ULONG*);
        const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        const auto query = ntdll ? reinterpret_cast<Query>(reinterpret_cast<void*>(GetProcAddress(ntdll, "NtQueryInformationProcess"))) : nullptr;
        struct {
            void* exit;
            const char* block;
            void* others[4];
        } basic{};
        if (process_ && query && query(process_, 0, &basic, sizeof(basic), nullptr) >= 0 && basic.block) read(basic.block + 0x20, &parameters_, sizeof(parameters_));
    }
    ~Started() {
        if (process_) CloseHandle(process_);
    }
    Started(const Started&) = delete;
    Started& operator=(const Started&) = delete;

    std::wstring folder() const { return text(0x38); }
    std::wstring line() const { return text(0x70); }
    std::wstring file() const {
        std::wstring out(32768, L'\0');
        DWORD n = static_cast<DWORD>(out.size());
        if (!process_ || !QueryFullProcessImageNameW(process_, 0, &out[0], &n)) n = 0;
        out.resize(n);
        return out;
    }

private:
    bool read(const char* at, void* to, size_t size) const {
        SIZE_T got = 0;
        return ReadProcessMemory(process_, at, to, size, &got) && got == size;
    }
    std::wstring text(size_t offset) const {
        struct {
            USHORT bytes, room;
            ULONG unused;
            const char* at;
        } s{};
        if (!parameters_ || !read(parameters_ + offset, &s, sizeof(s)) || !s.at || s.bytes < 2) return {};
        std::wstring out(s.bytes / 2, L'\0');
        return read(s.at, &out[0], out.size() * 2) ? out : std::wstring();
    }

    HANDLE process_;
    const char* parameters_ = nullptr;
};

ULONGLONG born(DWORD id) {
    ULARGE_INTEGER out{};
    if (const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id)) {
        FILETIME made{}, ignored{};
        if (GetProcessTimes(p, &made, &ignored, &ignored, &ignored)) {
            out.LowPart = made.dwLowDateTime;
            out.HighPart = made.dwHighDateTime;
        }
        CloseHandle(p);
    }
    return out.QuadPart;
}

// The me3.exe that this game comes from: its parent is me3-launcher.exe, whose parent it is. 0: none.
DWORD me3_process() {
    std::vector<PROCESSENTRY32W> all;
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof(e);
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e)) all.push_back(e);
    CloseHandle(snap);
    DWORD id = GetCurrentProcessId();
    for (int up = 0; up < 4; ++up) {
        DWORD parent = 0;
        for (const auto& p : all) {
            if (p.th32ProcessID == id) parent = p.th32ParentProcessID;
        }
        // (An id is used again once its process has ended: a parent younger than its child is another process.)
        if (!parent || born(parent) > born(id)) return 0;
        for (const auto& p : all) {
            if (p.th32ProcessID == parent && _wcsicmp(p.szExeFile, L"me3.exe") == 0) return parent;
        }
        id = parent;
    }
    return 0;
}

// Takes out of the environment what this loader has put there for itself: the next start is not its own.
void forget_loader() {
    std::vector<std::wstring> names;
    wchar_t* const all = GetEnvironmentStringsW();
    if (!all) return;
    for (const wchar_t* e = all; *e; e += wcslen(e) + 1) {
        const wchar_t* const end = wcschr(e + 1, L'=');
        if (end && (_wcsnicmp(e, L"ME3_", 4) == 0 || _wcsnicmp(e, L"MODENGINE_", 10) == 0)) names.emplace_back(e, end);
    }
    FreeEnvironmentStringsW(all);
    for (const std::wstring& n : names) SetEnvironmentVariableW(n.c_str(), nullptr);
}

}  // namespace

bool hand_over(const std::wstring& our_dll, const std::wstring& game, std::wstring* why) {
    Handed h;
    h.process = GetCurrentProcessId();
    h.by = kOther;
    if (GetModuleHandleW(L"me3_mod_host.dll")) {
        h.by = kMe3;
        if (const DWORD id = me3_process()) {
            const Started me3(id);
            h.loader = me3.file();
            h.line = me3.line();
            h.folder = me3.folder();
        }
    } else if (GetModuleHandleW(L"modengine2.dll")) {
        h.by = kEngine2;
        h.loader = module_path(L"modengine2.dll");
        h.config = variable(L"MODENGINE_CONFIG");
    }
    const std::wstring by = std::wstring(PRODUCT_NAME_W) + L" was loaded by " + h.by + L". ";
    if (!variable(kHandedOn).empty()) {
        *why = by + L"Its own start program has started the game already, and the game was started once more without it.";
        return false;
    }
    std::wstring launcher;
    const std::wstring ours = above(our_dll);
    for (const std::wstring& folder : {above(ours), ours, above(game)}) {
        launcher = folder + L"\\" PRODUCT_EXE_W;
        if (is_file(launcher)) break;
        launcher.clear();
    }
    if (launcher.empty()) {
        *why = by + L"It starts the game with its own start program then, " PRODUCT_EXE_W L", which was found neither beside the " PRODUCT_FOLDER_W
                    L" folder nor beside eldenring.exe.\n\nUnpack the whole download into the game's Game folder.";
        return false;
    }
    forget_loader();
    SetEnvironmentVariableW(launch::kLauncherVariable, nullptr);
    SetEnvironmentVariableW(kProcess, std::to_wstring(h.process).c_str());
    SetEnvironmentVariableW(kBy, h.by.c_str());
    SetEnvironmentVariableW(kLoader, h.loader.c_str());
    SetEnvironmentVariableW(kLine, h.line.c_str());
    SetEnvironmentVariableW(kFolder, h.folder.c_str());
    SetEnvironmentVariableW(kConfig, h.config.c_str());
    std::wstring command = L"\"" + launcher + L"\" --game \"" + game + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(launcher.c_str(), &command[0], nullptr, nullptr, FALSE, 0, nullptr, above(launcher).c_str(), &si, &pi)) {
        *why = by + L"It starts the game with its own start program then, " + launcher + L", and Windows could not start that (error " +
               std::to_wstring(GetLastError()) + L").";
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

Handed take() {
    Handed h;
    h.process = wcstoul(variable(kProcess).c_str(), nullptr, 10);
    h.by = variable(kBy);
    h.loader = variable(kLoader);
    h.line = variable(kLine);
    h.folder = variable(kFolder);
    h.config = variable(kConfig);
    for (const wchar_t* name : {kProcess, kBy, kLoader, kLine, kFolder, kConfig}) SetEnvironmentVariableW(name, nullptr);
    // (A launcher that is started by hand later, out of the same window, begins anew.)
    SetEnvironmentVariableW(kHandedOn, h.process ? L"1" : nullptr);
    return h;
}

}  // namespace handover
