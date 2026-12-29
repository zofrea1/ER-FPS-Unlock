// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// What goldeneyes.cpp goes by, without the game (tests/golden_test.cpp).

#include <cstddef>
#include <cstdint>

namespace goldeneyes {

// The special effects that make the eyes glow gold and the runes five times as many: 5250 for the enemies of the Lands
// Between, 5251 to 5253 for those of the Land of Shadow (the enemies' common script, c9997.hks, SoulDropUp).
constexpr int kFirstGold = 5250, kLastGold = 5253;
constexpr bool gold(int effect) { return effect >= kFirstGold && effect <= kLastGold; }

// A row of ItemLotParam, as the game reads it: up to eight lines, of which one is drawn by its weight.
struct LotRow {
    int32_t item[8];
    int32_t category[8];       // 1: goods
    uint16_t points[8];        // the weight, times 100 (and times the item discovery, where luck says so)
    uint16_t later_points[8];
    uint32_t taken_flag[8];
    uint32_t taken_flag_all;   // 0: it can be had again and again
    uint32_t count_flag;
    uint8_t count_most;
    int8_t rarity;             // -1: the item's own
    uint8_t number[8];
    uint8_t luck;              // a bit for each line: the item discovery counts
    uint8_t reset;
    int8_t journey;            // -1: no other row in later journeys
    uint8_t who;               // 1: a summoned friend may have it too, 2: an invader (no enemy's row has that)
    uint8_t unused[2];
};
static_assert(sizeof(LotRow) == 0x98 && offsetof(LotRow, number) == 0x8A && offsetof(LotRow, luck) == 0x92 && offsetof(LotRow, who) == 0x95,
              "a row's layout is the game's");

// Our own lot, never in the game's tables: a number that no row has (nor the one after it, which the game asks for next), and one
// that later journeys do not look up again (they do when the number / 100,000,000 ends in 0).
constexpr int kLot = 987654320;
constexpr int kRuneArc = 190;

// Two lines of the same weight, nothing and one Rune Arc, and only the arc's grows with the item discovery: 50% at 100, 60% at
// 150, 67% at 200, 80% at 400. The rest is as in the game's own rows for a Rune Arc (the rats').
constexpr LotRow row() {
    LotRow r{};
    r.item[1] = kRuneArc;
    r.category[1] = 1;
    r.points[0] = r.points[1] = 500;
    r.number[1] = 1;
    r.luck = 1 << 1;
    r.rarity = -1;
    r.journey = -1;
    r.who = 1;
    return r;
}

// An enemy leaves what it has for our player. `game` is the game, or a test's: enemys() drops the enemy's own, golden() looks
// at its eyes, ours() drops our lot and says whether there was an arc in it. The enemy's own always comes first and is what
// it would be without us.
enum class Fell { kPlain, kNothing, kArc };
template <class Game>
Fell fell(Game& game, bool on) {
    game.enemys();
    if (!on || !game.golden()) return Fell::kPlain;
    return game.ours() ? Fell::kArc : Fell::kNothing;
}

}  // namespace goldeneyes
