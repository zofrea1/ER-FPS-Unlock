// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Pictures drawn over a finished frame with Direct3D 12, on the queue the swap chain presents from. Knows nothing of the
// game (overlay.cpp does), so that a small program can test it without one (tools/overlay_test).
//
// All of it is our own: command allocators, one command list, a fence, two descriptor heaps, a texture for each slot. Of
// the game's, only the queue is used, and the back buffer inside frame(): nothing of it is held afterwards, so the game's
// ResizeBuffers never finds a reference of ours. Our list goes onto the queue right before the present, so a wait of the
// game's for that queue (it makes one before every resize) covers it.
#include "settingspage.h"

struct IDXGISwapChain;
struct ID3D12CommandQueue;

namespace overlay12 {

constexpr int kSlots = 8;     // a texture each; a slot's picture is copied again only when its version or size changes
constexpr int kPictures = 8;  // at most, in one frame

struct Picture {
    const SettingsPageImage* img;
    int slot;
    int x, y;  // the top left corner, in pixels of the back buffer
};

enum class Result {
    kNothing,   // nothing to do: nothing was put on the queue
    kDone,      // the pictures are on the queue (and the shot is written)
    kSkipped,   // not this frame: the graphics card is many frames behind
    kFailed,    // see error(); tried again after some seconds, or at once on another device
};

// Before the present, on the presenting thread. HDR: the back buffer holds PQ values (BT.2020), with WHITE nits for the
// pictures' white. SHOT: a file that gets the frame, the pictures included, as a 32-bit BMP (waits for the graphics card);
// null or "": none. *SHOT_WRITTEN says whether it was.
Result frame(IDXGISwapChain* swap_chain, ID3D12CommandQueue* queue, bool hdr, float white, const Picture* list, int count,
             const wchar_t* shot = nullptr, bool* shot_written = nullptr);

// Why the last frame() failed: "CreateCommittedResource (texture): 0x887A0005, device removed: 0x887A0006".
const char* error();

// Everything of ours let go (after the graphics card is done with it).
void drop();

}  // namespace overlay12
