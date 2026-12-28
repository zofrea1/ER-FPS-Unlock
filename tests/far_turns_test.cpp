// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
//
// The offline test of FarTurns (src/er/framebeat.h): the characters that the game updates once in 30 frames. At every rate, over
// uneven frames and where the rate goes through 60: the turns lie 30 beats apart, none is missing or there twice, and the steps
// add up to the time. At 60 frames a second and below the steps are the game's own.
#include "../src/er/framebeat.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <random>
#include <vector>

namespace {
using namespace framefix;
constexpr uint32_t kEvery = 30, kPlaces = 70;  // (more than 30: two of a set share a rest)
int g_failed = 0;
void check(bool ok, const char* what, const char* where, double got) {
    if (ok) return;
    ++g_failed;
    std::printf("FAILED  %s: %s (%.5f)\n", where, what, got);
}

struct Result {
    double shortest = 1e9, longest = 0;  // the time between two turns of one character
    double step_low = 1e9, step_high = 0;
    double worst_sum = 0;                // how far a character's steps are from the time that went by
    double worst_ours = 0;               // the same for one step of ours
    int fewest = 1 << 30, most = 0;      // turns
    int ours = 0, games = 0;             // steps by the time, and the game's own
    int busiest = 0;                     // turns in one frame
};

// `frames`: each frame's time, as the game gives it to the pass. begin: the game's own count at the start.
Result run(const std::function<double(int)>& frames, int count, uint32_t begin = 12345) {
    FarTurns far;
    struct One {
        double last = -1, first = -1, steps = 0;
        int turns = 0;
    };
    std::vector<One> all(kPlaces);
    Result r;
    double clock = 0;
    for (int i = 0; i < count; ++i) {
        const float step = static_cast<float>(frames(i));
        if (step > 0) clock += step;
        int now = 0;
        for (uint32_t place = 0; place < kPlaces; ++place) {
            far.pass(begin + i, step);  // (before each character, as the hook does)
            if (!far.now(place, kEvery)) continue;
            ++now;
            const float gone = far.step(kEvery), games = kEvery * step, given = gone > 0 ? gone : games;
            One& one = all[place];
            ++one.turns;
            if (one.turns == 2) {  // (the first step is the game's: nothing is known of the time before)
                one.first = one.last;
                one.steps = 0;
            }
            if (one.turns >= 2) {
                one.steps += given;
                const double apart = clock - one.last;
                r.shortest = (std::min)(r.shortest, apart);
                r.longest = (std::max)(r.longest, apart);
                r.step_low = (std::min)(r.step_low, static_cast<double>(given));
                r.step_high = (std::max)(r.step_high, static_cast<double>(given));
                r.worst_sum = (std::max)(r.worst_sum, std::fabs(one.steps - (clock - one.first)));
                if (gone > 0) r.worst_ours = (std::max)(r.worst_ours, std::fabs(gone - apart));
                ++(gone > 0 ? r.ours : r.games);
            }
            one.last = clock;
        }
        r.busiest = (std::max)(r.busiest, now);
    }
    for (const One& one : all) {
        r.fewest = (std::min)(r.fewest, one.turns);
        r.most = (std::max)(r.most, one.turns);
    }
    return r;
}
}  // namespace

