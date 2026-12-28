// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what the game counts in frames, counted at any rate as it does at 60 (framefix.cpp). Without the game, so that
// the offline test (tests/er_frames_test.h) runs this very code.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <unordered_map>

namespace framefix {

constexpr float kGameFrame = 1.0f / 60.0f;  // the frame the game's numbers are meant for

// The memory of the enemies' scripts: by how much the half second to its next cleaning falls in a frame, and from how many
// bytes on it does not wait for that. What fills it goes by the frame.
constexpr int kMemoryFull = 6 << 20;
inline float memory_step(float step) { return step > kGameFrame ? step : kGameFrame; }  // (also for one that is no number)

// How much of one of the game's own frames is this one? The step that the game takes (its flipper, E85F20) is the mean of
// its last 16 frames, and never more than 1/20 s: one long frame shows in it for 16.
class Pace {
public:
    enum class Rate : uint8_t { Games, Faster, Slower };

    // step: the time the game takes for this frame; waits: the frame time it waits for (from MaxFPS).
    // 0: the game's own counting is right. So it is from 55 to 65 frames a second, where it is off by a tenth at most: a PC
    // that wavers round 60 is left alone. What the PC really does decides, not the cap; but under a cap of 60 or less no
    // frame is taken for a short one.
    float tick(float step, float waits) {
        if (!(step > 0.0f) || step > 0.25f) step = kGameFrame;
        clock_ += step;
        step_ = step;
        const bool can_be_short = waits < kGameFrame - 0.0001f;
        Rate now = rate_;
        if (rate_ == Rate::Games) {
            now = step > 1.0f / 54.5f ? Rate::Slower : can_be_short && step < 1.0f / 65.5f ? Rate::Faster : Rate::Games;
        } else if (rate_ == Rate::Slower) {
            if (step < 1.0f / 58.0f) now = Rate::Games;
        } else if (!can_be_short) {
            rate_ = now = Rate::Games;
        } else if (step > 1.0f / 62.0f) {
            now = Rate::Games;
        }
        frames_ = now == rate_ ? 0 : now == next_ ? frames_ + 1 : 1;
        next_ = now;
        if (frames_ >= kSettled) {
            rate_ = now;
            frames_ = 0;
        }
        return rate_ == Rate::Games ? 0.0f : (std::min)(step, 0.05f) / kGameFrame;
    }
    Rate rate() const { return rate_; }
    double clock() const { return clock_; }  // the frames' time so far, seconds
    float step() const { return step_; }

private:
    static constexpr int kSettled = 40;  // so many frames in a row: more than two long ones can show in
    Rate rate_ = Rate::Games, next_ = Rate::Games;
    int frames_ = 0;
    float step_ = kGameFrame;
    double clock_ = 0;
};

// What the game does once a frame for each of many (an enemy, an attacker): how many times it would have done it at 60 since
// the last time it was asked. The first time at once. At most three: a frame counts as 1/20 s. `early`: a frame that ends so much
// before the time is up counts too, and the next time is up when it would have been.
class Turns {
public:
    explicit Turns(double early = 0.001) : early_(early) {}
    int count(uintptr_t who, double now) {
        if (turns_.size() > 1024) {
            for (auto t = turns_.begin(); t != turns_.end();) t = now - t->second.seen > 1.0 ? turns_.erase(t) : std::next(t);
        }
        Turn& t = turns_[who];
        if (now - t.seen > 0.1 || t.seen > now) t.next = now;  // (new, or it has not been asked for a while)
        t.seen = now;
        int times = 0;
        for (; times < 3 && now >= t.next - early_; ++times) t.next += kGameFrame;
        if (now >= t.next - early_) t.next = now + kGameFrame;  // (more than three: those are not made up for)
        return times;
    }
    bool due(uintptr_t who, double now) { return count(who, now) > 0; }

private:
    struct Turn {
        double next = 0, seen = -1;
    };
    double early_;
    std::unordered_map<uintptr_t, Turn> turns_;
};
// The signals of an attack that can be parried. If it can for 1/30 s, that is three frames at 60, the first and the last in part. Above
// 60 the first frame that counts often begins later in that time, and with 0.001 the third signal came after its end: 2.66 on the mean
// of the rates from 70 to 300. Now 2.98, and as near for longer ones. (Less than a frame of 120, or that one would have more than 60
// has. So nothing changes at 120 itself: 2.75 to 2.92, by how even the frames are.)
constexpr double kParryEarly = 0.007;

// The beat of 60 a second: does this frame have one? Every frame as long as the game's own (but for the clock's jitter) or longer
// has exactly one, so at 60 frames a second and below the beats are the frames.
class Beat {
public:
    static bool shorter(float step) { return step < 1.0f / 63.0f; }
    bool frame(float step) {
        since_ += step;
        if (shorter(step) && since_ < kGameFrame - kEarly && begun_) return false;
        since_ = (std::min)((std::max)(since_ - kGameFrame, -kEarly), kGameFrame);  // (what is left over, or was too early)
        begun_ = true;
        return true;
    }

private:
    static constexpr float kEarly = 0.001f;
    float since_ = 0;
    bool begun_ = false;
};

// The characters that the game updates in one of `every` frames only (its rate): number n of its set has its turn where the
// frames' count leaves the same rest as n, and gets that frame's time so many times over. Counted in beats instead, the turns
// lie as far apart as at 60 frames a second, and each step is the time that has gone by since the turn before: all together
// they are the time itself. (Not a due time for each, as in Turns: by their numbers the game shares them out over the frames,
// and after a load they would all be due in the same one.)
class FarTurns {
public:
    // Asked before each character in the pass over them all; `frame` is the game's count, another one in the next pass, and
    // `step` the time that the pass was given. (Without time, while the game stands still, its frames are the beats.)
    void pass(uint32_t frame, float step) {
        if (begun_ && frame == frame_) return;
        begun_ = true;
        frame_ = frame;
        if (step > 0.0f) {
            clock_ += step;
            short_now_ = Beat::shorter(step);
            beat_now_ = beat_.frame(step);
        } else {
            beat_now_ = true;
            if (short_now_) ours_ = count_ + 1;
        }
        if (beat_now_) {
            when_[++count_ % kHeld] = clock_;
        } else {
            ours_ = count_ + 1;
        }
    }
    bool now(uint32_t place, uint32_t every) const { return beat_now_ && place % every == count_ % every; }
    // The time since the turn before. 0: the game's own number holds, for every frame since then has had a beat (60 frames a
    // second or fewer), or it is not known yet.
    float step(uint32_t every) const {
        if (every >= kHeld || count_ <= every || !ours_ || count_ - ours_ >= every) return 0.0f;
        return static_cast<float>(when_[count_ % kHeld] - when_[(count_ - every) % kHeld]);
    }

private:
    static constexpr uint32_t kHeld = 64;
    Beat beat_;
    double clock_ = 0, when_[kHeld] = {};
    uint32_t frame_ = 0, count_ = 0, ours_ = 0;  // ours_: the beat that the last frame without one waited for
    bool begun_ = false, beat_now_ = false, short_now_ = false;
};

// An enemy's last ways: a ring of 30 places, `next` the one that the game fills next. This frame's way goes in so many times
// before the game puts it in itself.
inline void put_ways(float (*places)[4], int* next, const float (&way)[4], int times) {
    for (; times > 0; --times) {
        std::copy(way, way + 4, places[*next]);
        *next = (*next + 1) % 30;
    }
}

// A script's wait for so many frames, in seconds instead? From half a second on it is a time: an animation, a light or a fade
// goes on meanwhile. The shorter ones (5 and 10 frames) leave the game its frames for a warp, or for a script that begins
// anew: never fewer of them than it asks for, so they are seconds only where the game is faster than its numbers.
constexpr int kFirstTimed = 30, kFirstLongWait = 5;  // (below 5: "the next frame" and its like)
inline bool waits_in_seconds(int frames, bool faster) { return frames >= (faster ? kFirstLongWait : kFirstTimed); }

struct Stick {
    float x = 0, y = 0, z = 0, w = 0;
    bool rests() const { return x * x + y * y + z * z <= 0; }
    bool operator==(const Stick& o) const { return x == o.x && y == o.y && z == o.z && w == o.w; }
};
inline float cosine(const Stick& a, const Stick& b) {  // of the angle between two that are not at rest
    const float ways = std::sqrt((a.x * a.x + a.y * a.y + a.z * a.z) * (b.x * b.x + b.y * b.y + b.z * b.z));
    return (std::min)((std::max)((a.x * b.x + a.y * b.y + a.z * b.z) / ways, -1.0f), 1.0f);
}
// More than 45 degrees apart: the game lets the character go nowhere for a frame.
inline bool too_quick(const Stick& a, const Stick& b) { return !a.rests() && !b.rests() && cosine(a, b) < 0.70710678f; }

// Where the pad's stick was one of the game's frames ago. In a frame longer than that nothing is known of the time between: it
// has turned evenly, and if a sixtieth's share of that is no quick turn, then there was none.
class StickPast {
public:
    // games: the stick as the game has kept it from its last frame. Gives what the one of now is held against.
    // Not where the stick was at rest then: at rest on the frame before is enough for the game to wait a frame, and a longer
    // wait would only be felt as a slower answer.
    Stick before(uintptr_t who, const Stick& games, const Stick& now, double clock, float step, bool mend) {
        // (Locked on, another function keeps the stick: then what we know ends there.)
        if (who != who_ || !count_ || !(held_[(count_ - 1) % kHeld] == games)) {
            who_ = who;
            count_ = 0;
            keep(games, clock - step);
        }
        Stick then = games;
        if (mend && step > kGameFrame + 0.0002f) {
            if (too_quick(games, now) && std::acos(cosine(games, now)) * kGameFrame / step <= 0.78539816f) then = now;
        } else if (mend && !games.rests()) {
            // (Between two of what we know: at 144 the nearest one alone is 14 ms old, and a turn in 60 ms got away.)
            const double at = clock - kGameFrame;
            double newer = clock - step;
            for (unsigned back = 2; back <= (std::min)(count_, kHeld) && newer > at + 0.0005; ++back) {
                const Stick& older = held_[(count_ - back) % kHeld];
                const double when = when_[(count_ - back) % kHeld];
                if (older.rests()) break;
                const float share = when < at ? static_cast<float>((newer - at) / (newer - when)) : 1.0f;
                then = {then.x + (older.x - then.x) * share, then.y + (older.y - then.y) * share,
                        then.z + (older.z - then.z) * share, then.w + (older.w - then.w) * share};
                newer = when;
            }
            if (then.rests()) then = games;
        }
        keep(now, clock);
        return then;
    }

private:
    void keep(const Stick& s, double at) {
        held_[count_ % kHeld] = s;
        when_[count_ % kHeld] = at;
        ++count_;
    }
    static constexpr unsigned kHeld = 64;
    Stick held_[kHeld];
    double when_[kHeld] = {};
    unsigned count_ = 0;
    uintptr_t who_ = 0;
};

// ---------------------------------------------------------------- the picture and the interface (framefix_look.cpp)
// A whole number that goes by `a_frame` in each of the game's own frames, for the frame from `before` to `clock`: as fast, spread
// over the frames there are.
inline int spread(int a_frame, double clock, double before) {
    const double a_second = a_frame * 60.0;
    return static_cast<int>(std::floor(clock * a_second) - std::floor(before * a_second));
}
// The time played: the game adds each frame's whole milliseconds and forgets the rest, so that a second has 960 of them at 60
// frames, 864 at 144 and 720 at 360. As at 60, whatever the frame, with what is left over kept for the next one.
class TimePlayed {
public:
    int frame(float seconds) {
        rest_ += seconds * 960.0;
        const int whole = static_cast<int>(rest_);
        rest_ -= whole;
        return whole;
    }

private:
    double rest_ = 0;
};
// The share of the way that the game goes a frame, for a frame of this length.
inline float share_for(float share, float part) { return share < 1.0f ? 1.0f - std::pow(1.0f - share, part) : share; }
// `part` without the jumps from frame to frame: what goes by it goes as far in all. 1 while the game counts by itself.
inline float evened(float before, float part) { return part > 0 ? before + (part - before) / 16 : 1.0f; }

// A gauge's points in one of the game's frames, and where they take it (8C0F90, which goes past its goal on the way down and
// leaves the rest to its caller).
inline int gauge_points(int most, float rate) { return (std::max)(1, static_cast<int>(static_cast<float>(most) * rate * kGameFrame)); }
inline int gauge_moved(int now, int goal, int most, int points) {
    return now < goal ? (std::min)(now + points, (std::min)(goal, most)) : now > goal ? (std::max)(now - points, (std::min)(goal, 0)) : now;
}

// The rune counter goes a ninth of the way a frame, at least 1. `first`: the step that the game takes for its one frame, of
// `left` to go. The steps of `frames` of its own frames together.
inline int rune_steps(int left, int first, int frames) {
    int all = 0;
    for (int step = first; frames > 0 && left; --frames) {
        all += step;
        left -= step;
        step = left / 9 ? left / 9 : left > 0 ? 1 : -1;
    }
    return all;
}

// Does a trail take a point in this frame? Its last one is `since` old, and it wants one when that is more than `before`. The
// game asks 60 times a second; so here, once between two of the lines that lie 1/60 s apart.
inline bool trail_takes(double now, float since, float before) {
    const double lines = std::floor(now * 60.0) - std::floor((now - since) * 60.0);
    return lines >= (before > 0 ? std::floor(before * 60.0) + 1 : 1);
}

}  // namespace framefix
