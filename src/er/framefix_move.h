// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what the game counts in frames instead of seconds in how characters move, in the camera behind the player and in
// fights (the rest: framefix.h, framefix_look.h). Each is as the game has it at 60 frames a second, and its own code runs while
// the game does run at 60, or near it (framebeat.h).
//
//   slide   Where a slope ends, what is left of the slide is multiplied by 0.65 a frame until it is under 0.1 m/s: from 5 m/s
//           0.15 s and 0.15 m at 60 frames a second, a quarter of that at 240.
//   rest    A body that has come less than 0.35 mm in each of two frames is at rest, and its slide begins anew from nothing. On
//           a slope of 50 degrees, from where on all slide, the first frame's way is 6.4 mm at 60, 0.40 at 240 and 0.33 at 265:
//           from 258 frames a second on (295 on the steepest) one that has come to a stop there never begins to slide. So it is
//           asked after each 1/60 s, for the way since then: a body may tremble as much as at 60, and is at rest as late.
//   hips    A body stands lower or higher for its feet on stairs and slopes. The way there goes by the time, but by no less
//           than 1/60 s a frame: 90% of it take 0.75 s at 60, 0.19 s at 240. Its way back is a little too quick as well. Below
//           60 the game counts right down to 15.
//   camera  It follows the player by a tenth of the way a frame, up and down by 3%, its distance by 40%; and the angle,
//           the height and the distance that an area or a fight asks for come in by 5% a frame. Where it stays behind while the player
//           falls to their death, it still goes a tenth of the way across a frame. All of it twice as fast at 120.
//   lock    The same for the lock-on's three ranges in an area with ranges of its own, by a tenth.
//   rehit   An attack that stays (breath, poison, a burning floor) leaves its target alone for a time and hits again on the
//           frame after that. Where the time is no whole number of 1/60 s the hits came sooner: every 0.07 s is every 5th
//           frame at 60, 12 hits a second, and 14 at 240. A short time ends on the nearest frame, a longer one on the
//           first frame that is not before 60's: a cloud of 3 s that hits every 0.3 s must not hit once more than at 60.
//   dodge   In a roll, and from the moment that something throws the player down until long after, nothing can hit them. That is an
//           event of the animation, from one time to another, and it lasts until the end of the first frame that begins after it:
//           one to two frames longer than written, 25 ms at 60 frames a second and 6 at 240 on the average. So a roll's 0.433 s
//           are 0.458 at 60 and 0.440 at 240. It holds a frame of 60 less this one longer now, 0.452 at 240, never less than
//           60's shortest nor more than its longest, for every player, a friend or an invader in this game too. It is asked of the animation that plays: nothing is left of it in the next one, as at 60.
//   zoom    The telescope and the aim zoom by a step a frame for as long as the button is held: all the way in 0.33 s at 60, in
//           0.08 s at 240. A single notch of the wheel is a whole step at any rate.
//   aim     Aiming a bow and looking through the telescope take the mouse for a stick: how far it went in this frame, times a
//           speed, times the frame's time. The same movement of the hand turns half as far at 120, a quarter at 240, and half as
//           far again at 40. (The camera behind the player takes it as it is, right at any rate.)
//   target  A flick of the mouse changes the target of the lock-on if it goes far enough in one frame: four times as fast a
//           flick at 240.
//   drain   An effect whose row in the game's data says "every 0 seconds" acts in every frame. Four Guardian Golems are weakened
//           by one: 1% of their health in each frame of a second. 60% at 60 frames a second, and dead from 100 on. (Not mended
//           below 60. Effects that only hand on another effect stay as they are: that one lasts for a single frame.)
//   far     Enemies far away, and those out of sight, are updated in one of 30 frames, with 30 times that frame's time: half a
//           second in one step at 60 frames a second, an eighth at 240. So long a step takes a body another way. In Dark Souls
//           III, whose code for it is the same, a soldier stands 5 cm too deep in a wall. Havok pushes a body out in its first
//           step, and the ground does not hold it as long as it is in the wall: at 80 to 95 frames a second it fell through the
//           floor to its death at each rest, at 60 never. There half a second is just enough. Elden Ring pushes four times as
//           fast (C5D1DD: 4 a second, not 1), so that a quarter is, which is 120 frames a second; nobody has seen it here. The
//           game's places were only ever tried with steps of half a second, so they are as long as that above 60: the turns go
//           by the beat. Only the rate of 30: the others (2 and 5) are for enemies in the picture, whose steps get shorter and
//           smoother with more frames. Not the co-op's enemies that another player's game moves: they cannot fall.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>

