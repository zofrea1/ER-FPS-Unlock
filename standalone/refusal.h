// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// The words of the message boxes, for the build that runs by itself (product.h). Plain text, nothing of Windows.

#include <string>

namespace refusal {

constexpr const char* kPlayNormally = "To play normally: close the game and start Elden Ring from Steam, as always.";
constexpr const char* kSeeLog = "See ER-FPS-Unlock.log in the FPSUnlock folder.";

// The FPS Unlock is off for a run. `why`: one sentence, without its full stop. `seamless`: Seamless Co-op is in the game.
inline std::string text(const std::string& why, bool seamless = false) {
    return "The FPS Unlock is off for this run: the game runs as it is, at 60 frames a second.\n\nWhy: " + why +
           "." + (seamless ? "\n\nSeamless Co-op goes on without it." : "") + "\n\nThe game stays cut off from FromSoftware's servers for this run.\n\n" + kPlayNormally + "\n\n" + kSeeLog;
}

// The launcher's box when it ended the game before its first instruction.
inline std::string not_started_text(const std::string& why) {
    return "Elden Ring was not started.\n\nWhy: " + why +
           ".\n\nWithout this the FPS Unlock cannot keep the changed game away from FromSoftware's servers, so it does not "
           "start it at all. No save was touched.\n\n" + kSeeLog;
}

// The launcher's box after the DLL has ended the running game (core/cutoff.cpp, close_game). Empty: no such word.
inline std::string said_text(const std::string& word) {
    if (word == "went-online") {
        return "Elden Ring tried to go online while the FPS Unlock was on.\n\nThe FPS Unlock has closed the game: "
               "FromSoftware's servers were not reached.\n\n" + std::string(kSeeLog);
    }
    if (word == "patch-gone") {
        return "Something undid the FPS Unlock's block of the game's login, and it could not be put back.\n\nThe FPS Unlock "
               "has closed the game: FromSoftware's servers were not reached.\n\nStart the game again. If this comes back, "
               "take out any other mod.\n\n" + std::string(kSeeLog);
    }
    return "";
}

// The box of a second start whose first copy has no window that answers (core/secondcopy.h). ASCII.
inline std::string second_copy_text() {
    return "Elden Ring is already running, and only one copy of it can run at a time. This one closes now. It has "
           "not touched any save.\n\n"
           "The other copy has no window, or one that does not answer. It may still be starting or closing: wait half a "
           "minute and start the game again.\n\n"
           "If this message comes back, the other copy hangs. Open the Task Manager (Ctrl+Shift+Esc), end "
           "eldenring.exe on the Details tab, and start the game again. On a Steam Deck or Linux, stop the game in "
           "Steam. A restart of the PC always helps. If somebody else is signed in on this PC too, the game may be "
           "running there.";
}

}  // namespace refusal
