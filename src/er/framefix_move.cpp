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

enum Which { kSlide, kRest, kHips, kCamera, kLock, kRehit, kDodge, kZoom, kAim, kTarget, kDrain, kFar, kCount };
struct Fix {
    const char* name;
    const char* what;
    std::atomic<bool> on{true};
    bool in = false;
    std::string why;
};
Fix g_fix[kCount] = {{"slide", "What is left of a slide at the end of a slope runs out by the clock"},
                     {"rest", "A body on a steep slope begins to slide as at 60 frames a second"},
                     {"hips", "The body follows its feet by the clock above 60 frames a second"},
                     {"camera", "The camera follows the player, and an area's values, by the clock"},
                     {"lock", "The lock-on's ranges go to an area's own by the clock"},
                     {"rehit", "Attacks that stay hit again after as long as at 60 frames a second"},
                     {"dodge", "A roll and a fall protect as long as at 60 frames a second, or a little less"},
                     {"zoom", "The telescope and the aim zoom by the clock"},
                     {"aim", "The mouse aims and looks through the telescope as far as at 60 frames a second"},
                     {"target", "A flick of the mouse changes the target as easily as at 60 frames a second"},
                     {"drain", "Effects that take health in every frame take as much a second as at 60 frames"},
                     {"far", "Enemies far away move in steps as long as at 60 frames a second"}};

std::atomic<float> g_part{0.0f};
std::atomic<float> g_step{kGameFrame};
std::atomic<unsigned> g_frames{0};
std::atomic<double> g_clock{0.0};  // the frames' time so far

