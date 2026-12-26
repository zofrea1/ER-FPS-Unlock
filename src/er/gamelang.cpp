// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
//
// Elden Ring's language, the twin of src/ds3/gamelang.cpp. The game keeps the number of its text's language in one dword
// (addr::kTextLanguage): written by 0xE11FC0 from Steam's language for the game, and it names the folder of the
// message files. It has no "not chosen yet" (it begins as 1, English), so it is read once the menus' manager exists, and on
// every tick from then on.
#include "product.h"
#include "gamelang.h"

#include "addr.h"
#include "core/hook.h"
#include "core/startlog.h"
#include "gamelang_er.h"
#include "lang.h"
#include "log.h"
#include "settingspage.h"

#include <cstring>
#include <string>

namespace {

std::wstring g_dir;
const char* g_asked = nullptr;  // the INI's Language, when it names one
int g_seen = -1;

const char* code_of(int id) {
    switch (id) {
        case 0: return "ja";       // jpnJP
        case 2: return "fr";       // fraFR
        case 3: return "es";       // spaES
        case 4: return "it";       // itaIT
        case 5: return "de";       // deuDE
        case 6: return "ko";       // korKR
        case 7: return "zh-TW";    // zhoTW
        case 8: return "zh-CN";    // zhoCN
        case 9: return "pl";       // polPL
        case 10: return "ru";      // rusRU
        case 11: return "pt-BR";   // porBR
        case 12: return "es-419";  // spaAR
        default: return "en";      // 1 engUS; 13 thaTH and 14 araAE, which the mod has no words in
    }
}

// Whether the game running in language `game` can draw text in language `asked` (as in the FPS Unlock's): the same
// one, or the two Spanish ones. Any other pair loses letters in the game's font.
bool game_draws(const char* asked, const char* game) {
    if (std::strcmp(asked, game) == 0) return true;
    const auto spanish = [](const char* c) { return std::strcmp(c, "es") == 0 || std::strcmp(c, "es-419") == 0; };
    return spanish(asked) && spanish(game);
}

}  // namespace

void gamelang_test(int) {
    core::startlog::error(PRODUCT_TAG "TestLanguage: not ported to Elden Ring yet: left out (Steam's language for the game decides)");
}

void gamelang_init(const char* override_name, const wchar_t* game_dir) {
    g_dir = game_dir ? game_dir : L"";
    if (const char* code = lang_from_name(override_name)) {
        LOG_INFO("Language: the INI's Language key names %s (%s)", code, override_name);
        g_asked = code;
        lang_set_page(code, g_dir.c_str());
    }
}

void gamelang_tick() {
    if (!addr::kTextLanguage.rva || !addr::kCSMenuMan.rva) return;
    if (!*reinterpret_cast<void* const volatile*>(core::va(addr::kCSMenuMan))) return;
    const int id = *reinterpret_cast<const volatile int*>(core::va(addr::kTextLanguage));
    if (id == g_seen) return;
    g_seen = id;
    const char* game = code_of(id);
    LOG_INFO("Language: the game runs in its language %d (%s)", id, game);
    const bool use_asked = g_asked && game_draws(g_asked, game);
    if (g_asked && !use_asked) {
        LOG_INFO("Language: the INI's Language (%s) is used for the mod's own page; the text the game draws stays in "
                 "the game's language (%s), as its font lacks the other's letters", g_asked, game);
    }
    lang_set(use_asked ? g_asked : game, g_dir.c_str());
    settingspage_refresh();
}
