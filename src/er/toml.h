// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// As much of TOML as the settings files of mod loaders use (me3's .me3 profiles, Mod Engine 2's config_*.toml): read into a tree, changed,
// written again. What is not text, a list or a table is kept as it stands (numbers, dates, true and false), so that a key this does not know
// goes through unchanged. Written is every key of the first level on one line (tables and lists inline), which is the same file to a reader.
// No Windows here: the tests compile this alone.

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace toml {

struct Value;
using Table = std::vector<std::pair<std::string, Value>>;  // in the file's order

struct Value {
    enum Kind { kRaw, kText, kList, kTable } kind = kRaw;
    std::string text;         // kRaw: as written; kText: the text itself (UTF-8)
    std::vector<Value> list;  // kList
    Table table;              // kTable
    bool closed = false;      // an inline table or list: nothing is added to it from outside

    static Value of(const std::string& s) { Value v; v.kind = kText; v.text = s; return v; }
    static Value of(const char* s) { return of(std::string(s)); }
    static Value of(bool b) { Value v; v.text = b ? "true" : "false"; return v; }
    static Value tables() { Value v; v.kind = kList; return v; }
    static Value group() { Value v; v.kind = kTable; return v; }

    Value* find(const std::string& key) {
        for (auto& e : table) if (e.first == key) return &e.second;
        return nullptr;
    }
    const Value* find(const std::string& key) const { return const_cast<Value*>(this)->find(key); }
    void set(const std::string& key, Value v) {
        if (Value* old = find(key)) *old = std::move(v);
        else table.emplace_back(key, std::move(v));
    }
    void erase(const std::string& key) {
        for (size_t i = 0; i < table.size(); ++i) if (table[i].first == key) { table.erase(table.begin() + static_cast<ptrdiff_t>(i)); return; }
    }
    std::string text_of(const std::string& key) const {
        const Value* v = find(key);
        return v && v->kind == kText ? v->text : std::string{};
    }
    // Is `key` off? (A key that is not there is `missing`.)
    bool is(const std::string& key, bool missing) const {
        const Value* v = find(key);
        return v && v->kind == kRaw ? v->text == "true" : missing;
    }
};

class Reader {
public:
    // The file's tree; *error: what could not be read, and on which line ("": nothing).
    Value read(const std::string& s, std::string* error) {
        s_ = s;
        if (s_.size() >= 3 && !s_.compare(0, 3, "\xEF\xBB\xBF")) at_ = 3;
        Value root = Value::group();
        Value* here = &root;
        while (ok_) {
            blank(true);
            if (at_ >= s_.size()) break;
            if (s_[at_] == '[') {
                const bool many = s_.compare(at_, 2, "[[") == 0;
                at_ += many ? 2 : 1;
                const std::vector<std::string> path = keys();
                blank(false);
                if (!ok_ || s_.compare(at_, many ? 2 : 1, many ? "]]" : "]") != 0) { fail("a [table]'s name"); break; }
                at_ += many ? 2 : 1;
                here = open(&root, path, many);
                if (!here) { fail("a [table] that is a value already"); break; }
            } else {
                pair(here);
            }
            line_end();
        }
        *error = error_;
        return root;
    }

private:
    std::string s_, error_;
    size_t at_ = 0;
    int deep_ = 0;
    bool ok_ = true;

    void fail(const char* what) {
        if (!ok_) return;
        ok_ = false;
        int line = 1;
        for (size_t i = 0; i < at_ && i < s_.size(); ++i) line += s_[i] == '\n';
        error_ = std::string("line ") + std::to_string(line) + ": " + what;
    }
    char c() const { return at_ < s_.size() ? s_[at_] : '\0'; }
    void blank(bool lines) {
        while (at_ < s_.size()) {
            const char x = s_[at_];
            if (x == ' ' || x == '\t' || x == '\r' || (lines && x == '\n')) ++at_;
            else if (x == '#') while (at_ < s_.size() && s_[at_] != '\n') ++at_;
            else break;
        }
    }
    void line_end() {
        if (!ok_) return;
        blank(false);
        if (at_ < s_.size() && s_[at_] != '\n') fail("something after the value");
    }
    static bool bare(char x) { return (x >= 'a' && x <= 'z') || (x >= 'A' && x <= 'Z') || (x >= '0' && x <= '9') || x == '_' || x == '-'; }
    std::vector<std::string> keys() {
        std::vector<std::string> out;
        while (ok_) {
            blank(false);
            if (c() == '"' || c() == '\'') {
                out.push_back(quoted());
            } else {
                const size_t from = at_;
                while (bare(c())) ++at_;
                if (at_ == from) { fail("a key"); break; }
                out.push_back(s_.substr(from, at_ - from));
            }
            blank(false);
            if (c() != '.') break;
            ++at_;
        }
        return out;
    }
    // The table of a header. A list of tables on the way: its last one.
    Value* open(Value* root, const std::vector<std::string>& path, bool many) {
        Value* t = root;
        for (size_t i = 0; i < path.size(); ++i) {
            const bool last = i + 1 == path.size();
            Value* v = t->find(path[i]);
            if (!v) {
                t->table.emplace_back(path[i], last && many ? Value::tables() : Value::group());
                v = &t->table.back().second;
            }
            if (v->closed) return nullptr;
            if (last && many) {
                if (v->kind != Value::kList) return nullptr;
                v->list.push_back(Value::group());
                return &v->list.back();
            }
            if (v->kind == Value::kList) {
                if (v->list.empty() || v->list.back().kind != Value::kTable) return nullptr;
                v = &v->list.back();
            }
            if (v->kind != Value::kTable) return nullptr;
            t = v;
        }
        return t;
    }
    void pair(Value* into) {
        const std::vector<std::string> path = keys();
        blank(false);
        if (!ok_ || path.empty()) return;
        if (c() != '=') return fail("a key without =");
        ++at_;
        Value v = value();
        if (!ok_) return;
        for (size_t i = 0; i + 1 < path.size(); ++i) {
            if (!into->find(path[i])) into->table.emplace_back(path[i], Value::group());
            into = into->find(path[i]);
            if (into->kind != Value::kTable) return fail("a key in something that is no table");
        }
        if (into->find(path.back())) return fail("a key for the second time");
        into->table.emplace_back(path.back(), std::move(v));
    }
    Value value() {
        blank(false);
        Value v;
        if (++deep_ > 64) fail("too many brackets");
        if (!ok_) { --deep_; return v; }
        if (c() == '"' || c() == '\'') {
            v.kind = Value::kText;
            v.text = quoted();
        } else if (c() == '[') {
            v.kind = Value::kList;
            v.closed = true;
            ++at_;
            for (blank(true); ok_ && c() != ']'; blank(true)) {
                v.list.push_back(value());
                blank(true);
                if (c() == ',') ++at_;
                else if (c() != ']') fail("a list without its end");
            }
            ++at_;
        } else if (c() == '{') {
            v.kind = Value::kTable;
            ++at_;
            for (blank(true); ok_ && c() != '}'; blank(true)) {
                pair(&v);
                blank(true);
                if (c() == ',') ++at_;
                else if (c() != '}') fail("a { table without its end");
            }
            ++at_;
            v.closed = true;
        } else {
            const size_t from = at_;
            while (at_ < s_.size() && !std::char_traits<char>::find(",]}#\r\n", 6, s_[at_])) ++at_;
            size_t to = at_;
            while (to > from && (s_[to - 1] == ' ' || s_[to - 1] == '\t')) --to;
            v.text = s_.substr(from, to - from);
            if (v.text.empty()) fail("a key without a value");
        }
        --deep_;
        return v;
    }
    static void utf8(uint32_t u, std::string* out) {
        if (u < 0x80) *out += static_cast<char>(u);
        else if (u < 0x800) { *out += static_cast<char>(0xC0 | u >> 6); *out += static_cast<char>(0x80 | (u & 63)); }
        else if (u < 0x10000) { *out += static_cast<char>(0xE0 | u >> 12); *out += static_cast<char>(0x80 | (u >> 6 & 63)); *out += static_cast<char>(0x80 | (u & 63)); }
        else { *out += static_cast<char>(0xF0 | u >> 18); *out += static_cast<char>(0x80 | (u >> 12 & 63)); *out += static_cast<char>(0x80 | (u >> 6 & 63)); *out += static_cast<char>(0x80 | (u & 63)); }
    }
    std::string quoted() {
        const char q = s_[at_];
        const std::string three(3, q);
        const bool many = s_.compare(at_, 3, three) == 0;
        at_ += many ? 3 : 1;
        if (many && c() == '\r') ++at_;
        if (many && c() == '\n') ++at_;
        std::string out;
        for (;;) {
            if (at_ >= s_.size() || (!many && s_[at_] == '\n')) { fail("a text without its end"); return out; }
            if (many ? s_.compare(at_, 3, three) == 0 : s_[at_] == q) {
                at_ += many ? 3 : 1;
                while (many && c() == q) { out += q; ++at_; }  // (up to two of its own stand before the end)
                return out;
            }
            if (q == '\'' || s_[at_] != '\\') { out += s_[at_++]; continue; }
            const char e = at_ + 1 < s_.size() ? s_[at_ + 1] : '\0';
            at_ += 2;
            switch (e) {
            case 'b': out += '\b'; break;
            case 't': out += '\t'; break;
            case 'n': out += '\n'; break;
            case 'f': out += '\f'; break;
            case 'r': out += '\r'; break;
            case 'e': out += '\x1B'; break;
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case 'u': case 'U': case 'x': {
                const size_t n = e == 'x' ? 2 : e == 'u' ? 4 : 8;
                uint32_t u = 0;
                for (size_t i = 0; i < n; ++i, ++at_) {
                    const char h = c();
                    const int d = h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10 : h >= 'A' && h <= 'F' ? h - 'A' + 10 : -1;
                    if (d < 0) { fail("a \\u without its digits"); return out; }
                    u = u << 4 | static_cast<uint32_t>(d);
                }
                utf8(u, &out);
                break;
            }
            case ' ': case '\t': case '\r': case '\n':
                if (many) { --at_; while (c() == ' ' || c() == '\t' || c() == '\r' || c() == '\n') ++at_; break; }
                [[fallthrough]];
            default: fail("a \\ with something that is no escape (a path wants ' ' or two \\)"); return out;
            }
        }
    }
};

inline std::string quote(const std::string& s) {
    std::string out = "\"";
    for (const char x : s) {
        const auto u = static_cast<unsigned char>(x);
        if (x == '"' || x == '\\') { out += '\\'; out += x; }
        else if (u < 0x20 || u == 0x7F) {
            static const char kHex[] = "0123456789ABCDEF";
            out += "\\u00"; out += kHex[u >> 4]; out += kHex[u & 15];
        } else out += x;
    }
    return out + '"';
}
inline std::string key_of(const std::string& k) {
    for (const char x : k) if (!((x >= 'a' && x <= 'z') || (x >= 'A' && x <= 'Z') || (x >= '0' && x <= '9') || x == '_' || x == '-')) return quote(k);
    return k.empty() ? "\"\"" : k;
}
inline std::string write_inline(const Value& v) {
    if (v.kind == Value::kRaw) return v.text;
    if (v.kind == Value::kText) return quote(v.text);
    std::string out = v.kind == Value::kList ? "[" : "{";
    bool first = true;
    for (const Value& e : v.list) { out += first ? " " : ", "; first = false; out += write_inline(e); }
    for (const auto& e : v.table) { out += first ? " " : ", "; first = false; out += key_of(e.first) + " = " + write_inline(e.second); }
    return out + (first ? "" : " ") + (v.kind == Value::kList ? "]" : "}");
}
inline std::string write(const Value& root) {
    std::string out;
    for (const auto& e : root.table) out += key_of(e.first) + " = " + write_inline(e.second) + "\n";
    return out;
}

}  // namespace toml