// How much of one of the game's own frames this one is; 0: hands off, the game's own number holds.
float part(Which w) { return g_fix[w].on.load(std::memory_order_relaxed) ? g_part.load(std::memory_order_relaxed) : 0.0f; }
// The same for something that brings its own time: characters far away are not updated in every frame, and get the sum then.
float part_of(Which w, float seconds) {
    if (part(w) > 0.0f && far_turn(seconds)) return 1.0f;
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
    int rest_asked = 0, rest_yes = 0;  // our player's body: how often it was asked, and at rest
    float rest_most = 0, rest_slide = 0;  // the longest way of one that has not slid, m; how fast it slides
    Chase hips, side, height, angle, range;
    int range_steps = 0;
    double range_time = 0;
    float rehit_meant = 0, rehit_given = 0;
    float zoom_steps = 0;
    double zoom_time = 0;
    float aim_mouse = 0, aim_turned = 0;
    float flick = 0;
    uintptr_t drain = 0;  // the effect that acts in every frame, and what the last one did
    int drain_id = 0, drain_times = 0;
    int far_turns = 0;
    double far_time = 0;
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

// Its body's physics module.
bool our_body(uintptr_t module) {
    uintptr_t man = 0, me = 0, parts = 0, body = 0;
    return core::read(core::va(addr::kWorldChrMan), &man) && man && core::read(man + 0x1E508, &me) && me && core::read(me + 0x190, &parts) &&
           parts && core::read(parts + 0x68, &body) && body == module;
}

// ---------------------------------------------------------------- slide
// 472B90, in each frame of a character: no slope under it (any more). xmm2 = 0.65, by which the speed is multiplied.
void on_slide(core::Regs& r) {
    const float seconds = r.xmm8.f32[0], p = part_of(kSlide, seconds);
    if (p > 0.0f) r.xmm2.f32[0] = kept(r.xmm2.f32[0], p);
    if (FPSU_DIAGNOSTICS) see_slide(r.rcx, reinterpret_cast<const float*>(r.rcx), r.xmm2.f32[0], seconds);
}

// ---------------------------------------------------------------- rest
// 467360, in each step of a character, before its slide's. rdi: its physics module; xmm2: the square of its way in the last step,
// which is held against 1.19e-7 now. Twice in a row under it, and the slide's speed is 0 again.
constexpr uintptr_t kPlace = 0x70, kAtRest = 0x140, kSlideSpeed = 0x260;
constexpr uint32_t kRestAsked = 0x32;  // from the hook to the end of it
void see_rest(const core::Regs& r, float way, bool asked);
void on_rest(core::Regs& r) {
    const float seconds = field<float>(r.rsi, 8), p = part_of(kRest, seconds), *v = &field<float>(r.rdi, kSlideSpeed);
    // (Without any speed there is nothing to take, and the game's own test does no harm. So stand all but a few.)
    if (!(p > 0.0f && p < 1.0f) || (v[0] == 0.0f && v[1] == 0.0f && v[2] == 0.0f)) {
        if (FPSU_DIAGNOSTICS) see_rest(r, r.xmm2.f32[0], true);
        return;
    }
    const bool now = full_frame(g_clock.load(std::memory_order_relaxed), seconds);
    if (now) {
        static std::mutex lock;  // (characters are updated on several threads)
        static RestPlaces places;
        const float(&place)[3] = *reinterpret_cast<const float(*)[3]>(r.rdi + kPlace);
        const std::lock_guard<std::mutex> hold(lock);
        r.xmm2.f32[0] = places.way(r.rdi, place);
    } else {
        core::jump_rva(r, addr::kRestTest.rva + kRestAsked);
    }
    if (FPSU_DIAGNOSTICS) see_rest(r, r.xmm2.f32[0], now);
}

void see_rest(const core::Regs& r, float way, bool asked) {
    if (!our_body(r.rdi)) return;
    const float* const v = &field<float>(r.rdi, kSlideSpeed);
    const float speed = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    const std::lock_guard<std::mutex> hold(g_seen_lock);
    Seen& s = g_seen;
    s.rest_slide = speed;
    if (!asked) return;
    ++s.rest_asked;
    if (way < 1.1920929e-7f) ++s.rest_yes;
    if (way < 1e-4f && speed < 0.5f) s.rest_most = (std::max)(s.rest_most, std::sqrt(way));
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

// 3B11D0: the camera that stays behind. xmm1: the way to the character, of which the game takes a tenth.
void on_cam_stays(core::Regs& r) {
    const float more = share(kCamera, 0.1f) / 0.1f;
    for (int i = 0; i < 3; ++i) r.xmm1.f32[i] *= more;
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
    static std::atomic<uint32_t> hits{0};
    const float given = part(kRehit) > 0.0f ? whole_frames(meant, g_step.load(std::memory_order_relaxed), turn_of(++hits)) : meant;
    r.xmm2.f32[0] = given;
    core::jump_rva(r, addr::kRehitTime.rva + addr::kRehitTime.size);
    if (FPSU_DIAGNOSTICS && meant > 0.0f) {
        const std::lock_guard<std::mutex> hold(g_seen_lock);
        g_seen.rehit_meant = meant;
        g_seen.rehit_given = given;
    }
}

// ---------------------------------------------------------------- dodge
// 430F40, for each animation that plays, before the pass over its events for this frame. Number 8 of the events of type 0 is the
// protection (427BC0 sets a bit for the frame, and two questions read it: may this one be hit, 3F3DC0, which a fall's landing asks
// too, and may it lose health, 3F3ED0). Where it is over for the game, but not yet by 60's mean, it gets the event once more, by its own way.
constexpr uintptr_t kReceiver = 0x18, kReceiversChr = 0x18, kChrStep = 0xB0, kEventsKind = 0x18;
constexpr int kIsPlayer = 35, kTakesEvent = 1, kProtects = 8;
constexpr float kEventsSlack = 5e-7f;  // (the game adds it to both times: 1B2D50)
struct alignas(8) EventState {
    int32_t type;
    const int32_t* numbers;
    uint32_t frame[4];
    const float* times;  // +20h: start, -, end
    uint32_t rest[6];
};
static_assert(sizeof(EventState) == 0x40 && offsetof(EventState, times) == 0x20);
void see_fall(uintptr_t chr, int animation, float now);
void on_event_pass(core::Regs& r) {
    const uintptr_t receiver = field<uintptr_t>(r.rbx, kReceiver), events = r.rdi, chr = receiver ? field<uintptr_t>(receiver, kReceiversChr) : 0;
    if (!chr || !events || !field<bool (*)(uintptr_t)>(field<uintptr_t>(chr, 0), kIsPlayer * 8)(chr)) return;
    const float before = r.xmm7.f32[0], now = r.xmm6.f32[0];
    if (FPSU_DIAGNOSTICS) see_fall(chr, static_cast<int>(r.rbp), now);
    const float from = begun_as_at_60(before, now, part_of(kDodge, field<float>(chr, kChrStep)));
    const int32_t* const kind = field<const int32_t*>(events, kEventsKind);
    if (from >= before || !kind || *kind != 0) return;
    using Next = const EventState*(uintptr_t, float, float, EventState*);
    Next* const next = core::at<Next>(addr::kEventNext);
    EventState state{};
    while (next(events, from + kEventsSlack, now + kEventsSlack, &state)) {
        if (state.type != 0 || !state.numbers || state.numbers[0] != kProtects || state.times[2] > before + kEventsSlack) continue;
        field<void (*)(uintptr_t, EventState*)>(field<uintptr_t>(receiver, 0), kTakesEvent * 8)(receiver, &state);
        LOG_FIRST("[fps] Done: a player was protected for %.1f ms longer in animation %d", (now - state.times[2]) * 1000.0f, static_cast<int>(r.rbp));
    }
}

// The story of our player's falls, in the log: which animation plays, from when to when nothing can hit, every touch, every loss of
// health. By the time of the game's frames.
constexpr uintptr_t kParts = 0x190, kHealthPart = 0, kFlagsPart = 8, kFlags = 0x40, kHealth = 0x138, kAttacksRow = 0x38;
struct Fall {
    int animation = -1, row = 0, touches = 0, health = 0;
    float at = 0;
    bool safe = false, touched_safe = false;
    double last = 0;
} g_fall;
bool our_chr(uintptr_t chr) {
    uintptr_t man = 0, me = 0;
    return chr && core::read(core::va(addr::kWorldChrMan), &man) && man && core::read(man + 0x1E508, &me) && me == chr;
}
void see_fall(uintptr_t chr, int animation, float now) {
    if (!our_chr(chr)) return;
    const std::lock_guard<std::mutex> hold(g_seen_lock);
    // (Only a new one, or one that begins anew: while two are blended the one that goes sends nothing.)
    if (animation != g_fall.animation || now < g_fall.at)
        LOG_INFO("[fall] %.4f animation %d at %.4f", g_clock.load(std::memory_order_relaxed), animation, now);
    g_fall.animation = animation;
    g_fall.at = now;
}
void on_contact(core::Regs& r) {  // rcx: the attack, r8: whom it touches
    if (!our_chr(r.r8)) return;
    const int row = field<int32_t>(r.rcx, kAttacksRow);
    const bool safe = (field<uint64_t>(field<uintptr_t>(field<uintptr_t>(r.r8, kParts), kFlagsPart), kFlags) & 2) != 0;
    const std::lock_guard<std::mutex> hold(g_seen_lock);
    const double clock = g_clock.load(std::memory_order_relaxed);
    ++g_fall.touches;
    if (row != g_fall.row || safe != g_fall.touched_safe || clock - g_fall.last > 0.1)
        LOG_INFO("[fall] %.4f touched by attack %d, %s (%d touches so far)", clock, row, safe ? "protected" : "NOT protected", g_fall.touches);
    g_fall.row = row;
    g_fall.touched_safe = safe;
    g_fall.last = clock;
}
// Once a frame, before the game's: what the last one left.
void see_fall_tick() {
    uintptr_t man = 0, me = 0, parts = 0, health = 0, flags = 0;
    uint64_t bits = 0;
    int now = 0;
    if (!core::read(core::va(addr::kWorldChrMan), &man) || !man || !core::read(man + 0x1E508, &me) || !me || !core::read(me + kParts, &parts) || !parts ||
        !core::read(parts + kHealthPart, &health) || !core::read(parts + kFlagsPart, &flags) || !core::read(health + kHealth, &now) ||
        !core::read(flags + kFlags, &bits))
        return;
    const std::lock_guard<std::mutex> hold(g_seen_lock);
    const double clock = g_clock.load(std::memory_order_relaxed);
    const bool safe = (bits & 2) != 0;
    if (safe != g_fall.safe) LOG_INFO("[fall] %.4f %s", clock, safe ? "nothing can hit now" : "can be hit again");
    if (now < g_fall.health) LOG_INFO("[fall] %.4f HIT: %d of health, %d left", clock, g_fall.health - now, now);
    g_fall.safe = safe;
    g_fall.health = now;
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

// ---------------------------------------------------------------- aim
// The mouse's way in this frame (xmm3), which the game multiplies by -1 (xmm2) and then by a speed and by `seconds`: so that this
// product is as for the time of one of its own frames, always.
void on_mouse(core::Regs& r, float seconds, const float* angles) {
    if (FPSU_DIAGNOSTICS) {
        // How far the last frame's way has turned it.
        static uintptr_t camera = 0;
        static unsigned frame = 0;
        static float was[2] = {}, way = 0;
        const unsigned now = g_frames.load(std::memory_order_relaxed);
        if (camera == r.rbx && now - frame == 1 && way > 0.0f) {
            const std::lock_guard<std::mutex> hold(g_seen_lock);
            g_seen.aim_mouse += way;
            g_seen.aim_turned += std::hypot(std::remainder(angles[0] - was[0], 6.2831853f), std::remainder(angles[1] - was[1], 6.2831853f));
        }
        camera = r.rbx;
        frame = now;
        was[0] = angles[0];
        was[1] = angles[1];
        way = std::hypot(r.xmm3.f32[0], r.xmm3.f32[1]);
    }
    if (!(part(kAim) > 0.0f && seconds > 0.0f)) return;
    r.xmm2.f32[0] *= kGameFrame / seconds;
    if (r.xmm3.f32[0] != 0.0f || r.xmm3.f32[1] != 0.0f) {
        LOG_FIRST("[fps] Done: the mouse aimed as far as at 60 frames a second (this frame's way times %.2f)", kGameFrame / seconds);
    }
}
void on_mouse_aim(core::Regs& r) { on_mouse(r, r.xmm7.f32[0], &field<float>(r.rbx, 0x12C)); }
void on_mouse_scope(core::Regs& r) { on_mouse(r, r.xmm15.f32[0], &field<float>(r.rbx, 0xB0)); }

// ---------------------------------------------------------------- target
// 719730, once a frame while something is locked on to: xmm7 and xmm8, the mouse's way in this frame.
void on_mouse_target(core::Regs& r) {
    static Lately lately;
    static unsigned frame = 0;
    const unsigned now = g_frames.load(std::memory_order_relaxed);
    if (now - frame != 1) lately.clear();
    frame = now;
    float x = r.xmm7.f32[0], y = r.xmm8.f32[0];
    lately.add(x, y, (std::max)(r.xmm9.f32[0], 0.0f));
    if (part(kTarget) > 0.0f) {
        r.xmm7.f32[0] = x;
        r.xmm8.f32[0] = y;
    }
    if (FPSU_DIAGNOSTICS) {
        const std::lock_guard<std::mutex> hold(g_seen_lock);
        g_seen.flick = (std::max)(g_seen.flick, std::hypot(r.xmm7.f32[0], r.xmm8.f32[0]));
    }
}

// ---------------------------------------------------------------- drain
// 501ED0, in each frame of a character for each effect on it. Health, FP and stamina, by share and by points: what a row of
// SpEffectParam takes each time that it acts; and the effect that it hands on then.
constexpr uintptr_t kRowEvery = 0x0C, kRowTakes[] = {0x9C, 0xA0, 0xA4, 0xA8, 0xB0, 0xB4}, kRowHandsOn = 0x128;
constexpr uintptr_t kEffectNext = 0x4C, kEffectState = 0x60, kEffectId = 0x68;
constexpr uint8_t kActsNow = 4;
void on_effect_wait(core::Regs& r) {
    if (field<uint8_t>(r.rbx, kEffectState) != kActsNow) return;
    const uintptr_t row = field<uintptr_t>(r.rbx, 0);
    if (!row) return;
    const float every = field<float>(row, kRowEvery), seconds = r.xmm6.f32[0], p = far_turn(seconds) ? 1.0f : part(kDrain);
    if (!(every >= 0.0f && every < kGameFrame && seconds > 0.0f) || field<int32_t>(row, kRowHandsOn) > 0) return;
    bool takes = false;
    for (const uintptr_t at : kRowTakes) takes |= (field<uint32_t>(row, at) & 0x7FFFFFFF) != 0;  // (0, and -0)
    if (!takes) return;
    if (FPSU_DIAGNOSTICS) {
        const std::lock_guard<std::mutex> hold(g_seen_lock);
        if (g_seen.drain != r.rbx || g_seen.drain_id != field<int32_t>(r.rbx, kEffectId)) g_seen.drain_times = 0;
        g_seen.drain = r.rbx;
        g_seen.drain_id = field<int32_t>(r.rbx, kEffectId);
        ++g_seen.drain_times;
    }
    // As long as the character's own step is at 60: one far away is not updated in every frame, and gets the sum then.
    if (!(p > 0.0f && p < 1.0f) || every >= seconds / p) return;
    field<float>(r.rbx, kEffectNext) += seconds / p - every;
    LOG_FIRST("[fps] Done: effect %d, which acts in every frame, waited for %.1f ms", field<int32_t>(r.rbx, kEffectId), seconds / p * 1000.0f);
}

// ---------------------------------------------------------------- far
// 5113A0, one loop over them all, once a frame: which characters are updated in this frame, and with what time.
constexpr uint32_t kFarRate = 30;
constexpr uintptr_t kFramesCount = 0x1E520;                           // WorldChrMan+
constexpr uintptr_t kChrCtrl = 0x58, kMoverForNow = 0x3B0, kMover = 0x18;  // ChrIns+; ChrCtrl+, as 3C6F50 takes them
FarTurns g_far;
std::atomic<float> g_far_step{0.0f};  // what those of the last pass got, 0: none

// Does another player's game move it? The movers' slot 31, as the game itself asks (467210): then it has no gravity.
bool moved_from_afar(uintptr_t chr) {
    const uintptr_t ctrl = field<uintptr_t>(chr, kChrCtrl);
    if (!ctrl) return false;
    uintptr_t mover = field<uintptr_t>(ctrl, kMoverForNow);
    if (!mover) mover = field<uintptr_t>(ctrl, kMover);
    return mover && field<bool (*)(uintptr_t)>(field<uintptr_t>(mover, 0), 31 * 8)(mover);
}
bool far_by_beat(const core::Regs& r) {
    return static_cast<uint32_t>(r.r15) == kFarRate && g_fix[kFar].on.load(std::memory_order_relaxed) && !moved_from_afar(r.r14);
}
void on_far_turn(core::Regs& r) {  // r15d: its rate, 2, 5 or 30; ecx: the rest that its place has to have for a turn now
    static uint32_t frame = 0;
    const uint32_t now = field<uint32_t>(r.rsi, kFramesCount);
    if (now != frame) g_far_step.store(0.0f, std::memory_order_relaxed);
    frame = now;
    g_far.pass(now, field<float>(field<uintptr_t>(r.rsp, 0x28), 8));
    if (!far_by_beat(r)) return;
    const uint32_t place = field<uint32_t>(r.rsp, 0x20);
    r.rcx = g_far.now(place, kFarRate) ? place % kFarRate : UINT32_MAX;
}
void on_far_time(core::Regs& r) {  // it has its turn; xmm2: how many times the pass's time it gets
    if (!far_by_beat(r)) return;
    const float time = field<float>(field<uintptr_t>(r.rsp, 0x28), 8), gone = g_far.step(kFarRate);
    if (FPSU_DIAGNOSTICS && time > 0.0f) {
        const std::lock_guard<std::mutex> hold(g_seen_lock);
        ++g_seen.far_turns;
        g_seen.far_time += gone > 0.0f ? gone : kFarRate * time;
    }
    if (!(gone > 0.0f && time > 0.0f)) return;
    r.xmm2.f32[0] = gone / time;
    g_far_step.store(gone, std::memory_order_relaxed);
    LOG_FIRST("[fps] Done: far enemies were moved in a step of %.3f s, not %.3f", gone, kFarRate * time);
}

void put_in(Which w, bool ok) {
    g_fix[w].in = ok;
    if (ok) return;
    g_fix[w].why = core::last_error();
    g_fix[w].on = false;  // (one of its hooks may be in: it then does what the game does)
}

}  // namespace

bool far_turn(float seconds, float off) {
    const float gone = g_far_step.load(std::memory_order_relaxed);
    return gone > 0.0f && std::fabs(seconds - gone) < off * gone;
}

void early() {
    put_in(kSlide, addr::mid_hook(addr::kSlideKeep, &on_slide));
    put_in(kRest, addr::mid_hook(addr::kRestTest, &on_rest));
    put_in(kHips, addr::mid_hook(addr::kHipsGo, &on_hips_go) && addr::mid_hook(addr::kFootGo, &on_foot_go) &&
                      addr::mid_hook(addr::kHipsBack, &on_hips_back));
    put_in(kCamera, addr::mid_hook(addr::kCamFollow, &on_cam_follow) && addr::mid_hook(addr::kCamDistance, &on_cam_distance) &&
                        addr::mid_hook(addr::kCamArea, &on_cam_area) && addr::mid_hook(addr::kCamAreaDistance, &on_cam_area_distance) &&
                        addr::mid_hook(addr::kCamStays, &on_cam_stays));
    put_in(kLock, addr::mid_hook(addr::kLockRange, &on_lock_range));
    put_in(kRehit, addr::mid_hook(addr::kRehitTime, &on_rehit_time));
    put_in(kDodge, addr::kEventNext.rva && addr::mid_hook(addr::kEventPass, &on_event_pass));
    if (FPSU_DIAGNOSTICS) addr::mid_hook(addr::kContact, &on_contact);
    put_in(kZoom, addr::mid_hook(addr::kAimZoom, &on_aim_zoom) && addr::mid_hook(addr::kScopeZoom, &on_scope_zoom));
    put_in(kAim, addr::mid_hook(addr::kMouseAim, &on_mouse_aim) && addr::mid_hook(addr::kMouseScope, &on_mouse_scope));
    put_in(kTarget, addr::mid_hook(addr::kMouseTarget, &on_mouse_target));
    put_in(kDrain, addr::mid_hook(addr::kEffectWait, &on_effect_wait));
    put_in(kFar, addr::mid_hook(addr::kFarTurn, &on_far_turn) && addr::mid_hook(addr::kFarTime, &on_far_time));
}

void tick(float part, float step) {
    if (FPSU_DIAGNOSTICS) see_fall_tick();
    g_step.store(step, std::memory_order_relaxed);
    g_part.store(part, std::memory_order_relaxed);
    g_clock.store(g_clock.load(std::memory_order_relaxed) + step, std::memory_order_relaxed);
    g_frames.fetch_add(1, std::memory_order_relaxed);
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
    char one[1024];
    const std::lock_guard<std::mutex> hold(g_seen_lock);
    Seen& n = g_seen;
    std::snprintf(one, sizeof(one),
                  "; the last slide ran out from %.2f m/s in %.0f ms, %.2f m; our body slides with %.2f m/s, was at rest %d of %d times, and came up to "
                  "%.4f mm from one time to the next while it stood; to 1/e: hips %.0f ms, camera across %.0f ms, up %.0f ms, its angle %.0f "
                  "ms, lock-on range %.0f ms (%.0f steps a second); hit again after %.3f s, given %.3f; zoom %.1f steps in %.2f s; aim: %.0f of the mouse's "
                  "way turned it by %.2f degrees; the quickest flick %.1f; effect %d acted %d times; %d turns of far enemies, %.3f s each",
                  n.slide_from, n.slide_time * 1000.0f, n.slide_way, n.rest_slide, n.rest_yes, n.rest_asked,
                  n.rest_most * 1000.0f, n.hips.ms_and_forget(), n.side.ms_and_forget(), n.height.ms_and_forget(),
                  n.angle.ms_and_forget(), n.range.ms_and_forget(), n.range_time > 0 ? n.range_steps / n.range_time : 0, n.rehit_meant,
                  n.rehit_given, n.zoom_steps, n.zoom_time, n.aim_mouse, n.aim_turned * 57.29578f, n.flick, n.drain_id, n.drain_times,
                  n.far_turns, n.far_turns ? n.far_time / n.far_turns : 0.0);
    n.rest_asked = n.rest_yes = n.range_steps = 0;
    n.rest_most = 0;
    n.range_time = n.zoom_time = 0;
    n.zoom_steps = n.aim_mouse = n.aim_turned = n.flick = 0;
    n.drain = 0;
    n.drain_id = n.drain_times = n.far_turns = 0;
    n.far_time = 0;
    return s + one;
}

}  // namespace framefix::move
