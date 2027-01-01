// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "product.h"
#include "framerate.h"

#include "addr.h"
#include "core/gamestate.h"
#include "core/hook.h"
#include "core/once.h"
#include "framefix.h"
#include "chranim.h"
#include "goldeneyes.h"
#include "hdr.h"
#include "lang.h"  // TR, in PRODUCT_SPEED_HINT_W
#include "loadspeed.h"
#include "fpsu_buildcfg.h"
#include "inivalue_base.h"
#include "log.h"
#include "settings.h"
#include "settingspage.h"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace framerate {
namespace {

constexpr inivalue::Range kMaxFps{30, 1000};
constexpr inivalue::Range kRefresh{-1, 1000};
constexpr inivalue::Range kFov{50, 200};
constexpr inivalue::Range kSpeed{10, 500};

std::atomic<int> g_max_fps{120};
std::atomic<int> g_refresh{0};
std::atomic<bool> g_vsync{true};
std::atomic<int> g_fov{100};
std::atomic<int> g_speed{100};
inivalue::Notes g_notes;

// What went in, for the log (install()).
bool g_cap_in = false, g_mode_in = false, g_start_in = false, g_fov_in = false;
std::string g_cap_why, g_mode_why, g_start_why, g_fov_why, g_intro_why;
bool g_skip_intro = true, g_intro_in = false;

// ---------------------------------------------------------------- the cap
// The flipper (CS::CSFlipperImp): +1Ch the frame time it waits for, +268h its measured step, +2CCh the game's speed.
constexpr float kGameTarget = 1.0f / 60.0f;
constexpr uintptr_t kFlipperTarget = 0x1C, kFlipperStep = 0x268, kFlipperSpeed = 0x2CC;

// `mov dword ptr [rbx+1Ch], 3C888889h`: the number stands at +3, which is 16-aligned, so that the one store below is
// seen whole by the thread that runs it.
constexpr uintptr_t kTargetNumber = 3;
std::atomic<uint32_t> g_target_bits{0};  // the number that stands there now

uint32_t frame_time_bits(int fps) {
    const float t = 1.0f / static_cast<float>(fps);
    uint32_t bits = 0;
    std::memcpy(&bits, &t, 4);
    return bits;
}

// Another frame rate mod may have put its own number there since (UnlockTheFps does, once, some seconds after the start): the
// player's setting here goes in again, as long as the instruction in front of the number is still the game's.
bool write_cap(int fps) {
    const uint32_t want = frame_time_bits(fps);
    uint32_t now = g_target_bits.load();
    const auto* code = reinterpret_cast<const uint8_t*>(core::va(addr::kFrameTarget.rva));
    uint32_t there = 0;
    std::memcpy(&there, code + kTargetNumber, 4);
    if (there != now && std::memcmp(code, addr::kFrameTarget.code, kTargetNumber) == 0) {
        static int told = 0;
        if (told++ < 3) LOG_ERROR("[fps] Another mod has changed the frame rate cap: the one set here (%d) goes in again. Take the other frame rate mod out", fps);
        now = there;
    }
    if (want == now) {
        g_target_bits.store(now);
        return true;
    }
    if (!core::patch(addr::kFrameTarget.rva + kTargetNumber, &now, &want, 4)) return false;
    g_target_bits.store(want);
    return true;
}

// ---------------------------------------------------------------- the game's display
// The display that the game's window is on; false: Windows does not name one.
bool find_display(MONITORINFOEXW* monitor) {
    HWND window = nullptr;
    EnumWindows(
        [](HWND one, LPARAM out) -> BOOL {
            DWORD pid = 0;
            GetWindowThreadProcessId(one, &pid);
            if (pid != GetCurrentProcessId() || !IsWindowVisible(one) || GetWindow(one, GW_OWNER)) return TRUE;
            *reinterpret_cast<HWND*>(out) = one;
            return FALSE;
        },
        reinterpret_cast<LPARAM>(&window));
    *monitor = MONITORINFOEXW{};
    monitor->cbSize = sizeof(*monitor);
    const HMONITOR at = window ? MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY) : MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
    return GetMonitorInfoW(at, monitor) != 0;
}

