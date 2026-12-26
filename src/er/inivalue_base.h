// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring (as Dark Souls III): the INI's values as the mod takes them. A value that cannot stand (out of range, no number, neither
// true nor false, empty, too long) never turns the co-op off: it is put right, to the nearest value its key takes or to
// its default, and noted for one line in the log (extension.cpp). The settings page hands its rows' values through the
// same functions (coop.cpp), as it shows an INI value that is none of its choices as it stands in the file. Plain C++ and
// nothing of Windows (DllMain reads the INI; a test program tries every key).

#include <cctype>
#include <cstdlib>
#include <string>
#include <vector>

namespace inivalue {

struct Range {
    int low, high;
};
// The log's lines on the values that were put right. The player's file is never changed for it.
using Notes = std::vector<std::string>;

// A value as the log says it: short, on one line.
inline std::string quoted(const std::string& value) {
    std::string s = value;
    if (s.size() > 40) {
        size_t n = 40;
        while (n && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;  // whole UTF-8 characters
        s = s.substr(0, n) + "...";
    }
    for (char& c : s) {
        if (static_cast<unsigned char>(c) < 0x20) c = ' ';
    }
    return "\"" + s + "\"";
}

inline void note(Notes* notes, const char* key, const std::string& value, const std::string& why, const std::string& used) {
    if (!notes) return;
    notes->push_back(value.empty() ? std::string(key) + " has no value: " + used + " is used"
                                   : std::string(key) + " = " + quoted(value) + " " + why + ": " + used + " is used");
}

inline std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// The number a value begins with ("80%", "5 minutes", "1,5"). False: none.
inline bool number(const std::string& value, double* out) {
    std::string v = value;
    for (char& c : v) {
        if (c == ',') c = '.';
    }
    const size_t digit = v.find_first_not_of("+-.");
    if (digit == std::string::npos || digit > 2 || v[digit] < '0' || v[digit] > '9') return false;  // (nan, inf too)
    char* end = nullptr;
    const double d = std::strtod(v.c_str(), &end);
    if (end == v.c_str()) return false;
    *out = d > 1e9 ? 1e9 : d < -1e9 ? -1e9 : d;
    return true;
}

inline bool off(const std::string& value) {
    const std::string v = lower(value);
    return v == "off" || v == "none" || v == "no" || v == "false";
}

inline std::string within(const Range& r) {
    return "is not within " + std::to_string(r.low) + " to " + std::to_string(r.high);
}

// A whole number within `r`; `now`: what the key has without this line. Off: the least.
inline int whole(const char* key, const std::string& value, const Range& r, int now, Notes* notes) {
    double d = 0;
    if (!number(value, &d)) {
        const int put = off(value) ? r.low : now;
        note(notes, key, value, "is no number", std::to_string(put));
        return put;
    }
    const int n = static_cast<int>(d);
    if (n >= r.low && n <= r.high) return n;
    const int put = n < r.low ? r.low : r.high;
    note(notes, key, value, within(r), std::to_string(put));
    return put;
}

// true or false. A slip of the pen ("ture", "fasle", "of") counts as what it begins like.
inline bool yes_no(const char* key, const std::string& value, bool now, Notes* notes) {
    const std::string v = lower(value);
    if (v == "1" || v == "true" || v == "yes" || v == "on") return true;
    if (v == "0" || v == "false" || v == "no" || v == "off") return false;
    const auto begins = [&v](const char* with) { return v.rfind(with, 0) == 0; };
    double d = 0;
    const bool put = number(v, &d)                                                                  ? d != 0
                     : begins("t") || begins("y") || begins("on") || begins("en")                   ? true
                     : begins("f") || begins("n") || begins("of") || begins("dis")                  ? false
                                                                                                    : now;
    note(notes, key, value, "is neither true nor false", put ? "true" : "false");
    return put;
}

}  // namespace inivalue
