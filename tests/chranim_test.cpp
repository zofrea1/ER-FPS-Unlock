// SPDX-License-Identifier: GPL-3.0-or-later
// src/er/chranim_rule.cpp: the setting's words, and the raised limits.
#include "chranim.h"

#include <cstdio>
#include <initializer_list>

int main() {
    using namespace chranim;
    int checks = 0, failed = 0;
    const auto check = [&](bool ok, const char* what) {
        ++checks;
        if (!ok) ++failed, std::printf("FAILED: %s\n", what);
    };
    bool known = false;
    check(mode_of("more", kGame, &known) == kMore && known, "more");
    check(mode_of("ALL", kGame, &known) == kAll && known, "any case");
    check(mode_of("true", kGame, &known) == kGame && !known, "another word is the game's own");
    const Limits games{{10, 7, 5}, {15, 15, 15}, {30, 60, 90}};
    check(sound(games), "the game's numbers");
    for (const Mode m : {kGame, kAll}) {
        const Limits l = raised(games, m);
        check(l.every[0] == 10 && l.every[2] == 5 && l.second[1] == 15 && l.metres[1] == 60, "game and all leave the limits");
    }
    const Limits l = raised(games, kMore);
    check(l.every[0] == 30 && l.every[1] == 21 && l.every[2] == 15 && l.second[2] == 45, "three times as many, in the game's proportion");
    check(l.metres[0] == 60 && l.metres[2] == 180 && sound(l), "twice as far");
    Limits odd = games;
    odd.every[1] = 0;
    check(!sound(odd), "nobody in every frame: not the numbers we know");
    odd = games;
    odd.metres[2] = 0;
    check(!sound(odd), "no distance: not the numbers we know");
    std::printf("%d checks, %d failed\n", checks, failed);
    return failed != 0;
}
