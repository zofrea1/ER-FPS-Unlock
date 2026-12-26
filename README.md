# Elden Ring FPS Unlock

A higher frame rate for Elden Ring, with what the game counts in frames put right, faster loads and a settings page in the game.

**This mod is for offline play.** Its launcher starts the game without Easy Anti-Cheat and keeps it away from FromSoftware's servers, so there are no summons, messages or invasions while it is on. For playing with friends there is Prepare to Co-op for Elden Ring, which has all of this built in.

**Both mods can be installed at the same time.** Each has its own start program and its own folder, and only the one you start is loaded: `ER-FPS-Unlock.exe` for your normal characters with a higher frame rate, `PrepareToCoop-ER.exe` for the co-op with its own characters. (For Dark Souls and Dark Souls III it is one or the other, because the two mods have the same file name there.)

## What it does

The game holds 60 frames a second and switches every display to 60 Hz in fullscreen. The page *Frame rate* of the settings, and `[FPSUnlock]` in the settings file, change that:

- **A higher frame rate**, or a lower one for a handheld such as the Steam Deck (`MaxFPS`): the settings page has steps of one or two frames from 30 to 90, and the INI takes any whole number from 30 to 1000. In fullscreen the game uses your display's fastest refresh rate (`FullscreenRefreshRate`). Vertical sync can be turned off (`VSync`). With it on, the frame rate cannot go above the display's refresh rate.
- **The right timing at any frame rate**: what the game counts in frames is put right. It is listed under [What it puts right](#what-it-puts-right).
- **HDR in a window**: the game has HDR in fullscreen only, and sets it to off when you open its options in a window. Now it works in a borderless and an ordinary window too, as long as HDR is on in Windows for that display. The game's own *HDR* option turns it on and off.
- **Faster loads** (`FasterLoads`): behind a loading screen the game loads at full speed. By itself it does so by one step a frame and at the lowest priority, so that a busy PC or a low frame rate makes loads longer.
- **A rare crash of the game's own at the start is mended**: at every start the game reads on past the end of one of its files in memory. Now and then it also wrote there, and could crash. It stops at the end now.
- **No logos at the start** (`SkipIntro`): the game goes straight to its title screen, at the start and when you return to it.
- **A crash of the game's own as it closes is mended**: with the Shadow of the Erdtree DLC the game could end with an error after everything was saved.
- **Field of view** and **game speed**, in percent.

## What it puts right

Elden Ring's speed is not tied to the frame rate: the game measures its steps itself. But some things it does once a frame, with a number made for 60 frames a second. The mod gives them the time that has really passed, by the frame rate that your PC really holds. There is no setting for it, and from 55 to 65 frames a second the four about the stick, enemies and bodies are left as the game has them.

| What | The game by itself above 60 | Below 60 |
| --- | --- | --- |
| The barrels thrown by the Warhawks of Stormveil | Above about 70 they stay in the claws, and nothing is thrown. | They are thrown as at 60. |
| The push on such a barrel in flight | Twice as strong at 120. | Two thirds as strong at 40. Put right too. |
| Enemies that can parry | They throw their dice on every frame of your attack, so they parry more often. | Left as it is: they look no more than once a frame. |
| A quick turn of the stick | It stops your run for a moment at 60, and no longer does at a higher rate. | A slower turn stops it too. Put right too. |
| Enemies standing aside for each other, and how they turn (two places) | They wait half as long at 120, and turn more sharply. | They wait longer and turn wider. Put right too. |
| Bodies going limp | In a quarter of a second at 120 in the place of half a second. | They take longer. Put right too. |
| The longer waits in the game's scripts, some 25, most of them in the Land of Shadow | Over in half the time at 120. | They take longer. Those of 30 frames and more are put right too. |

**A crash in fights with human opponents, such as invaders, is mended.** The memory of the enemies' scripts is cleaned twice a second. An opponent who fights like a player sometimes fills it with every frame for a moment, and from about 115 frames a second it could run full before the next cleaning. The game then closed without a message. It is now cleaned after as many frames as at 60.

**How sure this is.** The barrels were watched in the game at 60, 90, 120 and 240 frames a second, with and without the mod. The others come from reading the game's code and have not been compared in the game. The code was searched for steps of a thirtieth and a sixtieth of a second, and all of the scripts were read for races like the barrels'.

**Not looked into**: whatever moves by a share of its way each frame, as some things do in Dark Souls III, such as a sprint along a wall, feet on stairs, heads that turn towards somebody, the glow of items on the ground, the fading light of a status effect, gauges and the rune counter, and plants and cloths pushed by effects. At a high frame rate these may be faster than at 60.

## Install

1. Unpack the download into the game's `Game` folder, beside `eldenring.exe`: `ER-FPS-Unlock.exe` and the folder `FPSUnlock`.
2. Start `ER-FPS-Unlock.exe` with Steam running.

Your characters are your usual ones. To play normally, start Elden Ring from Steam as always: nothing of this mod is loaded then. To remove the mod, delete the two.

Why a launcher of its own: Steam starts the game with Easy Anti-Cheat, and with that no mod may be loaded. `ER-FPS-Unlock.exe` starts the game without it. There is no DLL in the game's folder that a normal start could find.

**On the Steam Deck and other Linux PCs**, copy `launch_elden_ring.sh` from the download into the `Game` folder too. In Steam, open Elden Ring's *Properties*, *General*, and put this line into *Launch Options*:

`/bin/bash ./launch_elden_ring.sh %command%`

From then on *Play* asks what to start: this mod (**Y**), or the normal game online (**B**). It works in Game Mode with the controller or the touchscreen. A co-op mod that is installed is offered as well.

What was tested: this mod by itself on one PC with Windows 11; the same frame rate part inside Prepare to Co-op on three PCs, and on a Steam Deck at about 40 frames a second. Whole playthroughs and other mods have not been tested.

It knows version 2.7.2.0 of the game. With another version the game runs as it is, and a message says so.

## Settings

Press **F1**, or **Y** on a controller in the pause menu. The page writes what you change into `FPSUnlock\ER-FPS-Unlock.ini`.

| Key | Default | What it does |
| --- | --- | --- |
| `MaxFPS` | `120` | The highest frame rate the game runs at, 30 to 1000. Keep it a little below what your PC holds in busy places, and below your display's refresh rate. |
| `FullscreenRefreshRate` | `0` | In fullscreen. `0`: your display's fastest rate at the game's resolution. A number: that many Hz. `-1`: the game's own 60 Hz. |
| `VSync` | `true` | `false`: frames do not wait for the display. |
| `FasterLoads` | `true` | Loading screens end sooner. |
| `SkipIntro` | `true` | Straight to the title screen. |
| `FieldOfView` | `100` | In percent of the game's own, 50 to 200. |
| `GameSpeed` | `100` | In percent, 10 to 500. |
| `SettingsMenu`, `SettingsMenuKey` | `true`, `F1` | The settings page, and its key: F1 to F12, or none. |
| `Language` | `auto` | The page's language: the game's, or a language's name in English. |

## Help and bug reports

Send the log with a report: `FPSUnlock\ER-FPS-Unlock.log`, and the `.dmp` file beside it when there is one. The log holds the game folder's path.

## Build

Visual Studio 2022 with the C++ tools: `build.bat` (a test build, with a save folder of its own), `build.bat release`. The build fetches dearxan's release once and checks its SHA-256.

`src/er` and `src/common` are also what Prepare to Co-op for Elden Ring is built from: it compiles `sources.txt` with names, message boxes and an address table of its own in the place of `standalone/`. `src/common` comes from the FPS Unlock for Dark Souls 1; `tools/common_check.py` says whether the two are the same.

## Credits and licenses

The FPS Unlock is under the GNU General Public License, version 3 or later (`LICENSE`); its `src/common` is under the MIT License. `NOTICE.md` names everything that is built in. dearxan by tremwil switches off the game's Arxan protection; SafetyHook by cursey and Zydis by zyantific change the game's code in memory; uberhalit's *Elden Ring FPS Unlocker and More* showed where the game keeps its frame time, its refresh rate, its field of view and its speed.