// With vertical sync on the display holds every frame to its own rate. A cap above it makes the game's steps swing around
// that rate. Measured in Dark Souls III at 60 Hz: in a window single frames of 8.3 and 25 ms in turn at a cap of 120, 4.2 and
// 29 at 240; in fullscreen 14.2 to 19.1; with the cap at the display's rate each one 16.7. So the cap follows the display's
// rate then, but never below the game's own 60.
int g_display_hz = 0;  // the display's rate now, 0: not known
int whole_rate(DWORD hz) {
    for (const DWORD full : {60u, 75u, 100u, 120u, 144u, 165u, 240u, 360u}) {
        if (hz + 1 == full) return static_cast<int>(full);  // (Windows cuts 59.94 down to 59)
    }
    return static_cast<int>(hz);
}
void look_at_display() {
    static ULONGLONG next = 0;
    if (GetTickCount64() < next) return;
    next = GetTickCount64() + 2000;
    MONITORINFOEXW monitor;
    DEVMODEW m{};
    m.dmSize = sizeof(m);
    const bool known = find_display(&monitor) && EnumDisplaySettingsExW(monitor.szDevice, ENUM_CURRENT_SETTINGS, &m, 0) &&
                       m.dmDisplayFrequency > 1;  // (0 and 1 mean "the hardware's default")
    const int hz = known ? whole_rate(m.dmDisplayFrequency) : 0;
    if (hz == g_display_hz) return;
    g_display_hz = hz;
    if (hz) LOG_INFO("[fps] The game's display runs at %d Hz: with vertical sync on the cap is %d at most", hz, hz < 60 ? 60 : hz);
}

// ---------------------------------------------------------------- fullscreen
// The rate for a `w` x `h` mode on the game's display: the fastest listed, or the one asked for if it is listed, else the
// fastest below it. 0: nothing is listed at that size, or nothing as fast as the game's own 60 where nobody has asked for less.
DWORD rate_for(DWORD w, DWORD h) {
    const int want = g_refresh.load();
    MONITORINFOEXW monitor;
    const wchar_t* device = find_display(&monitor) ? monitor.szDevice : nullptr;
    DWORD best = 0;
    DEVMODEW m{};
    m.dmSize = sizeof(m);
    for (DWORD i = 0; EnumDisplaySettingsExW(device, i, &m, 0); ++i) {
        if (m.dmPelsWidth != w || m.dmPelsHeight != h || (m.dmDisplayFlags & DM_INTERLACED)) continue;
        if (want > 0 && m.dmDisplayFrequency > static_cast<DWORD>(want)) continue;
        if (m.dmDisplayFrequency > best) best = m.dmDisplayFrequency;
    }
    if (want == 0 && best < 59) return 0;  // (Windows cuts 59.94 down to 59; 32 over Remote Desktop, 30 on an old cable)
    return best;
}

std::atomic<int> g_modes_told{0};
void put_rate(const char* where, uint32_t* numerator, uint32_t w, uint32_t h, uint32_t* second = nullptr) {
    if (g_refresh.load() < 0) return;
    const DWORD rate = rate_for(w, h);
    if (rate) {
        *numerator = rate;
        if (second) *second = rate;
    }
    if (g_modes_told.fetch_add(1) < 12) {
        LOG_INFO("[fps] Display mode (%s): %u x %u, %s", where, w, h,
                 rate ? ("asked for at " + std::to_string(rate) + " Hz instead of the game's 60").c_str()
                      : "the display lists nothing faster at this size: left at the game's 60 Hz");
    }
}

// A change of the display mode: [rbp-19h] is the mode asked for (DXGI_MODE_DESC: width, height, rate as a fraction ...).
// Here the game has just written the 60 and is about to write the 1 below it.
void on_mode_rate(core::Regs& r) {
    auto* mode = reinterpret_cast<uint32_t*>(r.rbp - 0x19);
    put_rate("changed", &mode[2], mode[0], mode[1]);
}
// The start's swap chain: the mode at [rbp+170h], and the window's own note of the rate at [rdi+rax*8].
void on_start_rate(core::Regs& r) {
    auto* mode = reinterpret_cast<uint32_t*>(r.rbp + 0x170);
    put_rate("at the start", &mode[2], mode[0], mode[1], reinterpret_cast<uint32_t*>(r.rdi + r.rax * 8));
}

