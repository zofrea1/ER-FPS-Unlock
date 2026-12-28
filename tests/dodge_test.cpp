// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
//
// The offline test of `dodge` (src/er/framefix_move.h): a roll or a fall can be hit again at every rate as long after the end written
// in the animation as at 60 less half of what its frame is longer, on the average, and always within 60's own shortest and longest; nothing goes over into the next one. The
// animation's clock and the test of its events are the game's (1464480, 1B2D50, 26523D0), in floats.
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
    double open = 0;      // the first frame's end in which it can be hit, after the animation's start
    bool hole = false;    // could be hit, and then not again
};
// One animation, played with `speed`; the frames take 1/fps, more or less by `uneven`.
Way play(double fps, float end, float speed, bool mend, double uneven, std::mt19937& dice) {
    std::uniform_real_distribution<double> off(-uneven, uneven);
    float now = 0.0f;
    double clock = 0;
    Way w;
    for (int i = 0; i < 100000; ++i) {
        const float step = static_cast<float>((1.0 + off(dice)) / fps), before = now;
        now += step * speed;
        clock += step;
        const float part = mend && step < 1.0f / 61.0f ? step * 60.0f : 0.0f;
        const bool is = safe(end, before, now, part);
        if (!is && w.open == 0) w.open = clock;
        if (is && w.open != 0) w.hole = true;
        if (now > end + 0.2f) break;
    }
    return w;
}
}  // namespace

int main() {
    std::mt19937 dice(20261228);
    // The ends of the player's rolls, get-up rolls and falls, in thirtieths of a second (c0000's a00.tae). The frames of no PC are
    // even: by a hundredth here, so that an end falls before or behind a frame by chance, at 60 too.
    const float ends[] = {12, 13, 16, 20, 31, 59, 70, 74, 81};
    const auto mean = [&](double fps, float end, bool mend, double* least, double* most) {
        double sum = 0;
        *least = 99, *most = 0;
        for (int i = 0; i < 400; ++i) {
            const Way w = play(fps, end, 1, mend, 0.01, dice);
            sum += w.open;
            *least = (std::min)(*least, w.open), *most = (std::max)(*most, w.open);
            if (w.hole) check(false, "a hole in it", w.open);
        }
        return sum / 400;
    };
    for (const float thirtieths : ends) {
        const float end = thirtieths / 30.0f;
        double least, most, least60, most60;
        const double at60 = mean(60, end, true, &least60, &most60);
        char name[128];
        for (const double fps : {75.0, 90.0, 120.0, 144.0, 165.0, 180.0, 240.0, 300.0, 360.0}) {
            const double without = mean(fps, end, false, &least, &most), with = mean(fps, end, true, &least, &most);
            // (By the animation's clock, which this is: half of what a frame of 60 is longer before 60's end.)
            const double meant = at60 - 0.5 * (1.0 / 60.0 - 1.0 / fps);
            std::snprintf(name, sizeof(name), "%g/30 at %g: as at 60, less half the difference (%.4f)", thirtieths, fps, meant);
            check(std::fabs(with - meant) < 0.5 / fps + 0.0015, name, with);
            // Never less than 60's shortest, nor more than its longest.
            check(least > end + 1.0 / 60.0 - 0.0005 && most < end + 2.0 / 60.0 + 0.0005, std::string(name) + ", within 60's own", least);
            if (thirtieths == 13 || thirtieths == 81)
                std::printf("%5.3f s at %3.0f: hit again after %.4f s (%.4f to %.4f), by the game alone %.4f, at 60 %.4f\n", end, fps, with, least, most,
                            without, at60);
        }
        for (const double fps : {30.0, 45.0, 60.0}) {  // there the game is left alone
            const double with = play(fps, end, 1, true, 0, dice).open, without = play(fps, end, 1, false, 0, dice).open;  // (even frames)
            std::snprintf(name, sizeof(name), "%g/30 at %g: the game's own", thirtieths, fps);
            check(with == without, name, with - without);
        }
        // Uneven frames, and an animation that plays faster or slower: one frame of 60 at least, and as even as the frames are.
        for (int i = 0; i < 200; ++i) {
            const double fps = 70 + dice() % 290;
            const float speed = i % 2 ? 1.0f : 0.8f + 0.001f * static_cast<float>(dice() % 500);
            const Way w = play(fps, end, speed, true, 0.3, dice);
            const double over = w.open - end / speed;
            std::snprintf(name, sizeof(name), "%g/30 at %g, uneven, speed %.2f", thirtieths, fps, speed);
            check(over > 1.0 / 60.0 && over < 1.0 / 60.0 + 1.3 / fps, name, over);  // (a frame of 60, and this uneven one at most)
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
