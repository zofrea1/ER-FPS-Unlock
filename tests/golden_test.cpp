// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
//
// Offline test of the Rune Arc that golden-eyed enemies may leave (src/er/goldeneyes_rule.h). The game's roll of a lot is copied
// here as it was read in 556A90: it takes a row's lines from their places in memory, each with its points times 100 and, where the luck
// bit says so, times the item discovery, and draws one of them by that weight.
#include "../src/er/goldeneyes_rule.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

namespace {

using namespace goldeneyes;
int g_checks = 0, g_failed = 0;

void check(bool ok, const char* what, double got) {
    ++g_checks;
    if (ok) return;
    ++g_failed;
    std::printf("FAILED: %s (%g)\n", what, got);
}

template <class T>
T at(const LotRow& r, size_t offset) {
    T v;
    std::memcpy(&v, reinterpret_cast<const uint8_t*>(&r) + offset, sizeof(T));
    return v;
}

struct Line {
    int weight, item, category, number;
};
std::vector<Line> lines(const LotRow& r, float discovery) {
    std::vector<Line> out;
    for (size_t i = 0; i < 8; ++i) {
        float w = at<uint16_t>(r, 0x40 + 2 * i) * 100.0f;
        if (at<uint8_t>(r, 0x92) >> i & 1) w *= discovery;
        if (w > 0) out.push_back({static_cast<int>(w), at<int32_t>(r, 4 * i), at<int32_t>(r, 0x20 + 4 * i), at<uint8_t>(r, 0x8A + i)});
    }
    return out;
}

// How likely the line with the item is, by the weights.
double chance(const LotRow& r, float discovery, int item) {
    double sum = 0, hit = 0;
    for (const Line& l : lines(r, discovery)) {
        sum += l.weight;
        if (l.item == item) hit += l.weight;
    }
    return sum > 0 ? hit / sum : 0;
}

int draw(const LotRow& r, float discovery, std::mt19937& dice) {
    const std::vector<Line> all = lines(r, discovery);
    int sum = 0;
    for (const Line& l : all) sum += l.weight;
    int left = std::uniform_int_distribution<int>(0, sum - 1)(dice);
    for (const Line& l : all) {
        if (left < l.weight) return l.item;
        left -= l.weight;
    }
    return 0;
}

// A game for fell(): what lies there afterwards, in order.
struct Enemy {
    std::vector<int> effects;
    int own;  // the item it leaves anyway; 0: none
    float discovery;
    std::mt19937* dice;
    std::vector<int> ground;
    std::string calls;

    void enemys() {
        calls += 'e';
        if (own) ground.push_back(own);
    }
    bool golden() const {
        for (const int e : effects) {
            if (gold(e)) return true;
        }
        return false;
    }
    bool ours() {
        calls += 'o';
        const int item = draw(row(), discovery, *dice);
        if (item) ground.push_back(item);
        return item != 0;
    }
};

}  // namespace

int main() {
    std::mt19937 dice(7);
    constexpr LotRow r = row();

    // The row: nothing or one Rune Arc, no flag that would let it be had once only, no other journey, for friends too.
    const struct { float discovery; double want; } kOdds[] = {{1.0f, 0.5}, {1.5f, 0.6}, {2.0f, 2.0 / 3}, {4.0f, 0.8}};
    for (const auto& o : kOdds) {
        const double got = chance(r, o.discovery, kRuneArc);
        std::printf("item discovery %3.0f: a Rune Arc in %.1f of 100\n", o.discovery * 100, got * 100);
        check(std::fabs(got - o.want) < 1e-6, "the chance of a Rune Arc", got);
        int arcs = 0;
        const int kThrows = 200000;
        for (int i = 0; i < kThrows; ++i) arcs += draw(r, o.discovery, dice) == kRuneArc;
        check(std::fabs(static_cast<double>(arcs) / kThrows - o.want) < 0.005, "the chance, thrown", static_cast<double>(arcs) / kThrows);
    }
    const std::vector<Line> both = lines(r, 1.0f);
    check(both.size() == 2, "two lines", static_cast<double>(both.size()));
    if (both.size() == 2) {
        check(both[0].item == 0 && both[0].category == 0 && both[0].number == 0, "the first line is nothing", both[0].item);
        check(both[1].item == 190 && both[1].category == 1 && both[1].number == 1, "the second is one Rune Arc", both[1].item);
        check(both[0].weight == both[1].weight, "both weigh the same at 100", both[1].weight);
        check(lines(r, 4.0f)[0].weight == both[0].weight, "nothing does not grow with the item discovery", lines(r, 4.0f)[0].weight);
    }
    for (size_t i = 0x50; i < 0x89; ++i) check(at<uint8_t>(r, i) == 0, "no flag, no count, no points for later", static_cast<double>(i));
    check(at<int8_t>(r, 0x89) == -1, "the item's own rarity", at<int8_t>(r, 0x89));
    check(at<int8_t>(r, 0x94) == -1, "no other journey", at<int8_t>(r, 0x94));
    check(at<uint8_t>(r, 0x95) == 1, "a friend may have it, an invader not", at<uint8_t>(r, 0x95));
    check(kLot > 0 && kLot < INT32_MAX - 1 && kLot / 100000000 % 10 != 0, "a number that later journeys leave alone", kLot);

    // Which eyes are golden.
    for (int e = 5200; e < 5300; ++e) check(gold(e) == (e == 5250 || e == 5251 || e == 5252 || e == 5253), "golden", e);

    // What lies there.
    const std::vector<int> kPlain = {5261, 5255}, kNone = {};
    for (const int gold_one : {5250, 5251, 5252, 5253}) {
        for (const int own : {0, 1010}) {
            for (const bool on : {true, false}) {
                for (const bool golden : {true, false}) {
                    int arcs = 0;
                    const int kKills = 4000;
                    for (int i = 0; i < kKills; ++i) {
                        Enemy e{golden ? std::vector<int>{7000, 5261, gold_one} : i % 2 ? kPlain : kNone, own, 1.0f, &dice, {}, ""};
                        const Fell what = fell(e, on);
                        const bool may = on && golden;
                        check(e.calls == (may ? "eo" : "e"), "the enemy's own first, then ours, once each", static_cast<double>(e.calls.size()));
                        const size_t first = own ? 1 : 0;
                        check(e.ground.size() >= first && (!own || e.ground[0] == own), "the enemy's own lies there as ever", own);
                        const bool arc = e.ground.size() == first + 1 && e.ground.back() == kRuneArc;
                        check(arc || e.ground.size() == first, "nothing else lies there", static_cast<double>(e.ground.size()));
                        check(what == (!may ? Fell::kPlain : arc ? Fell::kArc : Fell::kNothing), "what is counted", static_cast<int>(what));
                        arcs += arc;
                    }
                    const double share = static_cast<double>(arcs) / kKills;
                    check(on && golden ? std::fabs(share - 0.5) < 0.04 : arcs == 0, "how many had a Rune Arc", share);
                }
            }
        }
    }

    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
