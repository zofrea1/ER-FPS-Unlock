// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: a fault of the game's own that crashes it now and then while it starts (seen twice, on 2026-12-23 and 12-24).
//
// At every start the game cuts two lists for text that runs from right to left, UnicodeData and BidiBrackets, into lines
// with the C library's strtok, in the very buffers their files were read into. No zero stands behind such a file's text. So
// after the last line strtok looks for one more in the memory behind the buffer, and puts a zero over the next line end that
// it finds there. UnicodeData fills its block of the heap to the last byte, and what follows is the header of the heap's
// last free block, with the address of the heap's end: if that has a byte 0Ah in it (about one start in 128), the heap ends
// in the middle of itself from then on, and the game crashes when it gives back what lies at that place.
//
// The text's own last line end becomes the zero, before the game cuts it: strtok would put one there anyway, and it stops
// at a text's end. One byte, in the game's own buffer. No setting: this belongs to every run with the co-op.

#include <cstddef>
#include <cstdint>

namespace startfault {

// The game's main thread, before the game runs (dllmain.cpp, early()).
void early();

// What was done to one text.
struct Ended {
    enum What { Mended, NotThere, Unreadable, OtherEnd, NotWritten } what = NotThere;
    uint8_t last = 0;  // the text's last byte, as the file has it
    bool hit = false;  // the game would have written behind the text this time
};

// Whether the game's loop (1211C20) writes behind a text that ends in a line end. `tail`: the text's last bytes, `behind`:
// those after it. The line after the last one is looked for with other line ends when the last one was a remark or blank.
// For the log only, and for texts without 0Dh, as both files are.
inline bool writes_behind(const char* tail, size_t size, const char* behind, size_t n) {
    size_t end = size;
    while (end && tail[end - 1] == '\n') --end;
    size_t first = end;
    while (first && tail[first - 1] != '\n') --first;
    bool blank = true;
    for (size_t i = first; i < end; ++i) blank = blank && (tail[i] == ' ' || (tail[i] >= '\t' && tail[i] <= '\r'));
    const bool both = blank || tail[first] == '#' || tail[first] == ';';
    const auto line_end = [both](char c) { return c == '\n' || (both && c == '\r'); };
    size_t i = 0;
    while (i < n && line_end(behind[i])) ++i;  // strtok steps over these, and writes nothing
    while (i < n && behind[i] && !line_end(behind[i])) ++i;
    return i < n && behind[i];
}

// Ends the text with a zero. `Memory`: guarded read(address, out, n) and write(address, in, n), false when it cannot. A text
// that is not as the file has always been (its last byte is no line end) is left alone.
template <class Memory>
Ended end_text(const Memory& memory, uintptr_t text, uint32_t size) {
    Ended e;
    if (!text || !size) return e;
    char tail[256];
    const size_t n = size < sizeof(tail) ? size : sizeof(tail);
    if (!memory.read(text + size - n, tail, n)) {
        e.what = Ended::Unreadable;
        return e;
    }
    e.last = static_cast<uint8_t>(tail[n - 1]);
    if (e.last != '\n') {
        e.what = Ended::OtherEnd;
        return e;
    }
    char behind[64] = {};
    size_t b = 0;
    while (b < sizeof(behind) && memory.read(text + size + b, &behind[b], 1) && behind[b]) ++b;
    e.hit = writes_behind(tail, n, behind, b);
    const char zero = 0;
    e.what = memory.write(text + size - 1, &zero, 1) ? Ended::Mended : Ended::NotWritten;
    return e;
}

}  // namespace startfault
