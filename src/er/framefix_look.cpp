// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "framefix_look.h"

#include "addr.h"
#include "core/hook.h"
#include "core/once.h"
#include "framebeat.h"
#include "fpsu_buildcfg.h"
#include "log.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace framefix::look {
namespace {

enum Which { kGauges, kRunes, kTrails, kSway, kWind, kWaves, kPlayed, kAsleep, kCount };
struct Fix {
    const char* name;
    const char* what;
    std::atomic<bool> on{true};
    bool in = false;
    std::string why;
};
Fix g_fix[kCount] = {{"gauges", "The gauges' bars move by as many points a second as at 60 frames"},
                     {"runes", "The rune counter counts by the clock"},
                     {"trails", "The trails of weapons, spells and shots have their whole length above 60 frames a second"},
                     {"sway", "Swaying effects turn 60 times a second at most, not once a frame"},
                     {"wind", "Plants turn with the wind of an effect by the clock"},
                     {"waves", "The rings on water run by the clock"},
                     {"played", "The time played counts as at 60 frames a second"},
                     {"asleep", "Loose things come to rest after as long as at 60 frames a second"}};

std::atomic<float> g_part{0.0f};
std::atomic<int> g_beats{1};  // how many of the game's own frames begin with this one: 0, 1 or, below 60, more
std::atomic<bool> g_faster{false};
double g_clock = 0, g_before = 0;  // (the game's main thread alone)
std::atomic<float> g_step{kGameFrame};
std::atomic<float> g_even{1.0f};  // the mean of g_part over the last frames, 1 while that is 0

float part(Which w) { return g_fix[w].on.load(std::memory_order_relaxed) ? g_part.load(std::memory_order_relaxed) : 0.0f; }
int beats(Which w) { return part(w) > 0 ? g_beats.load(std::memory_order_relaxed) : 1; }

// Diagnostics.
struct Seen {
    std::atomic<int> trail_points{0}, sway_counts{0}, winds{0}, rest_asked{0}, rest_let_be{0};
    std::atomic<double> trail_time{0}, sway_time{0}, wave_frames{0}, wave_time{0};
    struct Count {  // the last way of a number from its beginning to its end
        uintptr_t who = 0;
        double from = 0, last = -1, took = 0;
        int start = 0, points = 0;
        void step(uintptr_t object, int left, bool ends) {
            if (who && who != object && g_clock - last < 0.1) return;
            if (who != object || g_clock - last > 0.1) {
                who = object;
                from = g_clock;
                start = left;
            }
            last = g_clock;
            if (!ends) return;
            points = start;
            took = g_clock - from + g_step.load(std::memory_order_relaxed);
            who = 0;
        }
    } gauge, runes;
} g_seen;
void add(std::atomic<double>& sum, double more) {
    double was = sum.load(std::memory_order_relaxed);
    while (!sum.compare_exchange_weak(was, was + more, std::memory_order_relaxed)) {}
}

// ---------------------------------------------------------------- gauges
// 8C0F90, from 8C1050 (BasicGaugeBarViewParts, the bar itself, which most gauges move at once: no rate) and 8C4390
// (DelayGaugeBarViewParts, the part behind a loss: after 0.7 s by the whole gauge a second).
int (*g_gauge_step)(int now, int goal, int most, float rate, float seconds) = nullptr;
int hk_gauge_step(int now, int goal, int most, float rate, float seconds) {
    int then;
    if (part(kGauges) > 0 && now != goal) {
        const int points = spread(gauge_points(most, rate), g_clock, g_before);
        then = gauge_moved(now, goal, most, points);
        if (!points) LOG_FIRST("[fps] Done: a gauge's bar stood still in a frame of %.2f ms", g_step.load(std::memory_order_relaxed) * 1000);
    } else {
        then = g_gauge_step(now, goal, most, rate, seconds);
    }
    if (FPSU_DIAGNOSTICS && now > goal) g_seen.gauge.step(static_cast<uintptr_t>(most), now - goal, then <= goal);
    return then;
}

// ---------------------------------------------------------------- runes
void on_rune_step(core::Regs& r) {
    const int was = static_cast<int>(static_cast<uint32_t>(r.rcx)), left = static_cast<int>(static_cast<uint32_t>(r.rdi));
    int now = static_cast<int>(static_cast<uint32_t>(r.rax));
    if (part(kRunes) > 0) {
        now = was + rune_steps(left, now - was, beats(kRunes));
        r.rax = static_cast<uint32_t>(now);
        LOG_FIRST("[fps] Done: the rune counter counts by the clock");
    }
    if (FPSU_DIAGNOSTICS) g_seen.runes.step(r.rbx, left, now - was == left);
}

// ---------------------------------------------------------------- trails
// since: from the trail's last point to now, on the effects' clock; before: the interval that the trail asks for (nearly
// always 0), less 1/60 s: the game takes a point when `since` is more.
void trail(core::Regs& r, double now, float since, float before, uintptr_t next) {
    bool takes = since > before;
    if (part(kTrails) > 0 && g_faster.load(std::memory_order_relaxed)) {
        takes = trail_takes(now, since, before);
        if (!takes) LOG_FIRST("[fps] Done: a trail took no point in a frame, its last one is %.2f ms old", since * 1000);
        r.xmm0.f32[0] = takes ? -1.0f : 1e9f;
        r.xmm1.f32[0] = since;
        core::jump_rva(r, next);
    }
    if (FPSU_DIAGNOSTICS) {
        add(g_seen.trail_time, g_step.load(std::memory_order_relaxed));
        g_seen.trail_points += takes;
    }
}
void on_trail_model(core::Regs& r) {
    trail(r, r.xmm9.f32[0], r.xmm1.f32[0], *reinterpret_cast<const float*>(r.rax) - r.xmm6.f32[0],
          addr::kTrailModel.rva + addr::kTrailModel.size);
}
void on_trail_plain(core::Regs& r) {
    const auto local = [&r](uintptr_t at) { return *reinterpret_cast<const float*>(r.rsp + at); };
    // (With xmm1 loaded: the game's next instruction does that, and loads the same.)
    trail(r, local(0x60), local(0x69C), *reinterpret_cast<const float*>(r.rax) - local(0x4F0), addr::kTrailPlain.rva + addr::kTrailPlain.size);
}

// ---------------------------------------------------------------- sway
// A particle's counter (or a node's), one more a call: past the effect's own number of frames it turns by a random angle.
// (Thousands of them, on several threads: they count on the frames that have a beat, nothing is remembered of each.)
int sway() {
    const int counts = beats(kSway);
    if (FPSU_DIAGNOSTICS) {
        add(g_seen.sway_time, g_step.load(std::memory_order_relaxed));
        g_seen.sway_counts += counts;
    }
    if (counts != 1) LOG_FIRST("[fps] Done: a swaying effect counted %d frames in one", counts);
    return counts;
}
// mov eax, [rax+10h] ; inc eax
template <const addr::Site& kAt>
void on_sway(core::Regs& r) {
    r.rax = *reinterpret_cast<const uint32_t*>(r.rax + 0x10) + static_cast<uint32_t>(sway());
    core::jump_rva(r, kAt.rva + kAt.size);
}
// The node's own counter stands in its place (rax): the game adds one to it, compares and turns.
void on_sway_node(core::Regs& r) {
    const int counts = sway();
    if (!counts) {
        core::jump_rva(r, addr::kSwayNodeDone.rva);
    } else {
        *reinterpret_cast<uint32_t*>(r.rax) += static_cast<uint32_t>(counts - 1);
    }
}

// ---------------------------------------------------------------- wind
// B70AD0, each frame of a plant that the effects' wind can reach: its wind has a strength (+4F0h, by the clock) and a direction
// (+500h), which goes by this share to the one of now.
void on_wind_turn(core::Regs& r) {
    const float p = part(kWind);
    if (FPSU_DIAGNOSTICS) ++g_seen.winds;
    if (!(p > 0)) return;
    for (float& share : r.xmm1.f32) share = share_for(share, p);
    LOG_FIRST("[fps] Done: a plant turned with an effect's wind, by %.2f of the game's step", p);
}

// ---------------------------------------------------------------- waves
// The rings that walkers, blows and spells make on water are a wave equation, one step a frame (1A11AD0) of 1/30 s, whatever the
// frame's length: at 60 they run at twice the speed of their setting, and that is how the game looks. Here a step is as long
// as the frame, times that two. The equation takes the way from the step before to the next one for the speed, so the steps
// have to be even: the mean of the last frames.
void on_wave_step(core::Regs& r) {
    if (!*reinterpret_cast<const uint8_t*>(r.rsi + 0xCD)) return;  // (never: it would take the frame's time by itself)
    if (part(kWaves) > 0) {
        const float even = g_even.load(std::memory_order_relaxed);
        r.xmm1.f32[0] *= even;
        LOG_FIRST("[fps] Done: the rings on water went by %.2f of the game's step", even);
    }
    if (FPSU_DIAGNOSTICS) {
        add(g_seen.wave_frames, g_step.load(std::memory_order_relaxed));
        add(g_seen.wave_time, r.xmm1.f32[0]);
    }
}
// Below some 52 frames a second that is too long for one step, and the game makes two or three of it, each with the whole
// damping: the rings would die in half the time.
void on_wave_damp(core::Regs& r) {
    const auto steps = *reinterpret_cast<const uint32_t*>(r.rbx + 0x134);
    if (part(kWaves) > 0 && steps > 1) *reinterpret_cast<float*>(r.rbx + 0x80) = r.xmm10.f32[0] / static_cast<float>(steps);
}

// ---------------------------------------------------------------- the time played
void on_time_played(core::Regs& r) {
    static TimePlayed played;
    const float seconds = r.xmm6.f32[0];
    if (!(part(kPlayed) > 0 && g_faster.load(std::memory_order_relaxed) && seconds > 0.0f)) return;
    r.rax = static_cast<uint32_t>(played.frame(seconds));
    LOG_FIRST("[fps] Done: the time played got %d ms for a frame of %.2f ms", static_cast<int>(r.rax), seconds * 1000);
}

// ---------------------------------------------------------------- loose things that come to rest
// Havok lets a loose body (a dead enemy, a barrel, a splinter) sleep when it has gone less than 5 cm, and turned less than 9
// degrees, in each of four spans of 16, 32, 64 and 128 STEPS of the world, one a frame: after 4 s at 60 frames a second, after 1 s
// at 240 (a body that only trembles: after the first span). What creeps down a slope at 5 cm a second is awake at 60, for it
// goes 11 cm in the last span; at 240 those are 3, and it stops on the spot. So Havok is asked 60 times a second at most;
// between two of those the body stays awake, and what it remembers of its way is left alone. On Havok's threads.
int (*g_may_sleep)(void* memory, const float* body, const void* limits, const float* turned) = nullptr;
int hk_may_sleep(void* memory, const float* body, const void* limits, const float* turned) {
    if (FPSU_DIAGNOSTICS) g_seen.rest_asked.fetch_add(1, std::memory_order_relaxed);
    if (beats(kAsleep) > 0) return g_may_sleep(memory, body, limits, turned);
    if (FPSU_DIAGNOSTICS) g_seen.rest_let_be.fetch_add(1, std::memory_order_relaxed);
    return 0;
}

void put_in(Which w, bool ok) {
    g_fix[w].in = ok;
    if (ok) return;
    g_fix[w].why = core::last_error();
    g_fix[w].on = false;  // (one of its hooks may be in: it then does what the game does)
}

}  // namespace

