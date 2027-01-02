// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Which of the big mods stands in a folder of files, by maps and enemies that it alone has: whatever loads it, and whatever its save file is
// called (Reforged has other endings for its second to fourth set of saves, and Mod Engine 2 names none). Three of the five, so that a new
// version may take one away and a small mod with one of them is not taken for the big one.

#include <windows.h>

#include <string>
#include <vector>

namespace modmark {

// The ending of its save file, as its own launcher has it: "cnv" The Convergence, "err" Elden Ring Reforged, "" neither.
inline const char* of_folder(const std::wstring& folder) {
    static const struct {
        const char* ending;
        const wchar_t* files[5];
    } kMarks[] = {
        {"cnv", {L"map\\mapstudio\\m17_00_00_00.msb.dcx", L"map\\mapstudio\\m31_80_00_00.msb.dcx", L"map\\mapstudio\\m31_81_00_00.msb.dcx",
                 L"map\\mapstudio\\m31_82_00_00.msb.dcx", L"map\\mapstudio\\m31_83_00_00.msb.dcx"}},
        {"err", {L"action\\script\\c7510.hks", L"action\\script\\c7520.hks", L"action\\script\\c7530.hks", L"action\\script\\c7540.hks",
                 L"action\\script\\c7560.hks"}},
    };
    for (const auto& m : kMarks) {
        int there = 0;
        for (const wchar_t* f : m.files) {
            const DWORD a = GetFileAttributesW((folder + L"\\" + f).c_str());
            there += a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
        }
        if (there >= 3) return m.ending;
    }
    return "";
}
inline const char* of_folders(const std::vector<std::wstring>& folders) {
    for (const std::wstring& f : folders) {
        const char* const e = of_folder(f);
        if (*e) return e;
    }
    return "";
}

}  // namespace modmark
