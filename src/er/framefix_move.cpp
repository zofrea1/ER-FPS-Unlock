// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "framefix_move.h"

#include "addr.h"
#include "core/hook.h"
#include "core/once.h"
#include "framebeat.h"
#include "fpsu_buildcfg.h"
#include "log.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace framefix::move {
namespace {

enum Which { kSlide, kHips, kCamera, kLock, kRehit, kZoom, kCount };
struct Fix {
    const char* name;
    const char* what;
    std::atomic<bool> on{true};
    bool in = false;
    std::string why;
};
Fix g_fix[kCount] = {{"slide", "What is left of a slide at the end of a slope runs out by the clock"},
                     {"hips", "The body follows its feet by the clock above 60 frames a second"},
                     {"camera", "The camera follows the player, and an area's values, by the clock"},
                     {"lock", "The lock-on's ranges go to an area's own by the clock"},
                     {"rehit", "Attacks that stay hit again after as long as at 60 frames a second"},
                     {"zoom", "The telescope and the aim zoom by the clock"}};

std::atomic<float> g_part{0.0f};
std::atomic<float> g_step{kGameFrame};

// How much of one of the game's own frames this one is; 0: hands off, the game's own number holds.
float part(Which w) { return g_fix[w].on.load(std::memory_order_relaxed) ? g_part.load(std::memory_order_relaxed) : 0.0f; }
// The same for something that brings its own time: characters far away are not updated in every frame, and get the sum then.
float part_of(Which w, float seconds) {
    return part(w) > 0.0f && seconds > 0.0f ? (std::min)(seconds, 0.05f) / kGameFrame : 0.0f;
}
float share(Which w, float games) {
    const float p = part(w);
    return p > 0.0f ? share_of(games, p) : games;
}
template <class T>
T& field(uintptr_t object, uintptr_t offset) {
    return *reinterpret_cast<T*>(object + offset);
}

// ---------------------------------------------------------------- measured (diagnostics)
// How long something that draws near its aim takes, from what it really did: the time in which the distance falls to 1/e.
// The same number at every frame rate = the same speed.
struct Chase {
    float before = 0, aim = 0, step = 0;
    bool open = false;
    double fell = 0, time = 0;
    // now: where it stands as this frame begins; to: where it goes this frame.
    void frame(float now, float to, float seconds, float least) {
        if (open && std::fabs(aim - before) > least) {
            const float left = (aim - now) / (aim - before);
            if (left > 0.001f && left < 0.9999f) {
                fell -= std::log(left);
                time += step;
            }
        }
        before = now;
        aim = to;
        step = seconds;
        open = true;
    }
    double ms_and_forget() {
        const double ms = fell > 0 ? time / fell * 1000.0 : 0;
        fell = time = 0;
        return ms;
    }
};
std::mutex g_seen_lock;  // (characters are updated on several threads)
struct Seen {
    uintptr_t slider = 0;  // the one whose slide runs out, and the last that has
    float speed = 0, from = 0, time = 0, way = 0;
    float slide_from = 0, slide_time = 0, slide_way = 0;
    Chase hips, side, height, angle, range;
    int range_steps = 0;
    double range_time = 0;
    float rehit_meant = 0, rehit_given = 0;
    float zoom_steps = 0;
    double zoom_time = 0;
} g_seen;

void see_slide(uintptr_t module, const float* v, float factor, float seconds) {
    const std::lock_guard<std::mutex> hold(g_seen_lock);
    const float speed = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    Seen& s = g_seen;
    if (s.slider == module && speed < 0.0001f) {
        s.slide_from = s.from;
        s.slide_time = s.time;
        s.slide_way = s.way;
        s.slider = 0;
        return;
    }
    if (s.slider != module ? speed < 0.5f : speed <= 0.0f) return;
    if (s.slider != module || speed > s.speed * 1.01f) {
        s.slider = module;
        s.from = speed;
        s.time = s.way = 0;
    }
    s.speed = speed * factor;
    s.time += seconds;
    s.way += s.speed * seconds;
}
// ChrCtrl +10h: its character; WorldChrMan +1E508h: ours.
bool ours(uintptr_t ctrl) {
    uintptr_t man = 0, me = 0, who = 0;
    return core::read(core::va(addr::kWorldChrMan), &man) && man && core::read(man + 0x1E508, &me) && me && core::read(ctrl + 0x10, &who) &&
           who == me;
}

// ---------------------------------------------------------------- slide
// 472B90, in each frame of a character: no slope under it (any more). xmm2 = 0.65, by which the speed is multiplied.
void on_slide(core::Regs& r) {
    const float seconds = r.xmm8.f32[0], p = part_of(kSlide, seconds);
    if (p > 0.0f) r.xmm2.f32[0] = kept(r.xmm2.f32[0], p);
    if (FPSU_DIAGNOSTICS) see_slide(r.rcx, reinterpret_cast<const float*>(r.rcx), r.xmm2.f32[0], seconds);
}

// ---------------------------------------------------------------- hips
// 3CBC60 and 3C64F0, in each frame of a character: the way to where the feet want the body, by a share (ChrCtrl +30Ch) times
// what the time is in thirtieths of a second, which the game holds between 0.5 and 2. So 0.5 is one of its frames at 60.
constexpr uintptr_t kHipsShare = 0x30C, kHipsLetGo = 0x310;
// The game's own factor behind `share`, or for a shorter frame than its own one that is as fast.
float hips_factor(uintptr_t ctrl, float thirtieths, float games) {
    const float p = part_of(kHips, thirtieths / 30.0f), share = field<float>(ctrl, kHipsShare);
    if (!(p > 0.0f && p < 1.0f && share > 0.0f)) return games;
    LOG_FIRST("[fps] Done: a body followed its feet by %.2f of one of the game's steps", p);
    return share_of(share * 0.5f, p) / share;
}
void on_hips_go(core::Regs& r) {
    const float now = field<float>(r.rdi, 0), thirtieths = r.xmm6.f32[0], games = field<float>(r.rax, 0);
    if (FPSU_DIAGNOSTICS && ours(r.rbx)) {
        const float share = field<float>(r.rbx, kHipsShare);
        const std::lock_guard<std::mutex> hold(g_seen_lock);
        if (share > 0.0f) g_seen.hips.frame(now, now + r.xmm1.f32[0] / share, thirtieths / 30.0f, 0.002f);
    }
    r.xmm1.f32[0] = r.xmm1.f32[0] * hips_factor(r.rbx, thirtieths, games) + now;
    core::jump_rva(r, addr::kHipsGo.rva + addr::kHipsGo.size);
}
void on_foot_go(core::Regs& r) {
    r.xmm2.f32[0] = r.xmm2.f32[0] * hips_factor(r.rbx, field<float>(r.rsp, 0x20), field<float>(r.rax, 0)) + r.xmm0.f32[0];
    core::jump_rva(r, addr::kFootGo.rva + addr::kFootGo.size);
}
// The way back to 0: the game multiplies by the root of 0.6 at 60 and by 0.6 at 30, and goes on along that line above 60.
void on_hips_back(core::Regs& r) {
    const float p = part_of(kHips, r.xmm1.f32[0]), keep = 1.0f - field<float>(r.rcx, kHipsLetGo);
    if (!(p > 0.0f && p < 1.0f && keep > 0.0f && keep < 1.0f)) return;
    r.xmm0.f32[0] = std::pow(keep, p * 0.5f);
    core::ret(r, r.rax);
}

// ---------------------------------------------------------------- camera
// 3B6E30: how the camera's place follows its goal. xmm4: the share for each axis (0.1 across, 0.03 up and down), xmm1: the way,
// xmm3: where it is.
void on_cam_follow(core::Regs& r) {
    if (FPSU_DIAGNOSTICS) {
        static int was = 0;
        const int side = std::fabs(r.xmm1.f32[0]) > std::fabs(r.xmm1.f32[2]) ? 0 : 2;
        const float seconds = g_step.load(std::memory_order_relaxed), *way = r.xmm1.f32, *now = r.xmm3.f32;
        const std::lock_guard<std::mutex> hold(g_seen_lock);
        if (side != was) g_seen.side.open = false;
        was = side;
        g_seen.side.frame(now[side], now[side] + way[side], seconds, 0.05f);
        g_seen.height.frame(now[1], now[1] + way[1], seconds, 0.02f);
    }
    for (int i = 0; i < 3; ++i) r.xmm4.f32[i] = share(kCamera, r.xmm4.f32[i]);
}
void on_cam_distance(core::Regs& r) {
    r.xmm8.f32[0] *= share(kCamera, field<float>(r.rbx, 0x1FC));
    core::jump_rva(r, addr::kCamDistance.rva + addr::kCamDistance.size);
}
// 3B7570: the area's angle, height and turns, all by the share in xmm6; then the distance, by the same one loaded again, by the
// one that an event script asks for, or still by ours.
float g_area_share = -1.0f;
void on_cam_area(core::Regs& r) {
    if (FPSU_DIAGNOSTICS) {
        const std::lock_guard<std::mutex> hold(g_seen_lock);
        g_seen.angle.frame(field<float>(r.rbx, 0x50), r.xmm12.f32[0], g_step.load(std::memory_order_relaxed), 0.0005f);
    }
    r.xmm6.f32[0] = g_area_share = share(kCamera, r.xmm6.f32[0]);
}
void on_cam_area_distance(core::Regs& r) {
    if (r.xmm6.f32[0] != g_area_share) r.xmm6.f32[0] = share(kCamera, r.xmm6.f32[0]);
    g_area_share = -1.0f;
}

// ---------------------------------------------------------------- lock
// 717560: three ranges, all by the share that the object keeps at +2970h (0.1, written once, when it is made).
void on_lock_range(core::Regs& r) {
    static float games = 0, given = -1;
    float& share_there = field<float>(r.rsi, 0x2970);
    if (share_there != given) games = share_there;
    share_there = given = share(kLock, games);
    if (FPSU_DIAGNOSTICS) {
        const std::lock_guard<std::mutex> hold(g_seen_lock);
        g_seen.range.frame(field<float>(r.rsi, 0x2930), r.xmm0.f32[0], g_step.load(std::memory_order_relaxed), 0.01f);
        ++g_seen.range_steps;
        g_seen.range_time += g_step.load(std::memory_order_relaxed);
    }
}

// ---------------------------------------------------------------- rehit
void on_rehit_time(core::Regs& r) {
    const float meant = field<float>(r.rdi, 0x08);
    const float given = part(kRehit) > 0.0f ? whole_frames(meant) : meant;
    r.xmm2.f32[0] = given;
    core::jump_rva(r, addr::kRehitTime.rva + addr::kRehitTime.size);
    if (FPSU_DIAGNOSTICS && meant > 0.0f) {
        const std::lock_guard<std::mutex> hold(g_seen_lock);
        g_seen.rehit_meant = meant;
        g_seen.rehit_given = given;
    }
}

// ---------------------------------------------------------------- zoom
// The input is -1, 0 or 1 in each frame.
float zoom_steps(Held& held, float input) {
    const float steps = held.steps(input != 0.0f, part(kZoom));
    if (FPSU_DIAGNOSTICS && input != 0.0f) {
        const std::lock_guard<std::mutex> hold(g_seen_lock);
        g_seen.zoom_steps += steps;
        g_seen.zoom_time += g_step.load(std::memory_order_relaxed);
    }
    return steps;
}
void on_aim_zoom(core::Regs& r) {
    static Held held;
    r.xmm0.f32[0] = field<float>(r.rbx, 0x124) * zoom_steps(held, field<float>(r.rax, 0xB0));
    core::jump_rva(r, addr::kAimZoom.rva + addr::kAimZoom.size);
}
void on_scope_zoom(core::Regs& r) {
    static Held held;
    r.xmm0.f32[0] *= field<float>(r.rcx, 0x108) * zoom_steps(held, r.xmm0.f32[0]);
    core::jump_rva(r, addr::kScopeZoom.rva + addr::kScopeZoom.size);
}

void put_in(Which w, bool ok) {
    g_fix[w].in = ok;
    if (ok) return;
    g_fix[w].why = core::last_error();
    g_fix[w].on = false;  // (one of its hooks may be in: it then does what the game does)
}

}  // namespace

