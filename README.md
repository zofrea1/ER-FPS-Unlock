# Elden Ring FPS Unlock

A higher frame rate for Elden Ring, with what the game counts in frames put right, faster loads and a settings page in the game.

**This mod is for offline play.** Its launcher starts the game without Easy Anti-Cheat and keeps it away from FromSoftware's servers, so there are no summons, messages or invasions while it is on. For playing with friends there is Prepare to Co-op for Elden Ring, which has all of this built in: use one of the two, not both.

## What it does

The game holds 60 frames a second and switches every display to 60 Hz in fullscreen. The page *Frame rate* of the settings, and `[FPSUnlock]` in the settings file, change that:

- **A higher frame rate**, or a lower one for a handheld such as the Steam Deck (`MaxFPS`): the settings page has steps of one or two frames from 30 to 90, and the INI takes any whole number from 30 to 1000. In fullscreen the game uses your display's fastest refresh rate (`FullscreenRefreshRate`). Vertical sync can be turned off (`VSync`). With it on, the frame rate cannot go above the display's refresh rate.
- **Speed is not tied to the frame rate**: the game measures its steps itself. What it counts in frames instead is put right, by the frame rate that your PC really holds:
  - Above 60 frames a second, the barrels thrown by the Warhawks of Stormveil leave their claws again (they stayed there above about 70), and enemies that can parry do so no more often than at 60.
  - Above and below 60, for example at 40 on a handheld: a quick turn of the stick stops your run as it does at 60, no more and no less often; enemies stand aside for each other for as long, and turn as quickly; a body goes limp in the same time; and the longer waits in the game's scripts, most of them in the Land of Shadow, take the same time.
- **Faster loads** (`FasterLoads`): behind a loading screen the game loads at full speed. By itself it does so by one step a frame and at the lowest priority, so that a busy PC or a low frame rate makes loads longer.
- **A rare crash of the game's own at the start is mended**: at every start the game reads on past the end of one of its files in memory. Now and then it also wrote there, and could crash. It stops at the end now.
- **No logos at the start** (`SkipIntro`): the game goes straight to its title screen, at the start and when you return to it.
- **A crash of the game's own as it closes is mended**: with the Shadow of the Erdtree DLC the game could end with an error after everything was saved.
- **Field of view** and **game speed**, in percent.

## Install

1. Unpack the download into the game's `Game` folder, beside `eldenring.exe`: `ER-FPS-Unlock.exe` and the folder `FPSUnlock`.
2. Start `ER-FPS-Unlock.exe` with Steam running.

Your characters are your usual ones. To play normally, start Elden Ring from Steam as always: nothing of this mod is loaded then. To remove the mod, delete the two.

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