// The game leaves its 60 Hz out when a flag of its window is set and the window names a rate: the jump past that check is
// always taken, once our hook stands behind it.
bool install_rate(const addr::Site& check, const addr::Site& at, core::MidFn fn, std::string* why) {
    const uint8_t jmp = 0xEB;
    if (addr::mid_hook(at, fn) && addr::patch(check, &jmp, 1)) return true;
    *why = core::last_error();
    return false;
}

// ---------------------------------------------------------------- the camera
// The field of view of the camera's row of numbers (LockCamParam), in degrees.
float (*g_camera_fov)(void* row) = nullptr;
float hk_camera_fov(void* row) {
    const float fov = g_camera_fov(row);
    const int percent = g_fov.load(std::memory_order_relaxed);
    if (percent == 100) return fov;
    const float wide = fov * static_cast<float>(percent) / 100.0f, ours = wide > 150.0f ? 150.0f : wide;
    LOG_FIRST("[fps] Field of view: the camera's %.1f degrees are %.1f now", fov, ours);
    return ours;
}

// ---------------------------------------------------------------- the game's speed
bool g_speed_ours = false;  // the flipper's number is ours to put back

uintptr_t flipper() {
    uintptr_t f = 0;
    return addr::kFlipper.rva && core::read_ptr(core::va(addr::kFlipper), &f) ? f : 0;
}

// ---------------------------------------------------------------- the title
void on_logos_passed(core::Regs&) {
    static int times = 0;  // (the title's own thread)
    if (++times <= 3) LOG_INFO("[title] The title goes on without the logos (%d)", times);
}

// ---------------------------------------------------------------- the settings
int choice(const char* key, const char* v, const inivalue::Range& r, int now) {
    return inivalue::whole(key, settings_value(v), r, now, nullptr);
}
int cap_now() {
    if (loadspeed::hurry()) return kMaxFps.high;
    const int cap = g_max_fps.load();
    const int most = g_vsync.load() && g_display_hz ? (g_display_hz < 60 ? 60 : g_display_hz) : kMaxFps.high;
    return cap < most ? cap : most;
}
void apply_max_fps(const char* v) { g_max_fps = choice("MaxFPS", v, kMaxFps, 60); }  // (the next tick puts it in)
void apply_refresh(const char* v) { g_refresh = choice("FullscreenRefreshRate", v, kRefresh, 0); }
void apply_vsync(const char* v) { g_vsync = inivalue::yes_no("VSync", settings_value(v), true, nullptr); }
void apply_loads(const char* v) { loadspeed::set_on(inivalue::yes_no("FasterLoads", settings_value(v), true, nullptr)); }
void apply_fov(const char* v) { g_fov = choice("FieldOfView", v, kFov, 100); }
void apply_speed(const char* v) { g_speed = choice("GameSpeed", v, kSpeed, 100); }
void apply_animations(const char* v) { chranim::set(chranim::mode_of(settings_value(v).c_str(), chranim::kGame, nullptr)); }
void apply_golden(const char* v) { goldeneyes::set_on(inivalue::yes_no("GoldenEyesRuneArc", settings_value(v), true, nullptr)); }

// Close together up to 90, for a handheld (a Steam Deck's display runs at 40 to 90 Hz): the arrows repeat while held. The INI
// takes every whole number.
const SettingsMenuChoice kFpsChoices[] = {{"30", L"30"}, {"32", L"32"}, {"34", L"34"}, {"35", L"35"}, {"36", L"36"},
                                          {"38", L"38"}, {"40", L"40"}, {"42", L"42"}, {"44", L"44"}, {"45", L"45"},
                                          {"46", L"46"}, {"48", L"48"}, {"50", L"50"}, {"52", L"52"}, {"54", L"54"},
                                          {"55", L"55"}, {"56", L"56"}, {"58", L"58"}, {"60", L"60 (the game's)"},
                                          {"62", L"62"}, {"64", L"64"}, {"65", L"65"}, {"66", L"66"}, {"68", L"68"},
                                          {"70", L"70"}, {"72", L"72"}, {"74", L"74"}, {"75", L"75"}, {"76", L"76"},
                                          {"78", L"78"}, {"80", L"80"}, {"82", L"82"}, {"84", L"84"}, {"85", L"85"},
                                          {"86", L"86"}, {"88", L"88"}, {"90", L"90"}, {"95", L"95"}, {"100", L"100"},
                                          {"110", L"110"}, {"120", L"120"}, {"130", L"130"}, {"138", L"138"},
                                          {"144", L"144"}, {"160", L"160"}, {"165", L"165"}, {"180", L"180"},
                                          {"200", L"200"}, {"237", L"237"}, {"240", L"240"}, {"300", L"300"},
                                          {"360", L"360"}, {"480", L"480"}};