int main() {
    char where[96];
    std::printf("rate   turns a second   apart (s)          step (s)           off the time   turns in one frame (of %u)\n", kPlaces);
    for (const double fps : {30.0, 36.0, 40.0, 45.0, 50.0, 55.0, 59.94, 60.0, 61.0, 62.0, 63.0, 63.5, 64.0, 65.0, 66.0, 70.0, 72.0, 75.0,
                             80.0, 85.0, 90.0, 95.0, 100.0, 110.0, 120.0, 125.0, 128.0, 144.0, 160.0, 165.0, 180.0, 200.0, 240.0}) {
        const int count = static_cast<int>(fps * 60);
        const Result r = run([fps](int) { return 1 / fps; }, count);
        std::snprintf(where, sizeof(where), "%.5g", fps);
        std::printf("%-6s %.3f            %.4f to %.4f   %.4f to %.4f   %.6f       %d\n", where, r.most / 60.0, r.shortest, r.longest, r.step_low,
                    r.step_high, r.worst_sum, r.busiest);
        const double turn = fps <= 63 ? kEvery / fps : 0.5, frame = fps <= 63 ? 1e-4 : 1 / fps + 0.0011;
        check(r.shortest > turn - frame && r.longest < turn + frame, "turns are 30 beats apart, but for a frame", where, r.longest);
        check(r.most - r.fewest <= 1, "nobody has more turns than another", where, r.most - r.fewest);
        check(std::fabs(r.most - 60 / turn) <= 1.5, "as many turns as at 60", where, r.most);
        check(r.worst_sum < 0.002, "the steps add up to the time", where, r.worst_sum);
        check(r.busiest <= 3, "the characters are shared out over the frames", where, r.busiest);
        check(fps <= 63 ? r.ours == 0 : r.games == 0, "the game's own steps to 60, ours above", where, r.ours);
    }
    // Uneven frames, all of them shorter than the game's or not: then the steps are the time itself.
    std::mt19937 dice(7);
    for (const double fps : {75.0, 90.0, 120.0, 144.0, 165.0, 240.0}) {
        for (const double swing : {0.1, 0.3, 0.6}) {
            std::uniform_real_distribution<double> any(1 - swing, 1 + swing);
            std::vector<double> frames(static_cast<size_t>(fps * 60));
            for (size_t i = 0; i < frames.size(); ++i) frames[i] = i % 97 == 50 ? 0.03 : any(dice) / fps;  // (and a hitch now and then)
            const Result r = run([&](int i) { return frames[static_cast<size_t>(i)]; }, static_cast<int>(frames.size()));
            std::snprintf(where, sizeof(where), "%.0f, frames %.0f%% uneven, with hitches", fps, swing * 100);
            check(r.most - r.fewest <= 1, "nobody has more turns than another", where, r.most - r.fewest);
            check(r.worst_sum < 0.002 && r.games == 0, "the steps add up to the time", where, r.worst_sum);
            check(r.shortest > 0.47 && r.longest < 0.60, "half a second apart", where, r.longest);
        }
    }
    {  // The rate goes from 40 to 240 and back, evenly: no turn too many or too few on the way.
        std::vector<double> frames;
        for (double at = 0; at < 60;) {
            const double fps = 140 - 100 * std::cos(at / 60 * 2 * 3.14159265358979 * 3);
            frames.push_back(1 / fps);
            at += 1 / fps;
        }
        const Result r = run([&](int i) { return frames[static_cast<size_t>(i)]; }, static_cast<int>(frames.size()));
        check(r.most - r.fewest <= 1, "nobody has more turns than another", "40 to 240 and back", r.most - r.fewest);
        check(r.shortest > 0.48 && r.longest < 0.76, "never closer than at 60, never further than at 40", "40 to 240 and back", r.longest);
        check(r.worst_ours < 0.0001, "each step of ours is the time since the last turn", "40 to 240 and back", r.worst_ours);
        check(r.worst_sum < 0.3, "the steps add up to the time, but for the game's own below 60", "40 to 240 and back", r.worst_sum);
        check(r.ours > 0 && r.games > 0, "both kinds of steps", "40 to 240 and back", r.ours);
    }
    {  // The game stands still for a while (frames without time): no time is made up, and no turn is lost afterwards.
        const Result r = run([](int i) { return i >= 5000 && i < 5333 ? 0.0 : 1 / 240.0; }, 240 * 60);
        check(r.worst_sum < 0.002, "the steps add up to the time", "240 with a stop", r.worst_sum);
        check(r.longest < 0.51 && r.step_high < 0.51, "no step is longer than half a second", "240 with a stop", r.step_high);
        check(r.most - r.fewest <= 1, "nobody has more turns than another", "240 with a stop", r.most - r.fewest);
    }
    {  // The same at 60: hands off.
        const Result r = run([](int i) { return i >= 1000 && i < 1333 ? 0.0 : 1 / 60.0; }, 60 * 60);
        check(r.ours == 0 && r.most - r.fewest <= 1, "the game's own steps", "60 with a stop", r.ours);
    }
    {  // The game's count goes over its end.
        const Result r = run([](int) { return 1 / 144.0; }, 144 * 20, UINT32_MAX - 700);
        check(r.most - r.fewest <= 1 && r.worst_sum < 0.002, "nothing happens", "the count's end", r.worst_sum);
    }
    std::printf(g_failed ? "%d FAILED\n" : "all passed\n", g_failed);
    return g_failed != 0;
}
