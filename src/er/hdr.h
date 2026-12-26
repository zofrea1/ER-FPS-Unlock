// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: its HDR outside fullscreen, in a borderless or an ordinary window.
//
// The game itself has HDR in fullscreen only. There it tells the display, through the graphics card maker's library, that its
// picture is HDR10 (10 bits, PQ, BT.2020), and asks "is HDR on?" (kHdrShown) as each frame begins. Everything else goes
// by that answer: the tone mapping, the menus' colours and the brightness pages. In a window the answer is always no, the
// row HDR in the options is grey, and opening the options sets it to off.
//
// A window's picture is put on the display by Windows, which takes HDR10 from it when HDR is on in Windows for that
// display and the swap chain says what it holds (SetColorSpace1). So in a window, with HDR on in the game's options:
//   - Windows' HDR is on for the display that the window is on: the answer is yes, the game draws the HDR picture that it
//     draws in fullscreen, and we name the colour space. The row HDR can be chosen, so nothing turns it off.
//   - It is not: everything is as the game has it.
// Asked twice a second, so that Windows' switch (Win+Alt+B) and a move to another display count while the game runs. Fullscreen
// is the game's own: there the swap chain has its ordinary colour space again and the maker's library does the rest.
// No setting: the game's own HDR is the switch.

#include <cstdint>

struct IDXGISwapChain;

// The game's swap chain object (made by 0x1EA01B0), as far as it is read here.
struct GameSwapChain {
    IDXGISwapChain* dxgi;
    uint8_t unread[0x18];
    void* output;        // +20h: the display last told about HDR
    uint8_t hdr_set;     // +28h: it was told to take HDR (fullscreen)
    uint8_t hdr_failed;  // +29h: ... and refused
    uint8_t unread2[6];
    uint8_t hdr_off;     // +30h: HDR is off in the game's options (1 until they are loaded)
    uint8_t unread3;
    uint8_t flags;       // +32h: 4: made for HDR (the maker's library knew an HDR display at the start)
};

namespace hdr {

// Before the game makes its swap chain, with the hook on its present function in: two more hooks. Nothing is logged.
void early();
// The presenting thread, before the game's present: the display, the colour space, the log's line.
void frame(GameSwapChain* game);
// The picture that is presented now holds PQ values (the presenting thread, after frame()).
bool shown(const GameSwapChain* game);
// A fault in frame(): everything is as the game has it from now on.
void stop();
// The start-up thread: what went in, into the log.
void report();
// Diagnostics: `hdr` says what the log's line says.
bool command(const char* line, char* reply, unsigned size);

}  // namespace hdr
