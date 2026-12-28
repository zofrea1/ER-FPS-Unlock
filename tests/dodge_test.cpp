// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
//
// The offline test of `dodge` (src/er/framefix_move.h). A roll or a fall protects from its first frame on as long as at 60 on the mean,
// or a little less, never more: at every rate, for every end that a player's animations have. Nothing goes over into the next one. The
// animation's clock and the test of its events are the game's (1464480, 1B2D50, 26523D0), in floats, and so is the time of a frame: the
// mean of the last 16.
#include "../src/er/framefix_move.h"

#include <cstdio>
#include <random>

namespace {
using framefix::move::begun_as_at_60;
int g_failed = 0, g_checks = 0;
void check(bool ok, const std::string& what, double got) {
    ++g_checks;
    if (ok) return;
    ++g_failed;
    std::printf("FAILED  %s (%.5f)\n", what.c_str(), got);
}

bool games_test(float start, float end, float before, float now) {  // 1B2D50 and 26523D0
    if (before == 0.0f && now == 0.0f) return false;
    before = before == 0.0f ? -1.0f : before > 0.0f ? before + 5e-7f : before;
    now += 5e-7f;
    return start <= now && before < end;
}
// As on_event_pass: the game's own pass, and what the mend adds to it.
bool safe(float end, float before, float now, float part) {
    if (games_test(0.0f, end, before, now)) return true;
    const float from = begun_as_at_60(before, now, part);
    return from < before && from + 5e-7f < end;
}

struct Way {
    double lasts = 0;     // from the first protected frame to the first in which it can be hit
    bool hole = false;    // could be hit, and then not again
};
// The frames of a PC: each begins at its time, sooner or later by chance (`shake`, seconds), and the game takes the mean of the last 16.
class Frames {
public:
    Frames(double fps, double shake, std::mt19937& dice) : each_(1.0 / fps), shake_(shake), dice_(dice) {
        for (double& s : last_) s = real();
    }
    float next() {
        last_[at_++ % 16] = real();
        double sum = 0;
        for (const double s : last_) sum += s;
        return static_cast<float>(sum / 16);
    }

private:
    double real() {
        const double off = std::normal_distribution<double>(0, shake_)(dice_), step = each_ + off - off_;
        off_ = off;
        return step;
    }
    double each_, shake_, off_ = 0, last_[16];
    unsigned at_ = 0;
    std::mt19937& dice_;
};
// One animation, played with `speed`.
Way play(Frames& frames, float end, float speed, bool mend) {
    float now = 0.0f;
    double clock = 0;
    Way w;
    for (int i = 0; i < 100000; ++i) {
        const float step = frames.next(), before = now;
        now += step * speed;
        const float part = mend && step < 1.0f / 61.0f ? step * 60.0f : 0.0f;
        const bool is = safe(end, before, now, part);
        if (!is && w.lasts == 0) w.lasts = clock;
        if (is && w.lasts != 0) w.hole = true;
        clock += step;
        if (now > end + 0.2f) break;
    }
    return w;
}
}  // namespace

