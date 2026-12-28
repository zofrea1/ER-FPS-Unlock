// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
//
// The offline test of what the mends do in frames that are not all alike (src/er/framebeat.h, framefix_move.h): the rates between
// 60 and 100, a display that follows the game, long frames among short ones, the way through 60 and back, and the game's speed.
// Each mend counts over a minute of the game's time what it would count at 60 frames a second.
#include "../src/er/framebeat.h"
#include "../src/er/framefix_move.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <random>
#include <string>
#include <vector>

namespace {
using namespace framefix;
int g_failed = 0, g_checks = 0;
void check(bool ok, const std::string& where, const char* what, double got) {
    ++g_checks;
    if (ok) return;
    ++g_failed;
    std::printf("FAILED  %s: %s (%.4f)\n", where.c_str(), what, got);
}

// The game's step (E85F20): the mean of its last 16 frames, 1/20 s at most, times the game's speed.
class Flipper {
public:
    double step(double frame, double speed) {
        frames_[count_++ % 16] = frame;
        double sum = 0;
        const int n = (std::min)(count_, 16);
        for (int i = 0; i < n; ++i) sum += frames_[i];
        return (std::min)(sum / n, 0.05) * speed;
    }

private:
    double frames_[16] = {};
    int count_ = 0;
};

struct Case {
    std::string name;
    double cap;                             // MaxFPS
    double speed;                           // the game's speed, 1
    std::function<double(double)> seconds;  // the frame's time, at this time
    double off;                             // how far the counts may be from 60 a second
};

struct Sums {
    double time = 0, parts = 0, waves = 0, hands_off = 0;
    int beats = 0, parries = 0, ways = 0, gauge = 0, points = 0, hits = 0, drains = 0;
    double drain_time = 0, zoom = 0;
    int switches = 0;
    int played = 0;
};

Sums run(const Case& c, double long_time) {
    Flipper flipper;
    Pace pace;
    Turns parry, steer;
    move::Held held;
    TimePlayed clock_played;
    Sums s;
    double real = 0, before = 0, trail_last = 0, rehit = 0, drain = 0;
    float even = 1.0f;
    Pace::Rate rate = Pace::Rate::Games;
    while (s.time < long_time) {
        const double frame = c.seconds(real);
        real += frame;
        const float step = static_cast<float>(flipper.step(frame, c.speed));
        const float part = pace.tick(step, static_cast<float>(c.speed / c.cap));
        const double clock = pace.clock();
        s.time += step;
        s.switches += pace.rate() != rate;
        rate = pace.rate();
        const float p = part > 0 ? part : 1.0f;
        s.hands_off += part > 0 ? 0 : step;
        s.parts += p;
        s.beats += part > 0 ? spread(1, clock, before) : 1;
        s.gauge += part > 0 ? spread(7, clock, before) : 7;
        s.parries += part > 0 && rate == Pace::Rate::Faster ? parry.due(1, clock) : 1;
        s.ways += part > 0 ? steer.count(1, clock) : 1;
        even = evened(even, part);
        s.waves += even;
        s.zoom += held.steps(true, part);
        s.played += part > 0 && rate == Pace::Rate::Faster ? clock_played.frame(step) : static_cast<int>(step * 1000.0f + 0.0001f);
        const float since = static_cast<float>(clock - trail_last);
        if (part > 0 && rate == Pace::Rate::Faster ? trail_takes(clock, since, 0) : since > 0) {
            ++s.points;
            trail_last = clock;
        }
        // An attack that stays, 0.07 s (51CDB0, 51D6B0).
        rehit -= step;
        if (rehit <= 0.0000001) {
            ++s.hits;
            rehit = part > 0 ? move::whole_frames(0.07f, step) : 0.07f;
        }
        // An effect of every frame (501ED0): it acts when its time is up, and the mend makes that a frame of the game's.
        drain -= step;
        if (drain <= 0) {
            ++s.drains;
            drain += part > 0 && part < 1 ? step / part : step;
        }
        before = clock;
    }
    return s;
}

void test(const Case& c) {
    const Sums s = run(c, 60.0);
    const double due = s.time * 60.0;
    const auto near_to = [&](const char* what, double got, double of) { check(std::fabs(got / of - 1.0) <= c.off, c.name, what, got / of); };
    near_to("the shares of the game's frames", s.parts, due);
    near_to("beats", s.beats, due);
    near_to("a gauge's points", s.gauge, 7 * due);
    near_to("enemies' ways", s.ways, due);
    near_to("the rings on water", s.waves, due);
    near_to("zoom", s.zoom, due);
    if (c.name.find("slow") == std::string::npos) {
        near_to("milliseconds played", s.played, 16 * due);
        near_to("signals to parry", s.parries, due);
        near_to("a trail's points", s.points, due);
        near_to("an effect of every frame", s.drains, due);
    }
    check(std::fabs(s.hits / (s.time * 12.0) - 1.0) <= 0.17, c.name, "hits of an attack that stays, 12 a second", s.hits / s.time);
    std::printf("%-34s shares %.3f beats %.3f gauge %.3f ways %.3f waves %.3f zoom %.3f parry %.3f trail %.3f drain %.3f, hits %.1f/s, "
                "%4.1f s by the game itself, %d switches\n", c.name.c_str(), s.parts / due, s.beats / due, s.gauge / due / 7, s.ways / due,
                s.waves / due, s.zoom / due, s.parries / due, s.points / due, s.drains / due, s.hits / s.time, s.hands_off, s.switches);
}

// An attack that stays, at a steady rate: how far its hits are from the game's at 60, in the worst case of these rates.
void rounding() {
    double worst = 0;
    for (const float life : {0.05f, 0.06f, 0.07f, 0.1f, 0.15f, 0.16f, 0.2f, 0.21f, 0.25f, 0.3f, 0.35f, 0.4f, 0.5f, 1.0f}) {
        const double meant = std::ceil(life * 60.0 - 0.01) / 60.0;
        for (int fps = 40; fps <= 300; ++fps) {
            const float step = 1.0f / fps;
            int frames = 0;
            for (float left = move::whole_frames(life, step); left > 0; left -= step) ++frames;
            const double off = frames * step - meant;
            const std::string name = "hits again after " + std::to_string(life) + " s at " + std::to_string(fps);
            if (meant < 0.09 && meant - life > 0.0005) {
                check(std::fabs(off) <= step * 0.52, name, "half a frame off at most", off / step);
            } else {
                check(off >= -0.02 * step && off <= step * 1.02, name, "not sooner than at 60, and a frame later at most", off / step);
                // What lasts ten of these times hits as often as at 60, or once less: never once more.
                const double hits = std::ceil((10 * meant - 0.0001) / (frames * step));
                check(hits == 10 || hits == 9 || fps < 60 || meant < 0.09, name, "ten of these times: ten hits", hits);
                check(hits <= 10, name, "ten of these times: never an eleventh hit", hits);
            }
            worst = (std::max)(worst, std::fabs(off) / meant);
        }
    }
    // A shot that lives as long as its time hits once, whatever its frames are (many are 0.1 and 0.1 s, 5 and 5 s).
    std::mt19937 dice(3);
    for (const float life : {0.05f, 0.1f, 0.2f, 0.3f, 0.5f, 1.0f, 5.0f}) {
        for (const int fps : {60, 66, 72, 75, 90, 100, 120, 144, 165, 240}) {
            for (int run = 0; run < 20; ++run) {
                float lives = life, left = 0;
                int hits = 0;
                for (bool first = true;; first = false) {
                    const float step = static_cast<float>(std::uniform_real_distribution<double>(0.996, 1.004)(dice) / fps);
                    if (!first) {
                        lives -= step;
                        left -= step;
                        if (lives <= 0) break;
                    }
                    if (left <= 0) {
                        ++hits;
                        left = move::whole_frames(life, step);
                    }
                }
                check(hits == 1, "a shot that lives " + std::to_string(life) + " s, as long as its time, at " + std::to_string(fps), "one hit", hits);
            }
        }
    }
    // Short times in the longest steps there are: always a time (the game takes 0 for "over", 51D70D), and one frame at least.
    for (const float life : {0.01f, 0.016f, 0.02f, 0.03f, 0.04f, 0.05f}) {
        for (const float step : {1.0f / 20, 1.0f / 25, 1.0f / 30, 1.0f / 40, 1.0f / 240}) {
            const float given = move::whole_frames(life, step);
            check(given >= 0.001f && given <= life + kGameFrame, "a time of " + std::to_string(life) + " s in steps of " + std::to_string(step),
                  "above 0, and at most one of the game's frames longer", given);
        }
    }
    check(move::whole_frames(0.0f, 0.05f) == 0.0f, "no time", "stays 0", move::whole_frames(0.0f, 0.05f));
    std::printf("an attack that stays, 40 to 300 frames a second: its time is %.1f%% off at most\n", worst * 100);
}
}  // namespace

