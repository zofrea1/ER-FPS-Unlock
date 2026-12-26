// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#include "addr.h"

#include <cstdio>
#include <cstring>

namespace addr {

#define ER_DEFINE(name) Site name = {0, nullptr, 0, false, #name};
ER_ADDRESSES(ER_DEFINE)
#undef ER_DEFINE

namespace {

struct Entry {
    uint32_t rva;
    uint32_t size;
    bool encrypted;
};
struct Table {
    const char* version;
    uint32_t stamp;
    uint32_t image_size;
    const Entry* entries;
    const uint8_t* code;
};

#define ER_ADDRESS_TABLES
#include "addresses.inc"

#define ER_LIST(name) &name,
Site* const kSites[] = {ER_ADDRESSES(ER_LIST)};
#undef ER_LIST
constexpr size_t kCount = sizeof(kSites) / sizeof(kSites[0]);

const Table* g_table = nullptr;

}  // namespace

bool select(uint32_t stamp, uint32_t image_size) {
    for (const Table& t : kTables) {
        if (t.stamp != stamp || t.image_size != image_size) continue;
        const uint8_t* code = t.code;
        for (size_t i = 0; i < kCount; ++i) {
            const Entry& e = t.entries[i];
            kSites[i]->rva = e.rva;
            kSites[i]->size = e.size;
            kSites[i]->code = e.size ? code : nullptr;
            kSites[i]->encrypted = e.encrypted;
            code += e.size;
        }
        g_table = &t;
        return true;
    }
    return false;
}

const char* version() { return g_table ? g_table->version : ""; }

const char* supported_versions() {
    static char text[160] = "";
    if (!text[0]) {
        for (const Table& t : kTables) {
            if (text[0]) strncat_s(text, ", ", _TRUNCATE);
            strncat_s(text, t.version, _TRUNCATE);
        }
    }
    return text;
}

const Site* first_changed(bool neutered) {
    for (const Site* s : kSites) {
        if (s->code && (neutered || !s->encrypted) && !core::bytes_match(s->rva, s->code, s->size)) return s;
    }
    return nullptr;
}

const Site* below(uintptr_t rva) {
    const Site* best = nullptr;
    for (const Site* s : kSites) {
        if (s->rva && s->rva <= rva && (!best || s->rva > best->rva)) best = s;
    }
    return best;
}

std::string changed_list() {
    std::string out;
    for (const Site* s : kSites) {
        if (!s->code || core::bytes_match(s->rva, s->code, s->size)) continue;
        if (!out.empty()) out += ", ";
        out += s->name;
    }
    return out.empty() ? "none" : out;
}

}  // namespace addr