void early() {
    put_in(kSlide, addr::mid_hook(addr::kSlideKeep, &on_slide));
    put_in(kHips, addr::mid_hook(addr::kHipsGo, &on_hips_go) && addr::mid_hook(addr::kFootGo, &on_foot_go) &&
                      addr::mid_hook(addr::kHipsBack, &on_hips_back));
    put_in(kCamera, addr::mid_hook(addr::kCamFollow, &on_cam_follow) && addr::mid_hook(addr::kCamDistance, &on_cam_distance) &&
                        addr::mid_hook(addr::kCamArea, &on_cam_area) && addr::mid_hook(addr::kCamAreaDistance, &on_cam_area_distance));
    put_in(kLock, addr::mid_hook(addr::kLockRange, &on_lock_range));
    put_in(kRehit, addr::mid_hook(addr::kRehitTime, &on_rehit_time));
    put_in(kZoom, addr::mid_hook(addr::kAimZoom, &on_aim_zoom) && addr::mid_hook(addr::kScopeZoom, &on_scope_zoom));
}

void tick(float part, float step) {
    g_step.store(step, std::memory_order_relaxed);
    g_part.store(part, std::memory_order_relaxed);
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
    char one[512];
    const std::lock_guard<std::mutex> hold(g_seen_lock);
    Seen& n = g_seen;
    std::snprintf(one, sizeof(one),
                  "; the last slide ran out from %.2f m/s in %.0f ms, %.2f m; to 1/e: hips %.0f ms, camera across %.0f ms, up %.0f ms, its angle %.0f "
                  "ms, lock-on range %.0f ms (%.0f steps a second); hit again after %.3f s, given %.3f; zoom %.1f steps in %.2f s",
                  n.slide_from, n.slide_time * 1000.0f, n.slide_way, n.hips.ms_and_forget(), n.side.ms_and_forget(), n.height.ms_and_forget(),
                  n.angle.ms_and_forget(), n.range.ms_and_forget(), n.range_time > 0 ? n.range_steps / n.range_time : 0, n.rehit_meant,
                  n.rehit_given, n.zoom_steps, n.zoom_time);
    n.range_steps = 0;
    n.range_time = n.zoom_time = 0;
    n.zoom_steps = 0;
    return s + one;
}

}  // namespace framefix::move