const SettingsMenuChoice kRefreshChoices[] = {{"0", L"Your display's fastest"}, {"-1", L"60 Hz (the game's)"}, {"72", L"72 Hz"},
                                              {"75", L"75 Hz"}, {"80", L"80 Hz"}, {"90", L"90 Hz"},
                                              {"100", L"100 Hz"}, {"120", L"120 Hz"}, {"144", L"144 Hz"}, {"165", L"165 Hz"},
                                              {"240", L"240 Hz"}, {"360", L"360 Hz"}};
const SettingsMenuChoice kOnOff[] = {{"true", L"On"}, {"false", L"Off"}};
const SettingsMenuChoice kFovChoices[] = {{"80", L"80%"},   {"90", L"90%"},   {"100", L"100% (the game's)"}, {"105", L"105%"},
                                          {"110", L"110%"}, {"115", L"115%"}, {"120", L"120%"}, {"125", L"125%"},
                                          {"130", L"130%"}, {"140", L"140%"}, {"150", L"150%"}};
const SettingsMenuChoice kSpeedChoices[] = {{"50", L"50%"},   {"75", L"75%"},   {"90", L"90%"},   {"100", L"100% (the game's)"},
                                            {"110", L"110%"}, {"125", L"125%"}, {"150", L"150%"}, {"200", L"200%"}};

const SettingsMenuChoice kAnimationChoices[] = {{"game", L"As in the game"}, {"more", L"More"}, {"all", L"All"}};

const SettingsMenuRow kRows[] = {
    {"MaxFPS", L"Frame rate cap", L"The highest frame rate the game runs at. Keep it a little below what your PC holds "
     L"in busy places, and below your display's refresh rate.", kFpsChoices, _countof(kFpsChoices), &apply_max_fps, false,
     nullptr, "120"},
    {"FullscreenRefreshRate", L"Fullscreen refresh rate", L"In fullscreen: how often your display shows a new picture. The "
     L"game by itself always switches the display to 60 Hz.", kRefreshChoices, _countof(kRefreshChoices), &apply_refresh, false,
     L"Applies when the game next goes to fullscreen"},
    {"VSync", L"Vertical sync", L"On: each frame waits for the display, so that no picture is torn. Off: no wait, and more "
     L"frames than the display shows.", kOnOff, _countof(kOnOff), &apply_vsync, false},
    {"FasterLoads", L"Faster loads", L"On: loading screens end sooner. The game loads at full speed behind them, also when your "
     L"PC is busy.", kOnOff, _countof(kOnOff), &apply_loads, false},
    {"SkipIntro", L"Skip the start-up logos", L"Straight to the title screen.", kOnOff, _countof(kOnOff), nullptr, false},
    {"FieldOfView", L"Field of view", L"How wide the camera sees, in percent of the game's own.", kFovChoices,
     _countof(kFovChoices), &apply_fov, false, nullptr, "100"},
    {"GameSpeed", L"Game speed", PRODUCT_SPEED_HINT_W, kSpeedChoices, _countof(kSpeedChoices), &apply_speed, false, nullptr, "100"},
    {"DistantAnimations", L"Distant animations", L"Distant characters, and some near ones in a crowd, are not animated in every frame. "
     L"More: three times as many are, and twice as far away. All: everyone is. Both cost some performance.",
     kAnimationChoices, _countof(kAnimationChoices), &apply_animations, false, nullptr, "game"},
    {"GoldenEyesRuneArc", L"Rune Arcs from golden-eyed enemies", L"On: an enemy whose eyes glow gold may also drop a Rune Arc. The "
     L"chance is 50% at 100 item discovery, and more with more.", kOnOff, _countof(kOnOff), &apply_golden, false},
};

