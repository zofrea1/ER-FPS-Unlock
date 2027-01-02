// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
//
// Elden Ring: the in-game settings page's host (the page itself is fps-unlock/src/common/settingspage.cpp, shared with the
// other editions; the picture is drawn by overlay.cpp before the game's present), and the remote control's commands for the
// screen and the input (diagnostics builds; those that touch the game's state are coop/testcmd.cpp's). The twin of
// src/ds3/settingsmenu.cpp; the interface (fps-unlock/src/dsr/settingsmenu.h) is unchanged. The page holds only what a
// bundled mod adds (Prepare to Co-op's Co-op page).
//
//   * the controller: the game reads it with XInputGetState from XINPUT1_4.dll (imported by ordinal 2); that import is
//     wrapped: the page sees the buttons, the game sees none while the page is open, and the remote control's `pad`
//     and `stick` put theirs in on slot 0;
//   * the keyboard: the page reads the keys itself (GetAsyncKeyState) while the game's window is in front. The game
//     sees no key and no mouse movement while the page is open: its two DirectInput devices (DLUID's KeyboardDevice and
//     MouseDevice) read into a buffer of their own by a method of their class, whose place in the two method tables is
//     taken here; its user32 reads (GetKeyboardState, GetKeyState: its imports, for the menus' mouse and typed text) are
//     wrapped. There is no proxy DLL in this edition. A co-op view's own keys (DsrInputMask) are hidden the same way.
//   * the page opens with SettingsMenuKey (F1) anywhere, and with Y on a controller in the pause menu while the menu
//     itself has the controls and the cursor is on its commands, as on the other editions. A line at the bottom of the
//     screen says so there, for the device used last.
#include "settingsmenu.h"

#include "addr.h"
#include "core/hook.h"
#include "extension.h"
#include "fpsu_buildcfg.h"
#include "log.h"
#include "overlay.h"
#include "playerinput.h"
#include "remote.h"
#include "settings.h"

#include <windows.h>

#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

namespace {

std::wstring g_dir;  // the DLL's folder, with its trailing backslash

// ---------------------------------------------------------------- the game's imports
// The game's import of `function` (or of ordinal `ordinal` when the import has no name) from a DLL whose name starts
// with `dll` (any letter case) is pointed at `hook`; `original` receives what it held. False when there is none.
bool hook_import(const char* dll, const char* function, WORD ordinal, void* hook, void** original) {
    auto* base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return false;
    const size_t dll_len = std::strlen(dll);
    for (auto* d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); d->Name; ++d) {
        if (_strnicmp(reinterpret_cast<const char*>(base + d->Name), dll, dll_len) != 0 || !d->OriginalFirstThunk) continue;
        auto* names = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->OriginalFirstThunk);
        auto* iat = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++iat) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) {
                if (!ordinal || IMAGE_ORDINAL(names->u1.Ordinal) != ordinal) continue;
            } else {
                const auto* by_name = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
                if (std::strcmp(reinterpret_cast<const char*>(by_name->Name), function) != 0) continue;
            }
            auto** slot = reinterpret_cast<void**>(&iat->u1.Function);
            uintptr_t old = 0;
            if (!core::swap_pointer_abs(reinterpret_cast<uintptr_t>(slot), reinterpret_cast<uintptr_t>(*slot), hook, &old)) return false;
            *original = reinterpret_cast<void*>(old);
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------- tests: the remote control's keys
// Diagnostics. `key` holds keys down for a time: by DirectInput's code for the game, by Windows' for the page and the menus.
// TestOnlyOurInput (settings.h): what the devices say is left out, so these, `pad` and `stick` are all there is.
bool g_only_ours = false;
std::atomic<uint64_t> g_test_dik[4] = {}, g_test_vk[4] = {};
std::atomic<uint64_t> g_test_until{0};

bool only_ours() { return FPSU_DIAGNOSTICS && g_only_ours; }
bool test_keys() { return FPSU_DIAGNOSTICS && GetTickCount64() < g_test_until.load(std::memory_order_acquire); }
bool test_bit(const std::atomic<uint64_t> (&set)[4], int n) {
    return n >= 0 && n < 256 && (set[n >> 6].load(std::memory_order_relaxed) >> (n & 63) & 1);
}

// A key's name, any letter case: a letter, a digit, F1 to F12 or one of these. By its place on the keyboard (DirectInput's
// code, 80h and up for the grey keys), as the game's own table of keys has it. -1: unknown.
int dik_of(const std::string& name) {
    static const struct {
        const char* name;
        int dik;
    } kNames[] = {{"ESC", 0x01}, {"MINUS", 0x0C}, {"EQUALS", 0x0D}, {"BACK", 0x0E}, {"TAB", 0x0F}, {"ENTER", 0x1C}, {"CTRL", 0x1D},
                  {"SHIFT", 0x2A}, {"ALT", 0x38}, {"SPACE", 0x39}, {"CAPS", 0x3A}, {"F11", 0x57}, {"F12", 0x58}, {"HOME", 0xC7},
                  {"UP", 0xC8}, {"PGUP", 0xC9}, {"LEFT", 0xCB}, {"RIGHT", 0xCD}, {"END", 0xCF}, {"DOWN", 0xD0}, {"PGDN", 0xD1},
                  {"INSERT", 0xD2}, {"DELETE", 0xD3}};
    std::string up = name;
    for (char& c : up) c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
    if (up.size() == 1) {
        static const char* const kRows[] = {"1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"};
        static const int kFirst[] = {0x02, 0x10, 0x1E, 0x2C};
        for (int r = 0; r < 4; ++r) {
            if (const char* at = up[0] ? std::strchr(kRows[r], up[0]) : nullptr) return kFirst[r] + static_cast<int>(at - kRows[r]);
        }
        return -1;
    }
    for (const auto& n : kNames) {
        if (up == n.name) return n.dik;
    }
    int f = 0;
    return std::sscanf(up.c_str(), "F%d", &f) == 1 && f >= 1 && f <= 10 && up == "F" + std::to_string(f) ? 0x3B + f - 1 : -1;
}

