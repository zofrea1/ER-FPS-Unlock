// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
//
// The offline test of `rest` (src/er/framefix_move.h): who has come to a stop on a slope begins to slide at every rate as at 60,
// and who cannot slide, held by a wall and trembling, is at rest for as much trembling as at 60. The body's step is the game's
// (467360, 472B90), in floats, as far from the middle of the world as one likes.
#include "../src/er/framefix_move.h"

#include <cstdio>
#include <random>
#include <vector>

namespace {
using framefix::move::full_frame;
using framefix::move::RestPlaces;
int g_failed = 0, g_checks = 0;
void check(bool ok, const std::string& what, double got) {
    ++g_checks;
    if (ok) return;
    ++g_failed;
    std::printf("FAILED  %s (%.5f)\n", what.c_str(), got);
}

constexpr float kLimit = 1.1920929e-7f, kPull = 30.0f, kFastest = 35.0f;
struct Body {
    float place[3] = {}, before[3] = {}, speed = 0;
    bool moved = false;  // +140h
    double clock = 0;
    RestPlaces places;

    // One step of the game's. pull: along the slope (sin of its angle); held: it cannot go; trembles: how far it is off its place.
    void step(float seconds, bool mend, float pull, bool held, const float (&off)[3], const float (&home)[3]) {
        clock += seconds;
        float way = 0;
        for (int i = 0; i < 3; ++i) way += (place[i] - before[i]) * (place[i] - before[i]);
        bool asked = true;
        if (mend && seconds < 1.0f / 60.5f && speed != 0.0f) {
            asked = full_frame(clock, seconds);
            if (asked) way = places.way(1, place);
        }
        if (asked) {
            if (way >= kLimit) {
                moved = true;
            } else {
                if (!moved) speed = 0;
                moved = false;
            }
        }
        speed = (std::min)(speed + seconds * pull * kPull, kFastest);
        for (int i = 0; i < 3; ++i) before[i] = place[i];
        if (held) {
            for (int i = 0; i < 3; ++i) place[i] = home[i] + off[i];
        } else {
            place[0] += speed * seconds;
        }
    }
};

// How far a body that has come to a stop is after a second, on a slope of so many degrees.
double slides(double fps, bool mend, double degrees, float far_out, std::mt19937& dice, double uneven = 0) {
    Body b;
    b.place[0] = b.before[0] = far_out;
    const float none[3] = {}, home[3] = {far_out, 0, 0};
    std::uniform_real_distribution<double> any(1 - uneven, 1 + uneven);
    b.clock = any(dice) * 0.1;
    double time = 0;
    while (time < 1.0) {
        const double seconds = any(dice) / fps;
        time += seconds;
        b.step(static_cast<float>(seconds), mend, static_cast<float>(std::sin(degrees / 57.29578)), false, none, home);
    }
    return static_cast<double>(b.place[0]) - far_out;
}
// The fastest that a body gets, held on such a slope while it trembles by up to `mm`: a slide's speed gathered by one at rest.
double gathers(double fps, bool mend, double mm, float far_out, std::mt19937& dice) {
    Body b;
    const float home[3] = {far_out, 3.0f, -far_out};
    for (int i = 0; i < 3; ++i) b.place[i] = b.before[i] = home[i];
    std::uniform_real_distribution<float> any(-1, 1);
    double most = 0;
    for (int f = 0; f < fps * 10; ++f) {
        float off[3] = {any(dice), any(dice), any(dice)};
        const float d = std::sqrt(off[0] * off[0] + off[1] * off[1] + off[2] * off[2]);
        for (float& x : off) x *= static_cast<float>(mm / 1000.0 / 2) / (std::max)(d, 0.001f);  // (`mm` from end to end)
        b.step(static_cast<float>(1 / fps), mend, 0.766f, true, off, home);
        most = (std::max)(most, static_cast<double>(b.speed));
    }
    return most;
}
}  // namespace

int main() {
    std::mt19937 dice(11);
    const double rates[] = {66, 72, 75, 90, 100, 120, 144, 165, 200, 223, 240, 258, 265, 280, 300, 330, 360, 480};
    char name[160];

    // At 60, the game alone.
    const double at60 = slides(60, false, 50, 0, dice);
    check(at60 > 11 && at60 < 12, "60: down a slope of 50 degrees in a second", at60);
    for (const double fps : rates) {
        for (const float far_out : {0.0f, 100.0f, 500.0f}) {
            for (const double degrees : {10.0, 20.0, 35.0, 50.0, 60.0, 75.0, 90.0}) {
                const double games = slides(60, false, degrees, far_out, dice);
                for (const double uneven : {0.0, 0.2}) {
                    const double got = slides(fps, true, degrees, far_out, dice, uneven);
                    std::snprintf(name, sizeof(name), "%.0f, %.0f degrees, %.0f m out, uneven by %.1f: it slides as at 60", fps, degrees, far_out, uneven);
                    check(std::fabs(got - games) < 0.02 * games + 0.35 * std::sin(degrees / 57.29578), name, got - games);
                }
            }
        }
    }
    // Without the mend it stops doing so, and creeps by less than 0.35 mm a frame.
    for (const double degrees : {35.0, 50.0, 90.0}) {
        double first = 0;
        for (double fps = 100; fps < 400 && first == 0; ++fps) first = slides(fps, false, degrees, 0, dice) < 0.2 ? fps : 0;
        std::printf("without the mend, %.0f degrees: no slide from %.0f frames a second on, %.2f m in a second instead of %.1f\n", degrees, first,
                    slides(first, false, degrees, 0, dice), slides(60, false, degrees, 0, dice));
        check(first == (degrees == 35 ? 224 : degrees == 50 ? 258 : 295), "without the mend: from where on", first);
    }
    // The least slope that anybody slides on, if the game lets them.
    for (const double fps : {60.0, 120.0, 240.0, 360.0}) {
        double least = 0;
        for (double d = 0.5; d < 40 && least == 0; d += 0.1) least = slides(fps, fps > 60, d, 0, dice) > 0.1 ? d : 0;
        std::printf("%.0f: a slide begins from %.1f degrees on\n", fps, least);
        check(least < 5, "the least slope", least);
    }
    // Held and trembling: how much, until the speed gathers (at 60 it is one frame's, 0.38 m/s, at most a few).
    for (const float far_out : {0.0f, 500.0f, 2000.0f}) {
        double games = 0;
        for (const double fps : {60.0, 120.0, 144.0, 240.0, 360.0}) {
            double most = 0;
            for (double mm = 0.02; mm < 2; mm += 0.02) {
                if (gathers(fps, fps > 60, mm, far_out, dice) > 2) break;
                most = mm;
            }
            if (fps == 60) games = most;
            std::printf("%.0f m out, %.0f: held on a slope, a body may tremble by %.2f mm\n", far_out, fps, most);
            // (2 km out a float goes by 0.12 mm: so coarse is the trembling there, and the number.)
            check(most >= games - (far_out > 1000 ? 0.13 : 0.07), "it may tremble as much as at 60", most - games);
        }
    }
    // Bodies come and go: the places do not grow without end, and a new one has moved.
    RestPlaces places;
    const float here[3] = {1, 2, 3}, there[3] = {1, 2, 3.5f};
    for (uintptr_t who = 1; who < 5000; ++who) check(places.way(who, here) > kLimit, "a new body has moved", 0);
    check(places.way(4999, here) == 0 && std::fabs(places.way(4999, there) - 0.25f) < 1e-6f, "the way since the last time", 0);

    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