void early() {
    g_gauge_step = reinterpret_cast<decltype(g_gauge_step)>(addr::detour(addr::kGaugeStep, reinterpret_cast<void*>(&hk_gauge_step)));
    put_in(kGauges, g_gauge_step != nullptr);
    put_in(kRunes, addr::mid_hook(addr::kRuneStep, &on_rune_step));
    put_in(kTrails, addr::mid_hook(addr::kTrailModel, &on_trail_model) && addr::mid_hook(addr::kTrailPlain, &on_trail_plain));
    put_in(kSway, addr::mid_hook(addr::kSway84, &on_sway<addr::kSway84>) && addr::mid_hook(addr::kSway105, &on_sway<addr::kSway105>) &&
                      addr::mid_hook(addr::kSway64, &on_sway<addr::kSway64>) && addr::mid_hook(addr::kSway65, &on_sway<addr::kSway65>) &&
                      addr::kSwayNodeDone.rva && addr::mid_hook(addr::kSwayNode, &on_sway_node));
    put_in(kWind, addr::mid_hook(addr::kWindTurn, &on_wind_turn));
    put_in(kWaves, addr::mid_hook(addr::kWaveDamp, &on_wave_damp) && addr::mid_hook(addr::kWaveStep, &on_wave_step));
    put_in(kPlayed, addr::mid_hook(addr::kTimePlayed, &on_time_played));
    g_may_sleep = reinterpret_cast<decltype(g_may_sleep)>(addr::detour(addr::kMaySleep, reinterpret_cast<void*>(&hk_may_sleep)));
    put_in(kAsleep, g_may_sleep != nullptr);
}