// NAME+NAME.. for `ms`; the unknown name in `wrong`.
bool hold_keys(const std::string& list, int ms, std::string* wrong) {
    uint64_t dik[4] = {}, vk[4] = {};
    for (size_t at = 0; at <= list.size();) {
        const size_t end = (std::min)(list.find('+', at), list.size());
        const std::string one = list.substr(at, end - at);
        const int code = dik_of(one);
        if (code < 0) {
            *wrong = one;
            return false;
        }
        const auto set = [](uint64_t (&bits)[4], UINT n) {
            if (n > 0 && n < 256) bits[n >> 6] |= 1ull << (n & 63);
        };
        set(dik, static_cast<UINT>(code));
        const UINT v = MapVirtualKeyW(code & 0x80 ? 0xE000u | (code & 0x7Fu) : static_cast<UINT>(code), MAPVK_VSC_TO_VK_EX);
        set(vk, v);
        if (v == VK_LSHIFT) set(vk, VK_SHIFT);
        if (v == VK_LCONTROL) set(vk, VK_CONTROL);
        if (v == VK_LMENU) set(vk, VK_MENU);
        at = end + 1;
    }
    g_test_until.store(0, std::memory_order_release);
    for (int i = 0; i < 4; ++i) {
        g_test_dik[i].store(dik[i], std::memory_order_relaxed);
        g_test_vk[i].store(vk[i], std::memory_order_relaxed);
    }
    g_test_until.store(GetTickCount64() + static_cast<ULONGLONG>((std::max)(ms, 0)), std::memory_order_release);
    return true;
}

// ---------------------------------------------------------------- the controller
using XInputGetStateFn = DWORD(WINAPI*)(DWORD, void*);
XInputGetStateFn g_xinput_get_state = nullptr;
volatile LONG g_pad_buttons[4] = {};
volatile LONG g_pad_stick[4] = {};  // lx in the low 16 bits, ly in the high 16
volatile LONG g_blank = 0;          // the page has the controls
// Diagnostics (the remote control's `stick` and `pad`): pad 0 reads these instead until g_inject_until (a tick count),
// also with no controller connected; from the first one on, pad 0 stays connected (neutral between presses).
volatile LONG g_inject_buttons = 0;
volatile LONG g_inject_stick = 0;     // as g_pad_stick
volatile LONG g_inject_right = 0;     // the right stick (rx low, ry high)
volatile LONG g_inject_triggers = 0;  // left trigger in the low byte, right in the next
volatile LONG64 g_inject_until = 0;
DWORD g_inject_packet = 0;

// Diagnostics (the remote control's `pads`): how often the game has asked for each pad, and Steam's last answer.
volatile LONG g_pad_calls[4] = {};
volatile LONG g_pad_result[4] = {-1, -1, -1, -1};

DWORD WINAPI hk_xinput_get_state(DWORD index, void* state) {
    DWORD result = g_xinput_get_state(index, state);
    if (index < 4) {
        InterlockedIncrement(&g_pad_calls[index]);
        InterlockedExchange(&g_pad_result[index], static_cast<LONG>(result));
    }
    const LONG64 inject_until = InterlockedCompareExchange64(&g_inject_until, 0, 0);
    if (FPSU_DIAGNOSTICS && index == 0 && state && inject_until != 0 &&
        (result != 0 || only_ours() || static_cast<LONG64>(GetTickCount64()) < inject_until)) {
        const bool now = static_cast<LONG64>(GetTickCount64()) < inject_until;
        auto* b = static_cast<uint8_t*>(state);
        std::memset(b, 0, 16);
        const DWORD packet = ++g_inject_packet;
        const WORD buttons = now ? static_cast<WORD>(g_inject_buttons) : 0;
        const LONG st = now ? g_inject_stick : 0;
        const LONG rs = now ? g_inject_right : 0;
        const LONG tr = now ? g_inject_triggers : 0;
        const int16_t lx = static_cast<int16_t>(st & 0xFFFF), ly = static_cast<int16_t>((st >> 16) & 0xFFFF);
        const int16_t rx = static_cast<int16_t>(rs & 0xFFFF), ry = static_cast<int16_t>((rs >> 16) & 0xFFFF);
        std::memcpy(b, &packet, 4);
        std::memcpy(b + 4, &buttons, 2);
        b[6] = static_cast<uint8_t>(tr & 0xFF);
        b[7] = static_cast<uint8_t>((tr >> 8) & 0xFF);
        std::memcpy(b + 8, &lx, 2);
        std::memcpy(b + 10, &ly, 2);
        std::memcpy(b + 12, &rx, 2);
        std::memcpy(b + 14, &ry, 2);
        result = 0;
    } else if (only_ours() && result == 0 && state) {
        std::memset(static_cast<uint8_t*>(state) + 4, 0, 12);
    }
    if (index < 4) {
        if (result != 0 || !state) {
            InterlockedExchange(&g_pad_buttons[index], 0);
            InterlockedExchange(&g_pad_stick[index], 0);
        } else {
            // XINPUT_STATE: packet (4), buttons (2), triggers (2), lx, ly, rx, ry.
            auto* b = static_cast<uint8_t*>(state);
            WORD buttons = 0;
            int16_t lx = 0, ly = 0;
            std::memcpy(&buttons, b + 4, 2);
            std::memcpy(&lx, b + 8, 2);
            std::memcpy(&ly, b + 10, 2);
            InterlockedExchange(&g_pad_buttons[index], buttons);
            InterlockedExchange(&g_pad_stick[index],
                                static_cast<LONG>((static_cast<uint32_t>(static_cast<uint16_t>(ly)) << 16) |
                                                  static_cast<uint16_t>(lx)));
            if (g_blank) std::memset(b + 4, 0, 12);
        }
    }
    // The bundled mod's view (extension.h): its buttons hidden from the game, on every slot.
    if (result == 0 && state) {
        if (const DsrInputMask* mask = dsr_input_mask()) {
            auto* b = static_cast<uint8_t*>(state);
            WORD buttons = 0;
            std::memcpy(&buttons, b + 4, 2);
            buttons = static_cast<WORD>(buttons & ~mask->xinput_buttons);
            std::memcpy(b + 4, &buttons, 2);
        }
    }
    return result;
}

