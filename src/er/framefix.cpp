// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "framefix.h"

#include "addr.h"
#include "core/gamestate.h"
#include "core/hook.h"
#include "core/once.h"
#include "framebeat.h"
#include "framefix_look.h"
#include "fpsu_buildcfg.h"
#include "framefix_move.h"
#include "log.h"

#include <windows.h>
#include <intrin.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>

namespace framefix {
namespace {

// CS::CSBulletIns: +10h its place, +30h its speed, +4B4h its row in Bullet, +B10h how far it has flown, +B24h for how long.
struct Bullet {
    uint8_t raw[0xE30];
    template <class T>
    const T& at(size_t offset) const { return *reinterpret_cast<const T*>(raw + offset); }
    const float* place() const { return &at<float>(0x10); }
    const float* speed() const { return &at<float>(0x30); }
    int row() const { return at<int>(0x4B4); }
    float flown() const { return at<float>(0xB10); }
    float age() const { return at<float>(0xB24); }
};

bool g_force_in = false;
std::string g_force_why;
std::atomic<bool> g_force_on{true};

// A script's wait, as the game makes it: its class's vtable, and at +28h what it waits for: EcTestPassFrame's whole number
// of frames, EcTestPassTime's seconds. The two are the same but for that.
struct Wait {
    uintptr_t vtable;
    uint8_t base[0x20];
    union {
        int frames;
        float seconds;
    };
};
static_assert(offsetof(Wait, frames) == 0x28, "EcTestPassFrame");

std::atomic<bool> g_faster{false};  // than 60 frames a second, and settled there (tick())
bool g_waits_in = false;
std::string g_waits_why;

Wait* in_seconds(Wait* w) {
    if (w && w->vtable == core::va(addr::kWaitFrameClass) && waits_in_seconds(w->frames, g_faster.load(std::memory_order_relaxed))) {
        const float seconds = static_cast<float>(w->frames) / 60.0f;
        LOG_FIRST("[fps] Done: a script's wait of %d frames is one of %.2f s", w->frames, seconds);
        w->vtable = core::va(addr::kWaitTimeClass);
        w->seconds = seconds;
    }
    return w;
}
Wait* (*g_wait_frames)(int frames) = nullptr;
Wait* hk_wait_frames(int frames) { return in_seconds(g_wait_frames(frames)); }
Wait* (*g_wait_random)(int least, int most, bool real) = nullptr;
Wait* hk_wait_random(int least, int most, bool real) { return in_seconds(g_wait_random(least, most, real)); }

// The barrel's race (framefix.h). A script's "wait until this character has this effect", asked once a frame.
struct EffectWait {
    uintptr_t vtable;
    uint8_t base[0x10];
    uint8_t answer;  // +18h, bit 0
    uint8_t rest[0x0F];
    uint8_t kind;    // +28h: 0 "it is so", else "it becomes so"
    bool wanted;     // +29h
    uint8_t before, pad;
    uint32_t entity;  // +2Ch
    int effect;       // +30h
};
static_assert(offsetof(EffectWait, answer) == 0x18 && offsetof(EffectWait, effect) == 0x30, "EcTestHasSpEffectId");

constexpr int kLetsGo = 10941;               // the Warhawk opens its claws: animation events 3013, 3014, 3017
constexpr float kThrowAfter = 1.0f / 30.0f;  // ... and this much later the same animations throw the barrel
bool g_race_in = false;
std::string g_race_why;
std::atomic<bool> g_race_on{true};
std::atomic<int> g_log_barrels{0};  // diagnostics

// The waits whose answer is held back, and for how long they have had it. (There are four such hawks; the scripts run on
// one thread.)
struct Held {
    const EffectWait* wait = nullptr;
    float seconds = 0.0f;
    double at = 0;  // asked last; a wait asks in every frame, so one that is silent for a second is gone (its map was left)
};
Held g_held[16];

void (*g_effect_answer)(EffectWait* w, const uint8_t* time) = nullptr;
void hk_effect_answer(EffectWait* w, const uint8_t* time) {
    g_effect_answer(w, time);
    if (w->effect != kLetsGo || !w->wanted || w->kind != 0) return;
    Held* mine = nullptr;
    Held* free = nullptr;
    const double now = core::gamestate::now();
    for (Held& h : g_held) {
        if (h.wait && now - h.at > 1.0) h = Held{};
        if (h.wait == w) mine = &h;
        if (!h.wait && !free) free = &h;
    }
    if (!(w->answer & 1)) {
        if (mine) *mine = Held{};
        return;
    }
    const float dt = *reinterpret_cast<const float*>(time + 8);
    if (!mine) {
        if (!free) return;
        mine = free;
        *mine = Held{w, 0.0f, now};
        if (FPSU_DIAGNOSTICS && g_log_barrels.load() > 0) LOG_INFO("[barrel] %u opens its claws, frame %.5f s", w->entity, dt);
    }
    mine->seconds += dt;
    mine->at = now;
    // The script acts on the answer in the next frame: that one must not come before the throw.
    if (g_race_on.load(std::memory_order_relaxed) && mine->seconds + dt < kThrowAfter - 0.0005f) {
        w->answer &= static_cast<uint8_t>(~1u);
        LOG_FIRST("[fps] Done: a Warhawk's claws open, and its script hears of it after the throw");
        return;
    }
    if (FPSU_DIAGNOSTICS && g_log_barrels.load() > 0) LOG_INFO("[barrel] %u: the script hears of it after %.4f s", w->entity, mine->seconds);
    *mine = Held{};
}

// ---------------------------------------------------------------- counted in frames, above and below 60 (framefix.h)
Pace g_pace;                       // tick(), on the game's main thread
std::atomic<float> g_part{0.0f};   // how much of one of the game's frames this one is; 0: it counts right by itself
std::atomic<double> g_clock{0.0};  // the frames' time so far
std::atomic<float> g_step{kGameFrame};

enum Which { kParry, kStick, kSteer, kLimp, kCount };
struct Fix {
    const char* name;
    const char* what;
    std::atomic<bool> on{true};
    bool in = false;
    std::string why;
};
Fix g_fix[kCount] = {{"parry", "Enemies hear of an attack that can be parried 60 times a second at most"},
                     {"stick", "The stick's quick turn is measured over 1/60 s, above and below 60 frames a second"},
                     {"steer", "Enemies' way around each other counts in seconds, above and below 60 frames a second"},
                     {"limp", "A body goes limp in half a second, above and below 60 frames a second"}};
// 0: hands off, the game's own instruction runs as it is.
float part(Which w) { return g_fix[w].on.load(std::memory_order_relaxed) ? g_part.load(std::memory_order_relaxed) : 0.0f; }
// The same for a character's step of so many seconds: one far away may have steps as long as at 60 (framefix_move.h, far).
float part_of(Which w, float seconds, float off = 0.001f) { return part(w) > 0 && move::far_turn(seconds, off) ? 1.0f : part(w); }
constexpr float kThirtieth = 1.0f / 30.0f;  // the step that the game takes a frame, twice that frame's length

std::mutex g_turns_lock;  // (characters are updated on several threads)
Turns g_parry_turns{kParryEarly}, g_steer_turns;

// What they did (diagnostics; `framefix`).
struct Seen {
    int attacks = 0, frames = 0, signals = 0;
    std::unordered_map<uintptr_t, double> attackers;  // seen last
    int stops = 0, games_stops = 0;                   // the stick: ours, and what the game alone would have done
    double stopped = 0;
    double wait_time = 0, wait_fell = 0;
    std::unordered_map<uintptr_t, double> waiting;
    double way_time = 0;
    int ways = 0;
    std::unordered_map<uintptr_t, double> walking;
    struct Body {
        double from = 0, took = 0;
        int steps = 0;
    };
    std::unordered_map<uintptr_t, Body> limp;
} g_seen;
std::mutex g_seen_lock;
// The time since `who` was here on the frame before; 0 when they were not.
double since(std::unordered_map<uintptr_t, double>& all, uintptr_t who) {
    const double now = g_clock.load(std::memory_order_relaxed);
    const auto [at, is_new] = all.try_emplace(who, now);
    const double gone = is_new || now - at->second > 0.1 ? 0 : now - at->second;
    at->second = now;
    return gone;
}

// 2D0480, called only by 435CE0 in each frame of a character while its attack can be parried (an animation event, bit
// 36 of its action flags; 1/30 s long in Dark Souls III, not read here): the enemies around get INTERUPT_ParryTiming, and
// the scripts of those that parry throw their dice each time. It is a mark that they read once a frame: below 60 there is no
// second throw to be had by telling them twice.
uint8_t (*g_parry_tell)(uintptr_t chr) = nullptr;
uint8_t hk_parry_tell(uintptr_t chr) {
    bool tells = true;
    if (part(kParry) > 0 && g_faster.load(std::memory_order_relaxed)) {
        const std::lock_guard<std::mutex> lock(g_turns_lock);
        tells = g_parry_turns.due(chr, g_clock.load(std::memory_order_relaxed));
        if (!tells) LOG_FIRST("[fps] Done: enemies did not hear twice in 1/60 s of an attack that can be parried");
    }
    if (FPSU_DIAGNOSTICS) {
        const std::lock_guard<std::mutex> lock(g_seen_lock);
        g_seen.attacks += since(g_seen.attackers, chr) == 0;
        ++g_seen.frames;
        g_seen.signals += tells;
    }
    return tells ? g_parry_tell(chr) : 0;
}

// Diagnostics: `framefix flick N MS` turns the stick itself, for a test without a pad: a second one way, round in MS (60), back.
std::atomic<int> g_flicks_left{0}, g_flick_ms{60};
bool flick(double now, Stick* stick) {
    static double from = 0;
    static bool runs = false;
    const int wanted = g_flicks_left.load(std::memory_order_relaxed);
    if (wanted <= 0) return runs = false;
    if (!runs) from = now;
    runs = true;
    constexpr double kWay = 1.0, kPi = 3.14159265358979;
    const double turn = g_flick_ms.load(std::memory_order_relaxed) / 1000.0;
    const int done = static_cast<int>((now - from) / (kWay + turn));
    if (done >= wanted) {
        g_flicks_left = 0;
        return runs = false;
    }
    const double in = now - from - done * (kWay + turn);
    const double angle = kPi * (done + (in > kWay ? (in - kWay) / turn : 0));
    *stick = {static_cast<float>(std::sin(angle)), 0, static_cast<float>(std::cos(angle)), 0};
    return true;
}

// 3DC390, the player's free run: the stick (xmm8) becomes the way to go. When it points more than 45 degrees away from where
// it did on the frame before (+C0h), there is no way for this frame, and the script lets the character stop and set off anew.
void on_stick_held(core::Regs& r) {
    static StickPast past;  // (only the player has a pad's manipulator)
    Stick* const before = reinterpret_cast<Stick*>(r.rdi + 0xC0);
    Stick now;
    std::memcpy(&now, &r.xmm8, sizeof(now));
    const double clock = g_clock.load(std::memory_order_relaxed);
    if (FPSU_DIAGNOSTICS && flick(clock, &now)) {
        std::memcpy(&r.xmm8, &now, sizeof(now));
        std::memcpy(reinterpret_cast<void*>(r.rbp - 0x60), &now, sizeof(now));
    }
    const Stick games = *before;
    const float step = g_step.load(std::memory_order_relaxed);
    const Stick then = past.before(r.rdi, games, now, clock, step, part(kStick) > 0);
    if (!(then == games)) {
        *before = then;
        LOG_FIRST("[fps] Done: the stick's turn was measured over 1/60 s, not over a frame of %.2f ms", step * 1000);
    }
    if (FPSU_DIAGNOSTICS) {
        static bool stood = false, games_stood = false;
        const bool stands = too_quick(then, now), games_stands = too_quick(games, now);
        const std::lock_guard<std::mutex> lock(g_seen_lock);
        g_seen.stops += stands && !stood;
        g_seen.games_stops += games_stands && !games_stood;
        g_seen.stopped += stands ? step : 0;
        stood = stands;
        games_stood = games_stands;
    }
}

// BE97F0, each frame of an enemy that walks by the navigation mesh. How long it stands aside for another one (+270h) falls
// by 1/30 s a call; its way is the mean of the ways of the last ten calls. In a frame that is longer than the game's the way
// goes in twice or three times.
void on_steer_wait(core::Regs& r) {
    const float p = part_of(kSteer, *reinterpret_cast<const float*>(r.rdi + 0x298));  // (this step's time)
    if (p > 0) {
        r.xmm0.f32[0] -= kThirtieth * p;
        LOG_FIRST("[fps] Done: an enemy stood aside for another one by the clock, %.2f of a step in this frame", p);
        core::jump_rva(r, addr::kSteerWait.rva + addr::kSteerWait.size);
    }
    if (FPSU_DIAGNOSTICS) {
        const std::lock_guard<std::mutex> lock(g_seen_lock);
        const double time = since(g_seen.waiting, r.rdi);
        g_seen.wait_time += time;
        g_seen.wait_fell += time > 0 ? kThirtieth * (p > 0 ? p : 1.0f) : 0;
    }
}
void on_steer_place(core::Regs& r) {
    int times = 1;
    if (part(kSteer) > 0) {
        int* const next = reinterpret_cast<int*>(r.rdi + 0x25C);
        const bool empty = *reinterpret_cast<const int*>(r.rdi + 0x258) == *next;
        {
            const std::lock_guard<std::mutex> lock(g_turns_lock);
            times = g_steer_turns.count(r.rdi, g_clock.load(std::memory_order_relaxed));
        }
        if (empty && !times) times = 1;
        put_ways(reinterpret_cast<float(*)[4]>(r.rdi + 0x40), next, r.xmm7.f32, times - 1);
    }
    if (times != 1) LOG_FIRST("[fps] Done: an enemy's way round others went in %d times in one frame", times);
    if (!times) {
        r.rdx = r.rbp - 0x49;
        core::jump_rva(r, addr::kSteerMean.rva);
    }
    if (FPSU_DIAGNOSTICS) {
        const std::lock_guard<std::mutex> lock(g_seen_lock);
        const double time = since(g_seen.walking, r.rdi);
        g_seen.way_time += time;
        g_seen.ways += time > 0 ? times : 0;
    }
}

// C82510, a body that has just gone limp: its joints' limits come in by +1F8h, 0 to 1, 1/30 more a frame.
void on_limp_step(core::Regs& r) {
    const float p = part_of(kLimp, *reinterpret_cast<const float*>(r.rbx + 0x10C), 0.1f), was = r.xmm0.f32[0];  // (its last step's time)
    if (p > 0) {
        r.xmm0.f32[0] = was + kThirtieth * p;
        LOG_FIRST("[fps] Done: a body goes limp by the clock, %.2f of a step in this frame", p);
        core::jump_rva(r, addr::kLimpStep.rva + addr::kLimpStep.size);
    }
    if (FPSU_DIAGNOSTICS) {
        const std::lock_guard<std::mutex> lock(g_seen_lock);
        const double now = g_clock.load(std::memory_order_relaxed);
        if (was <= 0) g_seen.limp[r.rbx] = {now};
        const auto body = g_seen.limp.find(r.rbx);
        if (body == g_seen.limp.end()) return;
        ++body->second.steps;
        if (was + kThirtieth * (p > 0 ? p : 1.0f) >= 1.0f) {
            body->second.took = now - body->second.from + g_step.load(std::memory_order_relaxed);
        }
    }
}

void put_in(Which w, bool ok) {
    g_fix[w].in = ok;
    if (ok) return;
    g_fix[w].why = core::last_error();
    g_fix[w].on = false;  // (one of its hooks may be in: it then leaves the game's instruction as it is)
}

// ---------------------------------------------------------------- the memory of the enemies' scripts (framefix.h)
bool g_memory_in = false;
std::string g_memory_why;
std::atomic<bool> g_memory_on{true};
struct Memory {
    std::atomic<int> most{0}, cleanings{0}, early{0};
    std::atomic<int64_t> ticks{0}, longest{0};
} g_memory;  // diagnostics
// Lua 5.0 (the game's class DLLua: +28h the state; +20h what all its threads share, +3Ch there the bytes in use).
int in_use(uintptr_t man) {
    const uintptr_t lua = *reinterpret_cast<const uintptr_t*>(man + 0xB8);
    const uintptr_t state = lua ? *reinterpret_cast<const uintptr_t*>(lua + 0x28) : 0;
    const uintptr_t shared = state ? *reinterpret_cast<const uintptr_t*>(state + 0x20) : 0;
    return shared ? *reinterpret_cast<const int*>(shared + 0x3C) : 0;
}
struct GameTime {
    uintptr_t vtable;
    float seconds;
};
void (*g_memory_timer)(uintptr_t man, const GameTime* time, bool now) = nullptr;
void hk_memory_timer(uintptr_t man, const GameTime* time, bool now) {
    const int used = in_use(man);
    if (FPSU_DIAGNOSTICS && used > g_memory.most.load(std::memory_order_relaxed)) g_memory.most = used;
    GameTime frame = *time;
    if (g_memory_on.load(std::memory_order_relaxed)) {
        frame.seconds = memory_step(frame.seconds);
        if (!now && used > kMemoryFull) {
            now = true;
            if (FPSU_DIAGNOSTICS) ++g_memory.early;
            LOG_FIRST("[fps] Done: the enemies' scripts used %.1f MB, and it was cleaned before its time", used / 1048576.0);
        }
    }
    g_memory_timer(man, &frame, now);
}
void (*g_memory_sweep)(uintptr_t work) = nullptr;  // diagnostics: how long it takes
void hk_memory_sweep(uintptr_t work) {
    LARGE_INTEGER from, to;
    QueryPerformanceCounter(&from);
    g_memory_sweep(work);
    QueryPerformanceCounter(&to);
    ++g_memory.cleanings;
    g_memory.ticks += to.QuadPart - from.QuadPart;
    if (to.QuadPart - from.QuadPart > g_memory.longest) g_memory.longest = to.QuadPart - from.QuadPart;
}

std::string told_and_forgotten() {
    const std::lock_guard<std::mutex> lock(g_seen_lock);
    char one[256];
    std::string s;
    std::snprintf(one, sizeof(one), "; %d attacks to parry, %d frames, %d signals; the stick turned too quickly %d times (the game alone: %d), %.1f ms "
                  "in all", g_seen.attacks, g_seen.frames, g_seen.signals, g_seen.stops, g_seen.games_stops, g_seen.stopped * 1000);
    s += one;
    std::snprintf(one, sizeof(one), "; enemies' waits fell %.2f s a second (over %.2f s), %.1f ways a second (over %.1f s)",
                  g_seen.wait_time > 0 ? g_seen.wait_fell / g_seen.wait_time : 0, g_seen.wait_time,
                  g_seen.way_time > 0 ? g_seen.ways / g_seen.way_time : 0, g_seen.way_time);
    s += one;
    s += "; bodies limp after (s/steps):";
    for (const auto& [who, body] : g_seen.limp) {
        std::snprintf(one, sizeof(one), body.took > 0 ? " %.3f/%d" : " not yet, %.3f/%d",
                      body.took > 0 ? body.took : g_clock.load() - body.from, body.steps);
        s += one;
    }
    g_seen = {};
    return s;
}

bool g_wanted = true;  // the hidden key FrameFixes

// Diagnostics.
constexpr int kFirstFrames = 12;
std::atomic<int> g_log_frames{0};

void log_flight(const Bullet& b, float dt, float force) {
    if (g_log_frames.load() <= 0) return;
    g_log_frames.fetch_sub(1);
    LOG_INFO("[barrel] %d %p: age %.4f, frame %.5f s, place %.3f %.3f %.3f, speed %.3f %.3f %.3f, flown %.3f, force %.4f along "
             "%.3f %.3f %.3f", b.row(), static_cast<const void*>(&b), b.age(), dt, b.place()[0], b.place()[1], b.place()[2],
             b.speed()[0], b.speed()[1], b.speed()[2], b.flown(), force, b.at<float>(0xAA0), b.at<float>(0xAA4), b.at<float>(0xAA8));
}

// The bullet's step: xmm2 is the force that is about to be added to the speed, xmm10 the frame's length in seconds.
void on_bullet_force(core::Regs& r) {
    const float dt = r.xmm10.f32[0];
    if (g_force_on.load(std::memory_order_relaxed)) {
        if (r.xmm2.f32[0] != 0) LOG_FIRST("[fps] Done: the outside force on a shot counts for its frame, %.2f of the game's", dt * 60.0f);
        r.xmm2.f32[0] *= dt * 60.0f;
    }
    if (FPSU_DIAGNOSTICS) log_flight(*reinterpret_cast<const Bullet*>(r.rbx), dt, r.xmm2.f32[0]);
}

// Diagnostics: a bullet goes to its next state: 3 it explodes, 4 it ends. Who says so tells what it met.
void (*g_bullet_state)(Bullet* b, int state) = nullptr;
void hk_bullet_state(Bullet* b, int state) {
    const int row = b->row();
    if (row / 100 == 42102 && g_log_barrels.load() > 0) {  // (all that a Warhawk throws: 4210220, 4210221 the barrel)
        const uintptr_t from = reinterpret_cast<uintptr_t>(_ReturnAddress()) - core::image();
        const char* what = from >= 0x398BB0 && from < 0x398DB0   ? "a character"
                           : from >= 0x398DB0 && from < 0x398FA0 ? "an object"
                           : from >= 0x398FA0 && from < 0x399140 ? "the map"
                           : from >= 0x399140 && from < 0x3991F0 ? "another bullet"
                                                                 : "its own time";
        LOG_INFO("[barrel] %d %p: state %d by %s (%zX) at age %.4f, place %.3f %.3f %.3f, speed %.3f %.3f %.3f, flown %.3f", row,
                 static_cast<void*>(b), state, what, static_cast<size_t>(from), b->age(), b->place()[0], b->place()[1], b->place()[2],
                 b->speed()[0], b->speed()[1], b->speed()[2], b->flown());
        g_log_barrels.fetch_sub(1);
        g_log_frames.store(kFirstFrames);
    }
    g_bullet_state(b, state);
}

// The callers of the function we stand in, as addresses in the game (diagnostics).
std::string callers() {
    void* stack[16] = {};
    const int n = RtlCaptureStackBackTrace(2, 16, stack, nullptr);
    std::string text;
    for (int i = 0; i < n; ++i) {
        const uintptr_t rva = reinterpret_cast<uintptr_t>(stack[i]) - core::image();
        char one[16];
        if (rva >= 0x5000000) continue;
        std::snprintf(one, sizeof(one), " %zX", static_cast<size_t>(rva));
        text += one;
    }
    return text;
}

// Diagnostics: every shot that begins, and its first frames.
Bullet* (*g_bullet_take)(void* pool) = nullptr;
Bullet* hk_bullet_take(void* pool) {
    Bullet* const b = g_bullet_take(pool);
    if (g_log_barrels.load() > 0) LOG_INFO("[barrel] shot %p begins, code%s", static_cast<void*>(b), callers().c_str());
    return b;
}
uint64_t (*g_bullet_fly)(void* state, Bullet* b, float dt) = nullptr;
uint64_t hk_bullet_fly(void* state, Bullet* b, float dt) {
    if (g_log_barrels.load() > 0 && b->row() / 100 == 42102 && b->age() < 0.05f) {
        LOG_INFO("[barrel] %d %p: flies, age %.4f, frame %.5f s, place %.3f %.3f %.3f", b->row(), static_cast<void*>(b), b->age(), dt,
                 b->place()[0], b->place()[1], b->place()[2]);
    }
    return g_bullet_fly(state, b, dt);
}

// Diagnostics: an object breaks (the barrel in the Warhawk's claws is one: AEG217_063): by whom, and through which code.
using AssetBreak = void (*)(void* geom, const float* at, bool, bool, bool, bool, bool, uint64_t by, bool);
AssetBreak g_asset_break = nullptr;
void hk_asset_break(void* geom, const float* at, bool a, bool b, bool c, bool d, bool e, uint64_t by, bool f) {
    if (g_log_barrels.load() > 0) {
        LOG_INFO("[barrel] object %p breaks at %.3f %.3f %.3f, by %llX, code%s", geom, at[0], at[1], at[2],
                 static_cast<unsigned long long>(by), callers().c_str());
        g_log_barrels.fetch_sub(1);
    }
    g_asset_break(geom, at, a, b, c, d, e, by, f);
}

}  // namespace

void set_on(bool yes) { g_wanted = yes; }

void tick(float step, float waits) {
    g_part.store(g_pace.tick(step, waits), std::memory_order_relaxed);
    move::tick(g_part.load(std::memory_order_relaxed), g_pace.step());
    g_faster.store(g_pace.rate() == Pace::Rate::Faster, std::memory_order_relaxed);
    g_step.store(g_pace.step(), std::memory_order_relaxed);
    g_clock.store(g_pace.clock(), std::memory_order_relaxed);
    look::tick(g_part.load(std::memory_order_relaxed), g_pace.clock(), g_pace.step(), g_faster.load(std::memory_order_relaxed));
}

void early() {
    if (!g_wanted) return;
    g_parry_tell = reinterpret_cast<decltype(g_parry_tell)>(addr::detour(addr::kParryTell, reinterpret_cast<void*>(&hk_parry_tell)));
    put_in(kParry, g_parry_tell != nullptr);
    put_in(kStick, addr::mid_hook(addr::kStickHeld, &on_stick_held));
    put_in(kSteer, addr::mid_hook(addr::kSteerWait, &on_steer_wait) && addr::kSteerMean.rva && addr::mid_hook(addr::kSteerPlace, &on_steer_place));
    put_in(kLimp, addr::mid_hook(addr::kLimpStep, &on_limp_step));
    move::early();
    g_memory_timer = reinterpret_cast<decltype(g_memory_timer)>(
        addr::detour(addr::kAiMemoryTimer, reinterpret_cast<void*>(&hk_memory_timer)));
    g_memory_in = g_memory_timer != nullptr;
    if (!g_memory_in) g_memory_why = core::last_error();
    if (FPSU_DIAGNOSTICS) {
        g_memory_sweep = reinterpret_cast<decltype(g_memory_sweep)>(
            addr::detour(addr::kAiMemorySweep, reinterpret_cast<void*>(&hk_memory_sweep)));
    }
    g_force_in = addr::mid_hook(addr::kBulletForce, &on_bullet_force);
    if (!g_force_in) g_force_why = core::last_error();
    g_wait_frames = reinterpret_cast<decltype(g_wait_frames)>(
        addr::detour(addr::kWaitRealFrames, reinterpret_cast<void*>(&hk_wait_frames)));
    g_waits_in = g_wait_frames != nullptr;
    if (g_waits_in) {
        g_wait_random = reinterpret_cast<decltype(g_wait_random)>(
            addr::detour(addr::kWaitRandomFrames, reinterpret_cast<void*>(&hk_wait_random)));
        g_waits_in = g_wait_random != nullptr;
    }
    if (!g_waits_in) g_waits_why = core::last_error();
    g_effect_answer = reinterpret_cast<decltype(g_effect_answer)>(
        addr::detour(addr::kEffectAnswer, reinterpret_cast<void*>(&hk_effect_answer)));
    g_race_in = g_effect_answer != nullptr;
    if (!g_race_in) g_race_why = core::last_error();
    look::early();
}

void report() {
    if (!g_wanted) {
        LOG_INFO("[fps] FrameFixes = false: what the game counts in frames stays so");
        return;
    }
    for (const Fix& f : g_fix) {
        if (f.in) {
            LOG_INFO("[fps] Ready: %s", f.what);
        } else {
            LOG_ERROR("[fps] What the game counts in frames: `%s` is NOT mended: %s", f.name, f.why.c_str());
        }
    }
    look::report();
    if (g_memory_in) {
        LOG_INFO("[fps] Ready: The memory of the enemies' scripts is cleaned after as many frames as at 60 a second");
    } else {
        LOG_ERROR("[fps] The memory of the enemies' scripts can run full at a high frame rate, NOT mended: %s", g_memory_why.c_str());
    }
    move::report();
    if (g_race_in) {
        LOG_INFO("[fps] Ready: The Warhawks' barrel leaves the claws before the scripts take it away");
    } else {
        LOG_ERROR("[fps] The Warhawks' throw is NOT mended: %s", g_race_why.c_str());
    }
    if (g_force_in) {
        LOG_INFO("[fps] Ready: The Warhawks' barrel: its outside force counts in seconds");
    } else {
        LOG_ERROR("[fps] The Warhawks' barrel is NOT mended: %s", g_force_why.c_str());
    }
    if (g_waits_in) {
        LOG_INFO("[fps] Ready: The scripts' waits of %d frames and more count in seconds, above 60 frames a second those of %d and more",
                 kFirstTimed, kFirstLongWait);
    } else {
        LOG_ERROR("[fps] The scripts' waits in frames are NOT mended: %s", g_waits_why.c_str());
    }
}

bool command(const char* line, char* reply, unsigned size) {
    if (!FPSU_DIAGNOSTICS) return false;
    int n = 0;
    if (std::strncmp(line, "framefix", 8) == 0 && (!line[8] || line[8] == ' ')) {
        char key[32] = "", value[32] = "";
        int ms = 60;
        const int words = std::sscanf(line + 8, "%31s %31s %d", key, value, &ms);
        if (words >= 1 && std::strcmp(key, "flick") == 0) {
            g_flick_ms = (std::min)((std::max)(ms, 1), 1000);
            g_flicks_left = words >= 2 ? std::atoi(value) : 10;
            std::snprintf(reply, size, "framefix: the stick turns by itself, %d times in %d ms", g_flicks_left.load(), g_flick_ms.load());
            return true;
        }
        for (Fix& f : g_fix) {
            if (words == 2 && f.in && (std::strcmp(key, f.name) == 0 || std::strcmp(key, "all") == 0)) f.on = std::atoi(value) != 0;
        }
        if (words == 2) look::turn(key, std::atoi(value) != 0);
        if (words == 2) move::turn(key, std::atoi(value) != 0);
        std::string s = "framefix:";
        for (const Fix& f : g_fix) s += std::string(" ") + f.name + (f.in ? f.on ? "=on" : "=off" : "=NOT-IN");
        char one[64];
        std::snprintf(one, sizeof(one), "; a frame is %.2f of the game's", g_part.load());
        s += one + told_and_forgotten() + ";" + look::told_and_forgotten();
        s += ";" + move::told_and_forgotten();
        LOG_INFO("[fps] %s", s.c_str());
        std::snprintf(reply, size, "%s", s.c_str());
        return true;
    }
    if (std::strncmp(line, "scriptmem", 9) == 0) {
        if (std::sscanf(line + 9, "%d", &n) == 1) g_memory_on = n != 0;
        LARGE_INTEGER second;
        QueryPerformanceFrequency(&second);
        const int times = g_memory.cleanings.exchange(0);
        const double ms = 1000.0 / static_cast<double>(second.QuadPart);
        const double all = static_cast<double>(g_memory.ticks.exchange(0)) * ms, longest = static_cast<double>(g_memory.longest.exchange(0)) * ms;
        std::snprintf(reply, size, "scriptmem: %s; most in use %.2f MB, cleaned %d times (%d before its time), %.2f ms each, the longest %.2f ms",
                      !g_memory_in ? "NOT in" : g_memory_on ? "mended" : "as the game has it", g_memory.most.exchange(0) / 1048576.0, times,
                      g_memory.early.exchange(0), times ? all / times : 0.0, longest);
        LOG_INFO("[fps] %s", reply);
        return true;
    }
    if (std::sscanf(line, "barrellog %d", &n) == 1) {
        if (!g_bullet_state) {
            g_bullet_state = reinterpret_cast<decltype(g_bullet_state)>(
                addr::detour(addr::kBulletState, reinterpret_cast<void*>(&hk_bullet_state)));
        }
        if (!g_asset_break) {
            g_asset_break = reinterpret_cast<AssetBreak>(addr::detour(addr::kAssetBreak, reinterpret_cast<void*>(&hk_asset_break)));
        }
        if (!g_bullet_take) {
            g_bullet_take = reinterpret_cast<decltype(g_bullet_take)>(addr::detour(addr::kBulletTake, reinterpret_cast<void*>(&hk_bullet_take)));
        }
        if (!g_bullet_fly) {
            g_bullet_fly = reinterpret_cast<decltype(g_bullet_fly)>(addr::detour(addr::kBulletFly, reinterpret_cast<void*>(&hk_bullet_fly)));
        }
        g_log_barrels = n;
        g_log_frames = n > 0 ? kFirstFrames : 0;
        std::snprintf(reply, size, "barrellog: %s, the next %d", g_bullet_state && g_asset_break && g_bullet_take && g_bullet_fly ? "in" : core::last_error(), n);
        return true;
    }
    if (std::sscanf(line, "barrel %d", &n) == 1) {
        g_force_on = g_race_on = n != 0;
        std::snprintf(reply, size, "barrel: %s", !g_force_in || !g_race_in ? "NOT in" : n ? "mended" : "as the game has it");
        return true;
    }
    return false;
}

}  // namespace framefix