void tick(float part, double clock, float step, bool faster) {
    g_before = g_clock;
    g_clock = clock;
    g_step.store(step, std::memory_order_relaxed);
    g_part.store(part, std::memory_order_relaxed);
    g_faster.store(faster, std::memory_order_relaxed);
    g_beats.store(spread(1, g_clock, g_before), std::memory_order_relaxed);
    g_even.store(evened(g_even.load(std::memory_order_relaxed), part), std::memory_order_relaxed);
}

void report() {
    for (const Fix& f : g_fix) {
        if (f.in) {
            LOG_INFO("[fps] Ready: %s", f.what);
        } else {
            LOG_ERROR("[fps] What the game counts in frames: `%s` is NOT mended: %s", f.name, f.why.c_str());
        }
    }
}

void turn(const char* name, bool on) {
    for (Fix& f : g_fix) {
        if (f.in && (std::strcmp(name, f.name) == 0 || std::strcmp(name, "all") == 0)) f.on = on;
    }
}

std::string told_and_forgotten() {
    std::string s;
    for (const Fix& f : g_fix) s += std::string(" ") + f.name + (f.in ? f.on ? "=on" : "=off" : "=NOT-IN");
    char one[400];
    const double trails = g_seen.trail_time.exchange(0), sways = g_seen.sway_time.exchange(0), waves = g_seen.wave_frames.exchange(0);
    std::snprintf(one, sizeof(one), "; the last gauge fell %d points in %.2f s, the last runes counted: %d in %.2f s; trails: %.1f points a second; "
                  "sway: %.1f counts a second; %d plants' frames in an effect's wind; waves: %.2f s a second; may a body sleep: asked %d times, let be %d", g_seen.gauge.points, g_seen.gauge.took,
                  g_seen.runes.points, g_seen.runes.took, trails > 0 ? g_seen.trail_points.load() / trails : 0,
                  sways > 0 ? g_seen.sway_counts.load() / sways : 0, g_seen.winds.exchange(0), waves > 0 ? g_seen.wave_time.exchange(0) / waves : 0,
                  g_seen.rest_asked.exchange(0), g_seen.rest_let_be.exchange(0));
    g_seen.trail_points = g_seen.sway_counts = 0;
    return s + one;
}

}  // namespace framefix::look