bool hook_xinput() {
    if (g_xinput_get_state) return true;
    void* original = nullptr;
    if (!hook_import("xinput", "XInputGetState", 2, reinterpret_cast<void*>(&hk_xinput_get_state), &original)) {
        return false;
    }
    g_xinput_get_state = reinterpret_cast<XInputGetStateFn>(original);
    return true;
}

// ---------------------------------------------------------------- the keyboard and the window
HWND g_game_window = nullptr;

BOOL CALLBACK find_window(HWND h, LPARAM) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid == GetCurrentProcessId() && IsWindowVisible(h) && !GetWindow(h, GW_OWNER)) {
        g_game_window = h;
        return FALSE;
    }
    return TRUE;
}

HWND game_window() {
    if (!g_game_window || !IsWindow(g_game_window)) {
        g_game_window = nullptr;
        EnumWindows(&find_window, 0);
    }
    return g_game_window;
}

bool game_window_focused() {
    DWORD pid = 0;
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

bool key(int vk) {
    if (test_keys() && test_bit(g_test_vk, vk)) return true;
    return !only_ours() && (GetAsyncKeyState(vk) & 0x8000) != 0;
}

// The game's menus also ask user32 (GetKeyboardState and GetKeyState are among its imports, GetAsyncKeyState is not):
// called through those imports, they see no key while the page has the controls, and never a co-op view's keys. The
// page's own reads (key(), above) are this DLL's calls and do not pass here.
using GetKeyboardStateFn = BOOL(WINAPI*)(PBYTE);
using KeyStateFn = SHORT(WINAPI*)(int);
GetKeyboardStateFn g_get_keyboard_state = nullptr;
KeyStateFn g_get_key_state = nullptr;

BOOL WINAPI hk_get_keyboard_state(PBYTE keys) {
    // The import is swapped a moment before the pointer is kept: until then Windows' own is called.
    const BOOL ok = g_get_keyboard_state ? g_get_keyboard_state(keys) : GetKeyboardState(keys);
    if (ok && keys && (g_blank || only_ours())) std::memset(keys, 0, 256);
    if (ok && keys && !g_blank && test_keys()) {
        for (int k = 0; k < 256; ++k) {
            if (test_bit(g_test_vk, k)) keys[k] = 0x80;
        }
    }
    if (ok && keys) {
        if (const DsrInputMask* mask = dsr_input_mask()) {
            for (int k = 0; k < 256; ++k) {
                if (mask->has_vk(k)) keys[k] = 0;
            }
        }
    }
    return ok;
}

SHORT WINAPI hk_get_key_state(int vk) {
    const SHORT state = g_get_key_state ? g_get_key_state(vk) : GetKeyState(vk);
    // The toggle bit (Caps Lock and the like) is the keyboard's own state and stays; the "down" bit goes.
    if (g_blank) return static_cast<SHORT>(state & 1);
    if (test_keys() && test_bit(g_test_vk, vk)) return static_cast<SHORT>(0x8000 | (state & 1));
    if (only_ours()) return static_cast<SHORT>(state & 1);
    const DsrInputMask* mask = dsr_input_mask();
    return mask && mask->has_vk(vk) ? static_cast<SHORT>(state & 1) : state;
}

// The game's DirectInput devices. Method 37 of either: GetDeviceState into the device object, false when the device was
// lost. The game's own read runs first; what it brought is then cleared, or a co-op view's keys are.
constexpr size_t kDeviceRead = 37;
constexpr size_t kDeviceState = 0x7E8;  // the keyboard's 256 bytes by DirectInput key code; the mouse's DIMOUSESTATE2
constexpr size_t kKeyboardBytes = 0x100, kMouseBytes = 0x14;
constexpr size_t kMouseMoved = 0x800;  // the mouse's movement again, as three floats
using DeviceReadFn = bool (*)(uint8_t* device);
DeviceReadFn g_keyboard_read = nullptr;
DeviceReadFn g_mouse_read = nullptr;
volatile LONG g_keyboard_reads = 0;
volatile LONG g_mouse_reads = 0;

bool hk_keyboard_read(uint8_t* device) {
    bool ok = g_keyboard_read(device);
    InterlockedIncrement(&g_keyboard_reads);
    uint8_t* const keys = device + kDeviceState;
    if (only_ours()) std::memset(keys, 0, kKeyboardBytes);
    if (!g_blank && test_keys()) {
        if (!ok) std::memset(keys, 0, kKeyboardBytes);
        for (int k = 0; k < static_cast<int>(kKeyboardBytes); ++k) {
            if (test_bit(g_test_dik, k)) keys[k] = 0x80;
        }
        ok = true;
    }
    if (g_blank) {
        std::memset(keys, 0, kKeyboardBytes);
    } else if (const DsrInputMask* mask = dsr_input_mask()) {
        for (int k = 0; k < static_cast<int>(kKeyboardBytes); ++k) {
            if (mask->has_dik(k)) keys[k] = 0;
        }
    }
    return ok;
}

bool hk_mouse_read(uint8_t* device) {
    const bool ok = g_mouse_read(device);
    InterlockedIncrement(&g_mouse_reads);
    if (g_blank || only_ours()) {
        std::memset(device + kDeviceState, 0, kMouseBytes);
        std::memset(device + kMouseMoved, 0, 3 * sizeof(float));
    }
    return ok;
}

// TestOnlyOurInput: the menus ask Windows where the mouse is. It stays where it was at the first question.
BOOL WINAPI hk_get_cursor_pos(LPPOINT at) {
    static const POINT first = [] {
        POINT p{};
        GetCursorPos(&p);
        return p;
    }();
    if (!at) return FALSE;
    *at = first;
    return TRUE;
}

#if FPSU_DIAGNOSTICS
// TestOnlyOurInput: the menus take nothing while the game's window is not in front, and their question alone is answered
// with yes, so that a test needs neither the screen nor somebody's keyboard. The nine other places that ask hear the
// truth: one of them would hold the user's mouse inside the window.
bool (*g_window_in_front)(uintptr_t) = nullptr;
bool hk_window_in_front(uintptr_t window) {
    const bool front = g_window_in_front && g_window_in_front(window);  // (null while the hook is going in)
    return front || reinterpret_cast<uintptr_t>(_ReturnAddress()) == core::va(addr::kMenusAskFront);
}
#endif

// How many of the four reads (two of user32, two devices) are wrapped (each only once).
int hook_keyboard() {
    void* original = nullptr;
    if (!g_get_keyboard_state &&
        hook_import("user32", "GetKeyboardState", 0, reinterpret_cast<void*>(&hk_get_keyboard_state), &original)) {
        g_get_keyboard_state = reinterpret_cast<GetKeyboardStateFn>(original);
    }
    if (!g_get_key_state &&
        hook_import("user32", "GetKeyState", 0, reinterpret_cast<void*>(&hk_get_key_state), &original)) {
        g_get_key_state = reinterpret_cast<KeyStateFn>(original);
    }
    if (!g_keyboard_read && addr::kKeyboardRead) {
        g_keyboard_read = reinterpret_cast<DeviceReadFn>(core::va(addr::kKeyboardRead));
        if (!core::swap_pointer(addr::kKeyboardVtable + kDeviceRead * 8, addr::kKeyboardRead,
                                reinterpret_cast<const void*>(&hk_keyboard_read))) {
            g_keyboard_read = nullptr;
        }
    }
    if (!g_mouse_read && addr::kMouseRead) {
        g_mouse_read = reinterpret_cast<DeviceReadFn>(core::va(addr::kMouseRead));
        if (!core::swap_pointer(addr::kMouseVtable + kDeviceRead * 8, addr::kMouseRead,
                                reinterpret_cast<const void*>(&hk_mouse_read))) {
            g_mouse_read = nullptr;
        }
    }
    return (g_get_keyboard_state ? 1 : 0) + (g_get_key_state ? 1 : 0) + (g_keyboard_read ? 1 : 0) + (g_mouse_read ? 1 : 0);
}

void blank(bool b) { InterlockedExchange(&g_blank, b ? 1 : 0); }

// ---------------------------------------------------------------- the pause menu
// CS::MainTopDialog: the pause menu, a list of commands (Equipment .. System) beside the pouch and the gestures. Its slot 2
// is the window's own frame (window, seconds in xmm1, a byte in r8: this window gets the player's input). Equipment and the
// others are windows of their own, opened as the pause menu's job. It has the controls when all of these hold (map-ui.md 6):
//   +0x1E8 the window's result, 0 or 1 while it is up
//   +0x10, +0x40 no job of its own runs: no page or question opened from it
//   vtable slot 10: false, no window of its own lies over it
//   +0x3B0 it has not been told to close
// In the pouch and the gestures the game has buttons of its own beside A and B ("Switch" and "Remove"): Y is the game's
// there, and does not open the page. Which of the three the cursor is in is what the window's own methods ask: kListCursor
// (the cursor's number, of the list at +0xA38) and kListCell (its place; the second number).
constexpr size_t kWindowJob = 0x10, kWindowJob2 = 0x40, kWindowResult = 0x1E8, kWindowClosing = 0x3B0, kWindowList = 0xA38;
constexpr size_t kFrameSlot = 2, kCoveredSlot = 10;

using StartMenuFrameFn = void (*)(uint8_t* window, float seconds, const uint8_t* input);
using ListCursorFn = int32_t* (*)(void* list, int32_t* out);
using ListCellFn = int32_t* (*)(void* list, int32_t out[2], int32_t index);
using CoveredFn = bool (*)(void* window);
StartMenuFrameFn g_start_menu_frame = nullptr;
ListCursorFn g_list_cursor = nullptr;
ListCellFn g_list_cell = nullptr;

enum StartMenu : int { kNotOurs = 0, kCommands = 1, kPouch = 2 };  // whose the controls are, and where the cursor is
std::atomic<int> g_start_menu{kNotOurs};
std::atomic<ULONGLONG> g_start_menu_ran{0};  // the last time the window had its frame (a tick count)
std::atomic<bool> g_start_menu_watch{false};  // diagnostics: `startmenu 1`

// The game's thread, once a frame while the pause menu is there. The window is only read, before its own frame.
void hk_start_menu_frame(uint8_t* window, float seconds, const uint8_t* input) {
    uint64_t job = 0, job2 = 0;
    uint32_t result = 0;
    std::memcpy(&job, window + kWindowJob, 8);
    std::memcpy(&job2, window + kWindowJob2, 8);
    std::memcpy(&result, window + kWindowResult, 4);
    const auto* const vtable = *reinterpret_cast<const CoveredFn* const*>(window);
    int state = kNotOurs;
    bool covered = false;
    int32_t cell[2] = {-1, -1};
    if (*input && result <= 1 && !job && !job2 && !window[kWindowClosing]) {
        covered = vtable[kCoveredSlot](window);
        if (!covered) {
            int32_t cursor = 0;
            g_list_cell(window + kWindowList, cell, *g_list_cursor(window + kWindowList, &cursor));
            state = cell[1] == 0 ? kCommands : kPouch;
        }
    }
    if (FPSU_DIAGNOSTICS && g_start_menu_watch.load(std::memory_order_relaxed)) {
        static char last[160] = "";
        char line[160];
        std::snprintf(line, sizeof(line), "%s, cell %d in part %d; input %u result %u job %d/%d covered %d closing %u",
                      state == kCommands ? "commands" : state == kPouch ? "pouch or gestures" : "not the menu's", cell[0],
                      cell[1], *input, result, job != 0, job2 != 0, covered, window[kWindowClosing]);
        if (std::strcmp(line, last) != 0) {
            std::memcpy(last, line, sizeof(last));
            LOG_INFO("[diag] pause menu: %s", line);
        }
    }
    g_start_menu.store(state, std::memory_order_relaxed);
    g_start_menu_ran.store(GetTickCount64(), std::memory_order_release);
    g_start_menu_frame(window, seconds, input);
}

bool hook_start_menu() {
    if (g_start_menu_frame) return true;
    if (!addr::matches(addr::kListCursor) || !addr::matches(addr::kListCell)) return false;
    g_list_cursor = reinterpret_cast<ListCursorFn>(core::va(addr::kListCursor));
    g_list_cell = reinterpret_cast<ListCellFn>(core::va(addr::kListCell));
    g_start_menu_frame = reinterpret_cast<StartMenuFrameFn>(core::va(addr::kPauseMenuFrame));
    if (core::swap_pointer(addr::kPauseMenuVtable + kFrameSlot * 8, addr::kPauseMenuFrame,
                           reinterpret_cast<const void*>(&hk_start_menu_frame))) {
        return true;
    }
    g_start_menu_frame = nullptr;
    return false;
}

// ---------------------------------------------------------------- the title screen
// CS::TitleTopDialog: the title screen. "PRESS ANY BUTTON" is its own; the menu after it (Continue, Load Game ..) is a window
// over it, a plain CS::CommandSelectDialog: the first of the windows the title shows (+0x50; how many, +0x98). That one has the
// controls under the pause menu's conditions: while Load Game, System or a question is up it has a job of its own, and a game
// that starts is one too. As in the Dark Souls editions the line stands there and Y opens the page (the user, 2027-01-01).
// Not at "PRESS ANY BUTTON", where Y is one of the buttons; the key opens the page there as everywhere.
constexpr size_t kWindowShows = 0x50, kWindowShown = 0x98;
StartMenuFrameFn g_title_frame = nullptr;
std::atomic<ULONGLONG> g_title_menu_ran{0};  // the last time the title's menu had the controls (a tick count)

// The game's thread, once a frame while the title screen is there. Both windows are only read.
void hk_title_frame(uint8_t* window, float seconds, const uint8_t* input) {
    uint64_t shown = 0, job = 1, job2 = 1;
    uint8_t* menu = nullptr;
    uint32_t result = 2;
    std::memcpy(&shown, window + kWindowShown, 8);
    std::memcpy(&menu, window + kWindowShows, 8);
    if (*input && shown == 1 && menu && *reinterpret_cast<const uintptr_t*>(menu) == core::va(addr::kCommandListVtable)) {
        std::memcpy(&job, menu + kWindowJob, 8);
        std::memcpy(&job2, menu + kWindowJob2, 8);
        std::memcpy(&result, menu + kWindowResult, 4);
        if (!job && !job2 && result <= 1 && !menu[kWindowClosing] && !(*reinterpret_cast<const CoveredFn* const*>(menu))[kCoveredSlot](menu)) {
            g_title_menu_ran.store(GetTickCount64(), std::memory_order_release);
        }
    }
    g_title_frame(window, seconds, input);
}

bool hook_title() {
    if (g_title_frame) return true;
    g_title_frame = reinterpret_cast<StartMenuFrameFn>(core::va(addr::kTitleFrame));
    if (core::swap_pointer(addr::kTitleVtable + kFrameSlot * 8, addr::kTitleFrame, reinterpret_cast<const void*>(&hk_title_frame))) return true;
    g_title_frame = nullptr;
    return false;
}

// Whether the controller was used last, for the line's words. Asked only while the pause menu is there: it was opened
// by the controller when one of its buttons was down within the last second, and from then on each press says.
bool g_pad_last = false;
bool g_start_menu_was = false;
ULONGLONG g_pad_used = 0;

bool any_key() {
    for (int vk = VK_LBUTTON; vk < 0xFF; ++vk) {
        if (vk >= 0xC3 && vk <= 0xDA) continue;  // Windows' own names for a controller's buttons (VK_GAMEPAD_...)
        if (key(vk)) return true;
    }
    return false;
}

void follow_device(const SettingsPageInput& in, bool start_menu, ULONGLONG now) {
    const bool pad = in.pad != 0 || std::abs(in.lx) > 16000 || std::abs(in.ly) > 16000;
    if (pad) g_pad_used = now;
    if (start_menu && !g_start_menu_was) {
        g_pad_last = g_pad_used && now - g_pad_used < 1000;
    } else if (start_menu && pad) {
        g_pad_last = true;
    } else if (start_menu && in.keyboard && any_key()) {
        g_pad_last = false;
    }
    g_start_menu_was = start_menu;
}

// The line for one device. The page's own line names both, as the DS1 editions show it ("Y: Co-op settings   (keyboard:
// F1)"): for the controller without what is in brackets, for the keyboard with its key in Y's place ("F1: Co-op
// settings"). Every translation begins with Y and keeps the brackets after three spaces. Empty: nothing to say (no
// key from F1 to F12 is set).
std::wstring hint_line(bool pad) {
    const std::wstring both = settingspage_hint_line();
    const int vk = settingspage_key();
    const bool has_key = vk >= VK_F1 && vk <= VK_F12;
    const std::wstring words = has_key ? both.substr(0, both.rfind(L"   (")) : both;
    if (pad) return words;
    if (!has_key) return std::wstring();
    if (words.empty() || words[0] != L'Y') return both;  // a translation of the player's own
    return L"F" + std::to_wstring(vk - VK_F1 + 1) + words.substr(1);
}

// ---------------------------------------------------------------- diagnostics: the remote control's commands
volatile LONG g_open_request = 0;  // 1 close, 2 open
std::mutex g_shots_lock;
std::string g_shots_name;
int g_shots_left = 0, g_shots_index = 0, g_shots_ms = 0;
ULONGLONG g_shots_next = 0;

bool safe_read(uintptr_t at, uint64_t* out) {
    __try {
        *out = *reinterpret_cast<const uint64_t*>(at);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Read-only commands and input: nothing here writes to the game.
//   shot NAME            the next frame as NAME.bmp in the PrepareToCoop folder ("shot NAME.bmp: saved" once written)
//   shots NAME N MS      N of them, MS ms apart (NAME_00.bmp ...)
//   open 0|1             the settings page
//   rate                 presents a second
//   window               the game window's handle, client size and whether it is in front
//   image                the game's image base and size
//   peek ADDR [N]        N qwords (1..64) at ADDR (hex); an ADDR below the image's size is an offset in the game
//   startmenu 0|1        the pause menu's state in the log at each change (whose the controls are, where the cursor is)
//   key NAME[+NAME] MS   keys of the keyboard held down (dik_of has the names)
//   pad BUTTONS MS, stick LX LY MS, stick LX LY RX RY MS, pad BUTTONS MS LT RT    (remote.cpp has the last two)
bool command(const std::string& cmd) {
    char name[64] = {};
    int n = 0, every = 0;
    float fx = 0, fy = 0;
    if (std::sscanf(cmd.c_str(), "shots %63s %d %d", name, &n, &every) == 3) {
        std::lock_guard<std::mutex> lock(g_shots_lock);
        g_shots_name = name;
        g_shots_left = n < 0 ? 0 : (n > 100 ? 100 : n);
        g_shots_index = 0;
        g_shots_ms = every < 0 ? 0 : every;
        g_shots_next = GetTickCount64();
        LOG_INFO("[cmd] shots %s: %d, %d ms apart", name, g_shots_left, g_shots_ms);
        return true;
    }
    if (cmd.rfind("shot ", 0) == 0) {
        const std::string file = cmd.substr(5);
        overlay_request_shot((g_dir + std::wstring(file.begin(), file.end()) + L".bmp").c_str());
        LOG_INFO("[cmd] shot %s: asked for", file.c_str());
        return true;
    }
    if (cmd == "open 1" || cmd == "open 0") {
        InterlockedExchange(&g_open_request, cmd == "open 1" ? 2 : 1);
        LOG_INFO("[cmd] %s", cmd.c_str());
        return true;
    }
    if (cmd == "startmenu 1" || cmd == "startmenu 0") {
        g_start_menu_watch = cmd == "startmenu 1";
        LOG_INFO("[cmd] %s: %s", cmd.c_str(), g_start_menu_frame ? "the pause menu is watched" : "the pause menu is NOT hooked");
        return true;
    }
    if (cmd == "rate") {
        LOG_INFO("[cmd] rate %.1f presents a second", overlay_present_rate());
        return true;
    }
    if (cmd == "window") {
        const HWND w = game_window();
        RECT r{};
        if (w) GetClientRect(w, &r);
        LOG_INFO("[cmd] window %p, client %ld x %ld, %s", static_cast<void*>(w), r.right, r.bottom,
                 game_window_focused() ? "in front" : "not in front");
        return true;
    }
    if (cmd == "image") {
        auto* base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
        auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
        LOG_INFO("[cmd] image %p, size %lX, time stamp %lX", static_cast<void*>(base), nt->OptionalHeader.SizeOfImage,
                 nt->FileHeader.TimeDateStamp);
        return true;
    }
    if (cmd.rfind("peek ", 0) == 0) {
        unsigned long long a = 0;
        int count = 1;
        std::sscanf(cmd.c_str(), "peek %llx %d", &a, &count);
        count = count < 1 ? 1 : (count > 64 ? 64 : count);
        auto* base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
        auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
        uintptr_t at = static_cast<uintptr_t>(a);
        if (at < nt->OptionalHeader.SizeOfImage) at += reinterpret_cast<uintptr_t>(base);
        for (int i = 0; i < count; i += 4) {
            char line[160];
            int len = std::snprintf(line, sizeof(line), "[cmd] peek %llX:", static_cast<unsigned long long>(at + i * 8ull));
            for (int k = i; k < count && k < i + 4; ++k) {
                uint64_t v = 0;
                if (safe_read(at + k * 8ull, &v)) {
                    len += std::snprintf(line + len, sizeof(line) - len, " %016llX", static_cast<unsigned long long>(v));
                } else {
                    len += std::snprintf(line + len, sizeof(line) - len, " ????????????????");
                }
            }
            LOG_INFO("%s", line);
        }
        return true;
    }
    if (cmd == "pads") {
        // What the game's controller reads look like from here: calls and the system's last answer per pad (0 =
        // connected, 1167 = not), whether the page has the controls, and the window in front.
        LOG_INFO("[cmd] pads: game reads %ld/%ld/%ld/%ld, last answers %ld/%ld/%ld/%ld, page has the controls: %s, "
                 "window in front: %s, import %s; the game's own reads of the keyboard: %ld, of the mouse: %ld",
                 g_pad_calls[0], g_pad_calls[1], g_pad_calls[2], g_pad_calls[3], g_pad_result[0], g_pad_result[1],
                 g_pad_result[2], g_pad_result[3], g_blank ? "yes" : "no", game_window_focused() ? "yes" : "no",
                 g_xinput_get_state ? "hooked" : "NOT hooked", g_keyboard_reads, g_mouse_reads);
        return true;
    }
    if (std::sscanf(cmd.c_str(), "stick %f %f %d", &fx, &fy, &n) == 3) {
        auto axis = [](float v) { return static_cast<int>((v < -1.0f ? -1.0f : (v > 1.0f ? 1.0f : v)) * 32767.0f); };
        settingsmenu_inject(0, axis(fx), axis(fy), 0, 0, 0, 0, n);
        LOG_INFO("[cmd] stick %.2f %.2f for %d ms", fx, fy, n);
        return true;
    }
    if (std::sscanf(cmd.c_str(), "key %63s %d", name, &n) == 2) {
        std::string wrong;
        if (hold_keys(name, n, &wrong)) {
            LOG_INFO("[cmd] key %s for %d ms%s", name, n, g_keyboard_read ? "" : " (the game's keyboard is not hooked)");
        } else {
            LOG_INFO("[cmd] key: no key is called \"%s\"", wrong.c_str());
        }
        return true;
    }
    if (std::sscanf(cmd.c_str(), "pad %63s %d", name, &n) == 2) {
        settingsmenu_inject(settingsmenu_buttons(name), 0, 0, 0, 0, 0, 0, n);
        LOG_INFO("[cmd] pad %s for %d ms%s", name, n, g_xinput_get_state ? "" : " (the controller's import is not hooked)");
        return true;
    }
    return false;
}

// ---------------------------------------------------------------- every frame (the game's render thread)
void frame(int width, int height) {
    remote_present_frame();
    if (FPSU_DIAGNOSTICS) {
        if (const LONG open = InterlockedExchange(&g_open_request, 0)) settingspage_set_open(open == 2);
        std::lock_guard<std::mutex> lock(g_shots_lock);
        if (g_shots_left > 0 && GetTickCount64() >= g_shots_next) {
            char n[16];
            std::snprintf(n, sizeof(n), "_%02d", g_shots_index++);
            const std::string name = g_shots_name + n;
            overlay_request_shot((g_dir + std::wstring(name.begin(), name.end()) + L".bmp").c_str());
            --g_shots_left;
            g_shots_next = GetTickCount64() + static_cast<ULONGLONG>(g_shots_ms);
        }
    }
    SettingsPageInput in;
    for (int i = 0; i < 4; ++i) {
        in.pad = static_cast<uint16_t>(in.pad | static_cast<uint16_t>(g_pad_buttons[i]));
        const LONG st = g_pad_stick[i];
        const int x = static_cast<int16_t>(st & 0xFFFF), y = static_cast<int16_t>((st >> 16) & 0xFFFF);
        if (std::abs(x) > std::abs(in.lx)) in.lx = x;
        if (std::abs(y) > std::abs(in.ly)) in.ly = y;
    }
    in.keyboard = game_window_focused() || test_keys();
    in.key = key;
    // The window's frame stops with the start menu: 80 ms without one is "closed" (five frames at 60 FPS), as on
    // Remastered.
    const ULONGLONG ran = g_start_menu_ran.load(std::memory_order_acquire), now = GetTickCount64();
    const bool start_menu = ran && (now < ran || now - ran < 80);
    const int controls = start_menu ? g_start_menu.load(std::memory_order_relaxed) : kNotOurs;
    follow_device(in, start_menu, now);
    const ULONGLONG at_title = g_title_menu_ran.load(std::memory_order_acquire);
    const bool title_menu = at_title && (now < at_title || now - at_title < 80);
    in.pad_opens = controls == kCommands || title_menu;
    settingspage_frame(in);
    if (settingspage_is_open()) {
        const SettingsPageImage* img = settingspage_panel(width, height);
        if (img) overlay_draw(0, img, (width - img->w) / 2, (height - img->h) / 2);
    } else if (title_menu || (g_pad_last ? controls == kCommands : controls != kNotOurs)) {
        // (the title's line names both, as in the DS1 editions: nobody has pressed much yet)
        const std::wstring line = title_menu ? std::wstring(settingspage_hint_line()) : hint_line(g_pad_last);
        const SettingsPageImage* img = line.empty() ? nullptr : settingspage_hint(width, height, line.c_str());
        // (on the title at the very edge: a little higher stands the game's copyright line)
        if (img) overlay_draw(1, img, (width - img->w) / 2, height - img->h - (title_menu ? 0 : height / 54));
    }
}

}  // namespace

namespace player_input {
uint16_t pad_buttons() {
    if (g_blank || !(game_window_focused() || only_ours())) return 0;
    uint16_t all = 0;
    for (const volatile LONG& one : g_pad_buttons) all = static_cast<uint16_t>(all | static_cast<uint16_t>(one));
    return all;
}
bool key(int vk) { return !g_blank && (game_window_focused() || test_keys()) && ::key(vk); }
}  // namespace player_input

void settingsmenu_inject(unsigned short buttons, int lx, int ly, int rx, int ry, int lt, int rt, int ms) {
    auto axis = [](int v) { return static_cast<uint16_t>(static_cast<int16_t>(v < -32768 ? -32768 : (v > 32767 ? 32767 : v))); };
    auto trig = [](int v) { return static_cast<uint32_t>(v < 0 ? 0 : (v > 255 ? 255 : v)); };
    InterlockedExchange(&g_inject_buttons, buttons);
    InterlockedExchange(&g_inject_stick, static_cast<LONG>((static_cast<uint32_t>(axis(ly)) << 16) | axis(lx)));
    InterlockedExchange(&g_inject_right, static_cast<LONG>((static_cast<uint32_t>(axis(ry)) << 16) | axis(rx)));
    InterlockedExchange(&g_inject_triggers, static_cast<LONG>(trig(lt) | (trig(rt) << 8)));
    InterlockedExchange64(&g_inject_until, static_cast<LONG64>(GetTickCount64() + (ms > 0 ? ms : 0)));
}

unsigned short settingsmenu_buttons(const char* list) {
    static const struct {
        const char* name;
        WORD bit;
    } kButtons[] = {{"UP", 0x0001}, {"DOWN", 0x0002}, {"LEFT", 0x0004}, {"RIGHT", 0x0008}, {"START", 0x0010},
                    {"BACK", 0x0020}, {"LS", 0x0040}, {"RS", 0x0080}, {"LB", 0x0100}, {"RB", 0x0200},
                    {"A", 0x1000}, {"B", 0x2000}, {"X", 0x4000}, {"Y", 0x8000}};
    WORD bits = 0;
    std::string all(list);
    size_t at = 0;
    while (at <= all.size()) {
        size_t end = all.find('+', at);
        if (end == std::string::npos) end = all.size();
        const std::string one = all.substr(at, end - at);
        for (const auto& b : kButtons) {
            if (one == b.name) bits = static_cast<WORD>(bits | b.bit);
        }
        at = end + 1;
    }
    return bits;
}

// The start-up thread, once the game may be changed (the co-op is on: Arxan neutered, the cut-off in).
void settingsmenu_install(const wchar_t* dll_path, const Settings& settings) {
    wchar_t dir[MAX_PATH];
    lstrcpynW(dir, dll_path, MAX_PATH);
    if (wchar_t* slash = wcsrchr(dir, L'\\')) slash[1] = 0;
    g_dir = dir;
#if FPSU_DIAGNOSTICS
    if (settings.test_only_our_input && settings.remote_control) {
        g_only_ours = true;
        void* original = nullptr;
        const bool cursor = hook_import("user32", "GetCursorPos", 0, reinterpret_cast<void*>(&hk_get_cursor_pos), &original);
        hook_keyboard();  // (also with the settings page off)
        LOG_INFO("TestOnlyOurInput: the controller, the keyboard and the mouse are left out; only `pad`, `stick` and `key` are "
                 "seen%s", cursor ? "" : " (the mouse's place still is)");
        g_window_in_front = reinterpret_cast<bool (*)(uintptr_t)>(
            addr::detour(addr::kWindowInFront, reinterpret_cast<void*>(&hk_window_in_front)));
        LOG_INFO("TestOnlyOurInput: the menus %s", g_window_in_front ? "take it with the window behind others too"
                                                                    : "take it only with the window in front (no hook)");
    }
#endif
    const bool pad = hook_xinput();
    // Diagnostics, RemoteControl: pad 0 answers as connected (untouched) from the game's first read, so that a `pad`
    // command finds somebody reading when no real controller is plugged in.
    if (FPSU_DIAGNOSTICS && settings.remote_control && pad) InterlockedExchange64(&g_inject_until, 1);
    if (!settings.settings_menu) {
        LOG_INFO("Settings page: off (SettingsMenu = false)%s", pad ? "" : "; the controller's import was not found");
        // The swap chain's Present is still watched for a bundled mod's own pictures and the remote control's.
        overlay_install(frame);
        return;
    }
    wchar_t ini[MAX_PATH];
    settings_ini_path(dll_path, ini, MAX_PATH);
    settingspage_init(ini, settings.settings_menu_key, blank);
    const int keyboard = hook_keyboard();
    if (keyboard != 4) {
        LOG_ERROR("Settings page: only %d of the game's 4 ways to read the keyboard and the mouse (GetKeyboardState, "
                  "GetKeyState, its two DirectInput devices) were found: some keys may reach the game while the page is open",
                  keyboard);
    }
    if (!overlay_install(frame)) return;
    const bool start_menu = hook_start_menu();
    const bool title = hook_title();
    char k[16] = "none";
    const int key_vk = settings.settings_menu_key;
    if (key_vk >= VK_F1 && key_vk <= VK_F24) std::snprintf(k, sizeof(k), "F%d", key_vk - VK_F1 + 1);
    LOG_INFO("Settings page: open with %s%s%s%s", k,
             start_menu ? (pad ? ", or Y on a controller in the pause menu" : "")
                        : " (the pause menu was not found: Y on a controller does not open it, and no line there says how)",
             title ? (pad ? ", or on the title menu" : "") : " (the title menu was not found: no line there, and no Y)",
             pad ? "" : " (the controller's import was not found: no controller in the page)");
}

void settingsmenu_add_page(const wchar_t* title, const SettingsMenuRow* rows, int count) {
    settingspage_add_page(title, rows, count);
}

bool settingsmenu_command(const std::string& line) { return FPSU_DIAGNOSTICS && command(line); }