void read_ini(const wchar_t* dll_path) {
    settings_read_keys(dll_path, [](const std::string& key, const std::string& val) {
        const auto whole = [&val](const char* name, const inivalue::Range& r, std::atomic<int>& to) {
            to = inivalue::whole(name, val, r, to, &g_notes);
        };
        if (key == "maxfps") whole("MaxFPS", kMaxFps, g_max_fps);
        if (key == "fullscreenrefreshrate") whole("FullscreenRefreshRate", kRefresh, g_refresh);
        if (key == "vsync") g_vsync = inivalue::yes_no("VSync", val, g_vsync, &g_notes);
        if (key == "fasterloads") loadspeed::set_on(inivalue::yes_no("FasterLoads", val, true, &g_notes));
        if (key == "skipintro") g_skip_intro = inivalue::yes_no("SkipIntro", val, true, &g_notes);
        if (key == "fieldofview") whole("FieldOfView", kFov, g_fov);
        if (key == "gamespeed") whole("GameSpeed", kSpeed, g_speed);
        if (key == "distantanimations") {
            bool known = false;
            chranim::set(chranim::mode_of(val.c_str(), chranim::kGame, &known));
            if (!known) g_notes.push_back("DistantAnimations = \"" + val + "\" is not game, more or all: game is used");
        }
        if (key == "goldeneyesrunearc") goldeneyes::set_on(inivalue::yes_no("GoldenEyesRuneArc", val, true, &g_notes));
        if (key == "framefixes") framefix::set_on(inivalue::yes_no("FrameFixes", val, true, &g_notes));  // (hidden)
    });
}

// How many frames a second come out in the world: over ten seconds, from the fifth after a load on.
void count_frames() {
    static double from = 0;
    static int frames = 0, lines = 0;
    static bool counts = false;
    const double now = core::gamestate::now();
    if (loadspeed::screen_up() || !core::gamestate::in_game()) {
        counts = lines < 20;
        from = now + 5;
        frames = 0;
        return;
    }
    if (!counts || now < from) return;
    if (now - from < 10) {
        ++frames;
        return;
    }
    counts = false;
    ++lines;
    LOG_INFO("[fps] In the world: %d frames a second (cap %d, vertical sync %s)", static_cast<int>(frames / (now - from) + 0.5), cap_now(),
             g_vsync ? "on" : "off");
}

}  // namespace

void early(const wchar_t* dll_path) {
    read_ini(dll_path);
    if (addr::matches(addr::kFrameTarget)) {
        uint32_t games = 0;
        std::memcpy(&games, addr::kFrameTarget.code + kTargetNumber, 4);
        g_target_bits = games;
        g_cap_in = write_cap(g_max_fps);
    }
    if (!g_cap_in) g_cap_why = core::last_error();
    g_mode_in = install_rate(addr::kModeRateCheck, addr::kModeRate, &on_mode_rate, &g_mode_why);
    g_start_in = install_rate(addr::kStartRateCheck, addr::kStartRate, &on_start_rate, &g_start_why);
    g_camera_fov = reinterpret_cast<decltype(g_camera_fov)>(core::va(addr::kCameraFov));
    g_fov_in = addr::matches(addr::kCameraFovCall) &&
               core::redirect_call(addr::kCameraFovCall, addr::kCameraFov, reinterpret_cast<const void*>(&hk_camera_fov));
    if (!g_fov_in) g_fov_why = core::last_error();
    framefix::early();
    chranim::early();
    goldeneyes::early();
    if (g_skip_intro) {
        // The game has a way round the logos and never takes it. Both ways go on to the same step of the title, and the
        // logos' own way only shows its five windows first. Counts for each return to the title as well.
        static const uint8_t kGoOn[2] = {0x90, 0x90};
        g_intro_in = core::patch(addr::kLogoStep.rva, addr::kLogoStep.code, kGoOn, sizeof(kGoOn));
        if (!g_intro_in) g_intro_why = core::last_error();
        if (g_intro_in) addr::mid_hook(addr::kLogosPassed, &on_logos_passed);  // (it only tells)
    }
}