int main() {
    std::mt19937 dice(20261228);
    // The ends of the player's rolls, get-up rolls and falls, in thirtieths of a second (c0000's a00.tae).
    const float ends[] = {12, 13, 16, 20, 31, 59, 70, 74, 81};
    constexpr double kFrame = 1.0 / 60.0;
    constexpr int kPlays = 400;
    const auto mean = [&](double fps, float end, bool mend, double shake, double* least, double* most) {
        double sum = 0;
        *least = 99, *most = 0;
        for (int i = 0; i < kPlays; ++i) {
            Frames frames(fps, shake, dice);
            const Way w = play(frames, end, 1, mend);
            sum += w.lasts;
            *least = (std::min)(*least, w.lasts), *most = (std::max)(*most, w.lasts);
            if (w.hole) check(false, "a hole in it", w.lasts);
        }
        return sum / kPlays;
    };
    char name[160];
    for (const double shake : {0.0001, 0.0003}) {
        for (const float thirtieths : ends) {
            const float end = thirtieths / 30.0f;
            double least, most;
            // 60 by itself: with or without the frame at the end, each as often. (400 plays: 0.4 ms is one deviation of their mean.)
            const double at60 = mean(60, end, true, shake, &least, &most), meant = end + 0.5 * kFrame;
            std::snprintf(name, sizeof(name), "%g/30 at 60: half a frame longer than written, on the mean", thirtieths);
            check(std::fabs(at60 - meant) < 0.0018, name, at60 - meant);
            check(least > end - 0.002 && most < end + kFrame + 0.002, std::string(name) + ", one or none", most);
            for (const double fps : {75.0, 90.0, 120.0, 144.0, 165.0, 180.0, 240.0, 300.0, 360.0}) {
                const double without = mean(fps, end, false, shake, &least, &most), alone = most;
                const double with = mean(fps, end, true, shake, &least, &most);
                std::snprintf(name, sizeof(name), "%g/30 at %g, frames off by %.1f ms", thirtieths, fps, shake * 1000);
                // Never more than 60's mean, not on the mean and not once: but by how unevenly the frames come, and the slack. (Under 120
                // the game's own frame at the end can be longer than that, as at 60. It is left alone.)
                check(with <= meant + 0.0001, std::string(name) + ": more than at 60", with - meant);
                check(most <= (std::max)(meant + 0.1 / fps, alone) + 5 * shake, std::string(name) + ": once more than at 60", most - meant);
                // Less by one frame at most (of the two around 60's mean the one before it), and never less than the game alone.
                check(least >= meant - 1.0 / fps - 5 * shake, std::string(name) + ": much less than at 60", least - meant);
                check(with >= without - 0.0012, std::string(name) + ": less than by the game alone", with - without);
                // 120 and 240: a frame ends at that very moment.
                if (fps == 120 || fps == 240) check(with > meant - 0.0012, std::string(name) + ": as at 60", with - meant);
                if (shake > 0.0002 && (thirtieths == 13 || thirtieths == 81) && (fps == 120 || fps == 144 || fps == 240))
                    std::printf("%5.3f s at %3.0f: %.4f s (%.4f to %.4f), by the game alone %.4f, at 60 %.4f\n", end, fps, with, least, most,
                                without, at60);
            }
        }
    }
    for (const float thirtieths : ends) {
        const float end = thirtieths / 30.0f;
        for (const double fps : {30.0, 45.0, 60.0}) {  // there the game is left alone
            Frames one(fps, 0, dice), other(fps, 0, dice);
            const double with = play(one, end, 1, true).lasts, without = play(other, end, 1, false).lasts;
            std::snprintf(name, sizeof(name), "%g/30 at %g: the game's own", thirtieths, fps);
            check(with == without, name, with - without);
        }
        // Frames that come very unevenly, and an animation that plays faster or slower.
        for (int i = 0; i < 200; ++i) {
            const double fps = 70 + dice() % 290;
            const float speed = i % 2 ? 1.0f : 0.8f + 0.001f * static_cast<float>(dice() % 500);
            Frames frames(fps, 0.1 / fps, dice);
            const Way w = play(frames, end, speed, true);
            const double over = w.lasts - end / speed;
            std::snprintf(name, sizeof(name), "%g/30 at %g, uneven, speed %.2f", thirtieths, fps, speed);
            check(over > -0.0005 && over < (std::max)(0.5 * kFrame + 0.2 / fps, 1.2 / fps), name, over);  // (the game's own frame at the end)
            check(!w.hole, std::string(name) + ", no hole", over);
        }
    }
    // Nothing is left of it in the next animation, nor where one begins anew.
    check(begun_as_at_60(0.0f, 0.004f, 0.25f) == 0.0f, "the first frame of an animation", 0);
    check(begun_as_at_60(2.0f, 0.004f, 0.25f) == 2.0f, "one that begins anew", 0);
    check(begun_as_at_60(0.5f, 0.5f, 0.25f) == 0.5f, "one that stands still", 0);
    check(begun_as_at_60(0.5f, 0.52f, 0.0f) == 0.5f, "hands off at 60", 0);
    check(begun_as_at_60(0.5f, 0.75f, 1.0f) == 0.5f, "a far character's long step", 0);
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