namespace framefix::move {

void early();
// The game's frame, on its main thread. part: how much of one of the game's own frames it is, 0: the game counts right by
// itself (Pace); step: its time, seconds.
void tick(float part, float step);
void report();
// Diagnostics, for `framefix`: turns the one of this name (or "all") off and on; its state and what it did since the last time.
void turn(const char* name, bool on);
std::string told_and_forgotten();
// `seconds`, the time that a character's step was given: is it one of a far character whose turns go by the beat? Then it is as
// long as at 60 frames a second, and what the game does once a step is right as it is. `off`: the share it may differ by; a step
// before this one is a frame longer or shorter.
bool far_turn(float seconds, float off = 0.001f);

// ---------------------------------------------------------------- the numbers, without the game (for the offline test)
// What the game multiplies by a frame, and the share of the way that it goes a frame, for so much of one of its frames.
inline float kept(float factor, float part) { return factor > 0.0f && factor < 1.0f ? std::pow(factor, part) : factor; }
inline float share_of(float share, float part) { return share > 0.0f && share < 1.0f ? 1.0f - std::pow(1.0f - share, part) : share; }

// The time after which an attack that stays hits the same one again: the time to give for as many hits as at 60. Most are whole
// frames of 60 and stay the game's own: they end on the first frame that is not before 60's, and one as long as the shot itself
// lives (0.1 s both) must never end before the shot, or what is to hit once hits twice. One that is no whole number of frames ends
// as long after it as 60 frames a second make it: a short one on the frame nearest to that (a whole frame is a sixth of 0.083 s at
// 75), a long one on the first not before it (any less, and a cloud of ten such times hits an eleventh time).
inline float whole_frames(float seconds, float step) {
    const float meant = std::ceil(seconds * 60.0f - 0.01f) / 60.0f;
    if (meant - seconds < 0.0005f) return seconds;  // (also one of next to nothing)
    return (std::max)(meant - (meant < 0.09f ? 0.49f : 0.01f) * step, 0.001f);  // (above 0: at least one frame; 0.01: the sums are not exact)
}

// An animation came from `before` to `now` in this frame, `part` of one of the game's own. An event holds in the frames that begin
// before its end, so until one to two frames after it, by where the frames happen to lie. What the game's test is to be given for
// `before`: it holds a frame of 60 less this one longer. On the mean it then ends half of that before 60's end by the animation's
// clock, and lasts half of it longer than at 60 from the first protected frame: between the two, and inside what 60 gives. Seen in
// the game, a roll's 0.433 s from its first protected frame: at 60 0.433 or 0.450, at 240 0.435 by the game alone, 0.446 to 0.450 so.
// (The first frame of an animation, and one that begins anew, have nothing before them.)
inline float begun_as_at_60(float before, float now, float part) {
    const float way = now - before;
    return part > 0.0f && part < 1.0f && before > 0.0f && way > 0.0f ? before - (way / part - way) : before;
}

// Has a sixtieth of a second become full in this step, which ends at `clock`? Every such line lies in one step, however long each is.
inline bool full_frame(double clock, float seconds) { return std::floor(clock * 60.0) != std::floor((clock - seconds) * 60.0); }

// Where the bodies that slide, or would like to, were at the last such line.
class RestPlaces {
public:
    // The square of the way since then. (Not known: far enough for one that moves, as a body that has only begun to.)
    float way(uintptr_t who, const float (&now)[3]) {
        if (places_.size() > 512) places_.clear();
        const auto [at, first] = places_.try_emplace(who);
        Place& then = at->second;
        const float x = now[0] - then.x, y = now[1] - then.y, z = now[2] - then.z;
        then = {now[0], now[1], now[2]};
        return first ? 1.0f : x * x + y * y + z * z;
    }

private:
    struct Place {
        float x = 0, y = 0, z = 0;
    };
    std::unordered_map<uintptr_t, Place> places_;
};

// A step a frame while a button is held: the first at once, the others by the time. The wheel is held for one frame a notch.
class Held {
public:
    float steps(bool now, float part) {
        const float give = !now ? 0.0f : held_ && part > 0.0f ? part : 1.0f;
        held_ = now;
        return give;
    }

private:
    bool held_ = false;
};

// What came in within the last sixtieth of a second, whatever the frames: as much as one of the game's own frames would get.
// (Not one frame's, made larger: a mouse that reports 125 times a second has nothing at all to say in every other frame at 240.)
class Lately {
public:
    void clear() { count_ = 0; }
    // This frame's way and time in, the last sixtieth's way out.
    void add(float& x, float& y, float seconds) {
        for (int i = (std::min)(count_, kFrames - 1); i > 0; --i) frames_[i] = frames_[i - 1];
        frames_[0] = {x, y, seconds};
        count_ = (std::min)(count_ + 1, kFrames);
        x = y = 0.0f;
        float left = 1.0f / 60.0f;
        for (int i = 0; i < count_ && left > 0.0001f; ++i) {
            const Frame& f = frames_[i];
            const float part = f.seconds > left ? left / f.seconds : 1.0f;
            x += f.x * part;
            y += f.y * part;
            left -= f.seconds;
        }
    }

private:
    static constexpr int kFrames = 32;
    struct Frame {
        float x, y, seconds;
    } frames_[kFrames] = {};
    int count_ = 0;
};

}  // namespace framefix::move