void install(bool page) {
    for (const std::string& line : g_notes) LOG_INFO("[fps] INI: %s", line.c_str());
    const int hz = g_refresh;
    LOG_INFO("[fps] Frame rate cap %d, vertical sync %s, field of view %d%%, game speed %d%% (alone), fullscreen %s", g_max_fps.load(),
             g_vsync ? "on" : "off", g_fov.load(), g_speed.load(),
             hz < 0 ? "at the game's 60 Hz" : hz == 0 ? "at the display's fastest rate" : ("at " + std::to_string(hz) + " Hz").c_str());
    if (!g_cap_in) LOG_ERROR("[fps] The frame rate cap is NOT in: %s", g_cap_why.c_str());
    if (g_intro_in) LOG_INFO("[title] The start-up logos are to be left out (SkipIntro)");
    if (g_skip_intro && !g_intro_in) LOG_ERROR("[title] The start-up logos are NOT left out: %s", g_intro_why.c_str());
    if (!g_mode_in) LOG_ERROR("[fps] The fullscreen refresh rate (a changed mode) is NOT in: %s", g_mode_why.c_str());
    if (!g_start_in) LOG_ERROR("[fps] The fullscreen refresh rate (the start) is NOT in: %s", g_start_why.c_str());
    if (!g_fov_in) LOG_ERROR("[fps] The field of view is NOT in: %s", g_fov_why.c_str());
    framefix::report();
    chranim::report();
    goldeneyes::report();
    hdr::report();
    if (page) settingspage_add_page(L"Frame rate", kRows, _countof(kRows));
}

void tick(bool session) {
    loadspeed::tick();
    chranim::tick();
    count_frames();
    look_at_display();
    if (g_cap_in && !write_cap(cap_now())) {
        static int told = 0;
        if (told++ < 3) LOG_ERROR("[fps] The frame rate cap could not be changed: %s", core::last_error());
    }
    const uintptr_t f = flipper();
    float step = 0, waits = kGameTarget, runs = 1.0f;
    if (f && core::read(f + kFlipperStep, &step) && core::read(f + kFlipperTarget, &waits) && core::read(f + kFlipperSpeed, &runs)) {
        if (!(runs > 0.0f)) runs = 1.0f;
        framefix::tick(step * runs, waits * runs);  // (the world's time, DECA76: at twice the speed its frames are twice as long)
    }
    const int percent = session ? 100 : g_speed.load(std::memory_order_relaxed);
    if (percent == 100 && !g_speed_ours) return;
    if (!f) return;
    const float speed = static_cast<float>(percent) / 100.0f;
    float now = 0;
    if (!core::read(f + kFlipperSpeed, &now)) return;
    if (now != speed && !core::write(f + kFlipperSpeed, &speed, sizeof(speed))) return;
    if (g_speed_ours != (percent != 100)) LOG_INFO("[fps] Game speed %d%%%s", percent, session ? " (a session)" : "");
    g_speed_ours = percent != 100;
}

uint32_t interval(uint32_t games) {
    if (!loadspeed::hurry() && g_vsync.load(std::memory_order_relaxed)) return games;
    if (games) LOG_FIRST("[fps] The game asks for vertical sync (%u) and gets none: %s", games, g_vsync ? "a loading screen" : "VSync is off");
    return 0;
}

bool command(const char* line, char* reply, unsigned size) {
    if (framefix::command(line, reply, size) || loadspeed::command(line, reply, size) || hdr::command(line, reply, size) || goldeneyes::command(line, reply, size) ||
        chranim::command(line, reply, size)) return true;
    if (!FPSU_DIAGNOSTICS || std::strncmp(line, "fps", 3) != 0 || (line[3] && line[3] != ' ')) return false;
    char key[32] = "", value[32] = "";
    const int n = std::sscanf(line + 3, "%31s %31s", key, value);
    if (n == 2) {
        for (const SettingsMenuRow& row : kRows) {
            if (_stricmp(row.key, key) == 0) row.apply(value);
        }
    } else if (n == 1) {
        apply_max_fps(key);
    }
    float target = 0, step = 0, speed = 0;
    const uintptr_t f = flipper();
    if (f) {
        core::read(f + kFlipperTarget, &target);
        core::read(f + kFlipperStep, &step);
        core::read(f + kFlipperSpeed, &speed);
    }
    std::snprintf(reply, size, "fps: cap %d, refresh %d, vsync %d, fov %d, speed %d; the game waits for %.6f s, its step is "
                  "%.6f s, its speed %.2f", g_max_fps.load(), g_refresh.load(), g_vsync.load(), g_fov.load(), g_speed.load(),
                  target, step, speed);
    return true;
}

}  // namespace framerate
