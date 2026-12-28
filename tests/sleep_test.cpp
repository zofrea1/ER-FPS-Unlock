// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
// Offline test: after how long a loose body is laid to rest (framefix_look.h, asleep), with the code that runs in the game
// (Pace and spread, framebeat.h) and Havok's test as it was read (19370B0): four spans of four looks, 4, 8, 16 and 32 steps
// apart; the place is remembered at the beginning of each span, and 5 cm from there it begins anew.
#include "../src/er/framebeat.h"

#include <cstdio>
#include <functional>
#include <string>

using namespace framefix;

namespace {
int g_checks = 0, g_failed = 0;
void check(bool ok, const std::string& what, double value) {
    ++g_checks;
    if (ok) return;
    ++g_failed;
    std::printf("FAILED: %s (%g)\n", what.c_str(), value);
}

struct Body {
    int frames = 0, looks = 0;
    double from = 0;
    bool may_sleep(double at) {
        const int apart = 4 << (looks > 0 ? (std::min)((looks - 1) >> 2, 3) : 0);
        if ((++frames & (apart - 1)) != 0) return looks > 16;
        if (std::fabs(at - from) > 0.05) {
            from = at, looks = 0;
        } else {
            if ((looks & 3) == 0) from = at, frames = 0;
            ++looks;
        }
        return looks > 16;
    }
};

// When it sleeps, by the clock, and how far it has come until then; 60 s: never.
struct Way {
    double time, gone;
};
Way play(double fps, bool mended, const std::function<double(double)>& place) {
    Pace pace;
    Body body;
    double clock = 0;
    for (int i = 0; i < 200; ++i) clock += pace.tick(static_cast<float>(1 / fps), 0.001f) * 0;
    double before = pace.clock(), t = 0;
    body.from = place(0);
    while (t < 60) {
        const float part = pace.tick(static_cast<float>(1 / fps), 0.001f);
        t += 1 / fps;
        const int beats = spread(1, pace.clock(), before);
        before = pace.clock();
        if (mended && part > 0 && beats < 1) continue;
        if (body.may_sleep(place(t))) return {t, place(t)};
    }
    return {60, place(60)};
}
}  // namespace

int main() {
    const auto still = [](double) { return 0.0; };
    const double rest60 = play(60, true, still).time;
    std::printf("at rest: asleep after %.2f s at 60\n", rest60);
    for (const double fps : {75.0, 90.0, 120.0, 144.0, 165.0, 240.0, 300.0, 360.0}) {
        const double without = play(fps, false, still).time, with = play(fps, true, still).time;
        std::printf("  %3.0f: %.2f s by the game alone, %.2f with the mend\n", fps, without, with);
        check(std::fabs(with - rest60) < 0.04, "a body at rest, as at 60, at " + std::to_string(fps), with);
    }
    for (const double speed : {0.02, 0.03, 0.05, 0.08, 0.12}) {
        const auto creeps = [speed](double t) { return speed * t; };
        const Way at60 = play(60, true, creeps);
        std::printf("creeps at %2.0f cm a second: %5.1f s at 60;", speed * 100, at60.time);
        for (const double fps : {120.0, 144.0, 240.0, 360.0}) {
            const Way without = play(fps, false, creeps), with = play(fps, true, creeps);
            std::printf("  %3.0f: %.1f, mended %.1f", fps, without.time, with.time);
            check(std::fabs(with.time - at60.time) < 0.05, "a body that creeps, as at 60, at " + std::to_string(fps), with.time);
        }
        std::printf("\n");
    }
    // The game's own at 60 and below: asked in every frame.
    for (const double fps : {30.0, 45.0, 60.0}) check(play(fps, true, still).time == play(fps, false, still).time, "left alone", fps);
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