int main() {
    std::mt19937 dice(7);
    const auto any = [&](double from, double to) { return std::uniform_real_distribution<double>(from, to)(dice); };
    std::vector<Case> cases;
    for (const int fps : {30, 40, 48, 60, 66, 70, 75, 80, 90, 100, 120, 144, 165, 240, 360}) {
        cases.push_back({std::to_string(fps) + (fps < 60 ? ", slow" : ""), 400, 1, [fps](double) { return 1.0 / fps; }, 0.02});
    }
    cases.push_back({"wavers from 70 to 100", 400, 1, [](double t) { return 1.0 / (85 + 15 * std::sin(t * 0.7)); }, 0.02});
    cases.push_back({"any time from 5 to 14 ms", 400, 1, [&](double) { return any(0.005, 0.014); }, 0.02});
    cases.push_back({"120, one of 40 ms every 0.5 s", 400, 1,
                     [last = 0.0](double t) mutable { return t - last > 0.5 ? (last = t, 0.040) : 1 / 120.0; }, 0.02});
    cases.push_back({"240, one of 300 ms every 2 s", 400, 1,
                     [last = 0.0](double t) mutable { return t - last > 2 ? (last = t, 0.300) : 1 / 240.0; }, 0.04});
    cases.push_back({"58 to 64, a PC that wavers", 400, 1, [&](double) { return 1.0 / any(58, 64); }, 0.05});
    cases.push_back({"45 to 90 and back in 10 s, slow", 400, 1, [](double t) { return 1.0 / (67.5 + 22.5 * std::sin(t * 0.63)); }, 0.06});
    cases.push_back({"60 as the cap", 60, 1, [&](double) { return 1 / 60.0 + any(-0.002, 0.002); }, 0.02});
    for (const double speed : {0.5, 2.0, 3.0}) {
        for (const int fps : {60, 120}) {
            const std::string name = std::to_string(fps) + " at " + std::to_string(static_cast<int>(speed * 100)) + "% speed";
            cases.push_back({name + (fps < 60 * speed ? ", slow" : ""), 400, speed, [fps](double) { return 1.0 / fps; }, 0.035});
        }
    }
    for (const Case& c : cases) test(c);
    rounding();
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
