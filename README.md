# Elden Ring FPS Unlock

A higher frame rate for Elden Ring, with what the game counts in frames put right, faster loads and a settings page in the game.

**Download** from [NexusMods](https://www.nexusmods.com/eldenring/mods/12145) or from the Releases page here on GitHub.

**This mod is for offline play.** Its launcher starts the game without Easy Anti-Cheat and keeps it away from FromSoftware's servers, so there are no summons, messages or invasions while it is on. For playing with friends there is [Prepare to Co-op for Elden Ring](https://www.nexusmods.com/eldenring/mods/12146), which has all of this built in. If you play with Seamless Co-op by Yui, a second start program brings the two together: see [With Seamless Co-op](#with-seamless-co-op).

**Both mods can be installed at the same time.** Each has its own start program and its own folder, and only the one you start is loaded: `ER-FPS-Unlock.exe` for your normal characters with a higher frame rate, `PrepareToCoop-ER.exe` for the co-op with its own characters. A third way is `ER-FPS-Unlock-Seamless.exe`, for Seamless Co-op with the FPS Unlock. (For Dark Souls and Dark Souls III it is one or the other, because the two mods have the same file name there.)

**Questions or bug reports?** Join the [Discord server](https://discord.gg/qc2KFghCkw).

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
- **Rune Arcs from golden-eyed enemies** (`GoldenEyesRuneArc`): some enemies' eyes glow gold, and they give five times the runes. With the mod such an enemy may also drop a Rune Arc, beside what it drops anyway. The chance is 50% at 100 item discovery, 60% at 150, 67% at 200 and 80% at 400. Golden eyes are rare: about half of all enemies can have them, most of those with a chance of 1 in 200 and some with 1 in 100, thrown anew each time the enemies come back. If the whole world stood there at once, about 51 enemies of the base game and 24 in the Land of Shadow would have them.

## What it puts right

Elden Ring's speed is not tied to the frame rate: the game measures its steps itself. But some things it does once a frame, with a number made for 60 frames a second. The mod gives them the time that has really passed, by the frame rate that your PC really holds. There is no setting for it, and from 55 to 65 frames a second most of these are left as the game has them.

| What | The game by itself above 60 | Below 60 |
| --- | --- | --- |
| **Movement and camera** | | |
| A quick turn of the stick | It stops your run for a moment at 60, and no longer does at a higher rate. | A slower turn stops it too. Put right too. |
| Hips and feet on stairs and slopes | The body follows the ground in half the time at 120. | Right by itself. |
| The end of a slide down a slope | You come to rest sooner: after 4 cm at 240 in the place of 15. | You slide on for longer. Put right too. |
| The beginning of a slide | Above 258, a body that has come to a stop on a slope too steep to stand on stays there, and only creeps down it. | Right by itself. |
| The camera following you, its way to an area's own distance, height and angle, and the one that stays behind when you fall to your death | It is on you in half the time at 120. | It hangs back. Put right too. |
| The zoom of the telescope and of aiming | All the way in 0.08 seconds at 240 in the place of 0.33. | Slower. Put right too. |
| The range of the lock-on | It goes over to a new area's range sooner. | Later. Put right too. |
| Aiming a bow and looking through the telescope with the mouse | The same movement of your hand turns you half as far at 120, a quarter at 240. | Half as far again at 40. Put right too. |
| A flick of the mouse to another target | It has to be faster: four times as fast at 240. | A slower one does. Put right too. |
| **Enemies and combat** | | |
| The barrels thrown by the Warhawks of Stormveil | Above about 70 they stay in the claws, and nothing is thrown. | They are thrown as at 60. |
| The push on such a barrel in flight | Twice as strong at 120. | Two thirds as strong at 40. Put right too. |
| Enemies that can parry | They throw their dice on every frame of your attack, so they parry more often. | Left as it is: they look no more than once a frame. |
| Enemies far away or out of sight | They are moved once in 30 frames, in one long step: half a second at 60, an eighth at 240. In Dark Souls III such shorter steps let a soldier fall through the floor. Not seen in Elden Ring, whose places were made for the same long steps. | Left as it is. |
| Enemies standing aside for each other, and how they turn (two places) | They wait half as long at 120, and turn more sharply. | They wait longer and turn wider. Put right too. |
| Bodies going limp | In a quarter of a second at 120 in the place of half a second. | They take longer. Put right too. |
| A roll, and lying on the ground after a heavy blow: how long nothing can hit you | Both end 7 thousandths of a second sooner at 240: a roll of 0.442 seconds is one of 0.435. | Longer. Left as it is. |
| Attacks that stay and hit again | A few strike again a little sooner. | Much the same. |
| Effects that take health in every frame, such as the one the scripts give to four Guardian Golems | They take more: by the numbers 60% of a golem's health at 60, and all of it from about 100. | Left as it is. |
| The longer waits in the game's scripts, some 25, most of them in the Land of Shadow | Over in half the time at 120. | They take longer. Those of 30 frames and more are put right too. |
| **Picture** | | |
| Ribbons behind weapons, spells and shots | Half as long at 120, a quarter at 240. | Right by itself. |
| Swaying effects such as sparks, embers and leaves | They change their way more often. | Less often. Put right too. |
| Rings on water | They run twice as fast at 120. | Slower. Put right too. |
| Loose things, such as a dead body on a gentle slope | Laid to rest after a second at 240 in the place of four, though they still creep. | After a longer time. Left as it is. |
| Plants in the wind of an effect | They turn with it sooner. | Later. Put right too. |
| Small gauges, such as stamina and FP: the part behind a loss | It falls faster: in half the time at 120. | A little faster. Put right too. |
| The rune counter | It counts in half the time at 120. | Slower. Put right too. |
| The time played, in the menu and in the save | It counts less: a tenth less at 144, a quarter at 360. The same at 120 and 240. | Left as it is. |

**A crash in fights with human opponents, such as invaders, is mended.** The memory of the enemies' scripts is cleaned twice a second. An opponent who fights like a player sometimes fills it with every frame for a moment, and from about 115 frames a second it could run full before the next cleaning. The game then closed without a message. It is now cleaned after as many frames as at 60.

**How sure this is.** All of these were found by reading the game's code. Eight were measured in the game at 40, 60 and 90 to 150 frames a second, with and without the mod: the hips, the end of a slide, the camera, the zoom of the telescope, the swaying effects, the gauges, the rune counter and, less exactly, the ribbons. The barrels were watched at 60, 90, 120 and 240. The others have not been compared in the game.

**Not looked into**: what the graphics card works out by itself, such as smoothed edges, reflections, fog and some particles, and films.

## Install

1. Unpack the download into the game's `Game` folder, beside `eldenring.exe`: `ER-FPS-Unlock.exe`, `ER-FPS-Unlock-Seamless.exe` and the folder `FPSUnlock`.
2. Start `ER-FPS-Unlock.exe` with Steam running.

Your characters are your usual ones. To play normally, start Elden Ring from Steam as always: nothing of this mod is loaded then. To remove the mod, delete the three.

Why a launcher of its own: Steam starts the game with Easy Anti-Cheat, and with that no mod may be loaded. `ER-FPS-Unlock.exe` starts the game without it. There is no DLL in the game's folder that a normal start could find.

**On the Steam Deck and other Linux PCs**, copy `launch_elden_ring.sh` from the download into the `Game` folder too. In Steam, open Elden Ring's *Properties*, *General*, and put this line into *Launch Options*:

`/bin/bash ./launch_elden_ring.sh %command%`

From then on *Play* asks what to start: this mod (**Y**), or the normal game online (**B**). It works in Game Mode with the controller or the touchscreen. A co-op mod that is installed is offered as well: Prepare to Co-op (**A**), and Seamless Co-op (**X**), which then runs with the FPS Unlock.

What was tested: this mod by itself on one PC with Windows 11; the same frame rate part inside Prepare to Co-op on three PCs, and on a Steam Deck at about 40 frames a second. Whole playthroughs and other mods have not been tested, Seamless Co-op among them, and the Rune Arcs from golden-eyed enemies have not been tried in the game yet.

It knows version 2.7.2.0 of the game. With another version the game runs as it is, and a message says so.

## With Seamless Co-op

`ER-FPS-Unlock-Seamless.exe` starts the game with the FPS Unlock and with Seamless Co-op by Yui. Install Seamless Co-op first, as its own page says: the program loads `SeamlessCoop\ersc.dll` from your `Game` folder, and nothing of Seamless Co-op is in this download. When the file is not there, a message says so and the game does not start. `ER-FPS-Unlock.exe` never loads Seamless Co-op, and Seamless Co-op's own launcher never loads the FPS Unlock.

- The frame rate, the timing, HDR in a window, the faster loads, the Rune Arcs and the settings page are the same. Each player has what they have installed: friends without the FPS Unlock can play with you, and only your own golden-eyed enemies leave you Rune Arcs.
- `GameSpeed` does not count: the game keeps its own speed, as others may be in your world.
- Your characters are the ones Seamless Co-op keeps in a save of its own. The FPS Unlock does not touch any save.
- The game stays away from FromSoftware's servers here too. Seamless Co-op does not use them.
- The game's protection is left to Seamless Co-op, and so is the way the game closes: the crash of the game's own at closing is not mended there.
- If your Seamless Co-op changes the game where the FPS Unlock needs it, the FPS Unlock is off for that run. A message says so, and Seamless Co-op goes on.
- Mod loaders: see [With a mod loader](#with-a-mod-loader).

It was made for Seamless Co-op as it was in December 2026, and has not been played with it yet.

## With a mod loader

- **Mod Engine 2 as a DLL in the game**, as mod loaders bring it that are put into the game's folder: the FPS Unlock works beside it. Start the game with `ER-FPS-Unlock.exe`; the mods of both are in the game.
- **Loaders that start the game themselves**, such as me3 or Mod Engine 2's own launcher: started by one of them, the game runs without the FPS Unlock.
- When another mod keeps the FPS Unlock from working, it is off for that run. A message says so, and the log names the other mod.

## Settings

Press **F1**, or **Y** on a controller in the pause menu and on the title menu. The page writes what you change into `FPSUnlock\ER-FPS-Unlock.ini`.

| Key | Default | What it does |
| --- | --- | --- |
| `MaxFPS` | `120` | The highest frame rate the game runs at, 30 to 1000. Keep it a little below what your PC holds in busy places, and below your display's refresh rate. |
| `FullscreenRefreshRate` | `0` | In fullscreen. `0`: your display's fastest rate at the game's resolution. A number: that many Hz. `-1`: the game's own 60 Hz. |
| `VSync` | `true` | `false`: frames do not wait for the display. |
| `FasterLoads` | `true` | Loading screens end sooner. |
| `SkipIntro` | `true` | Straight to the title screen. |
| `FieldOfView` | `100` | In percent of the game's own, 50 to 200. |
| `GameSpeed` | `100` | In percent, 10 to 500. Beside Seamless Co-op it is always the game's own. |
| `DistantAnimations` | `game` | Distant characters, and some near ones in a crowd, are not animated in every frame: in every 2nd, 5th or 30th. `game`: as it is. `more`: three times as many are animated in every frame, and twice as far away. `all`: everyone is. Both cost some performance. |
| `GoldenEyesRuneArc` | `true` | An enemy whose eyes glow gold may also drop a Rune Arc. |
| `SettingsMenu`, `SettingsMenuKey` | `true`, `F1` | The settings page, and its key: F1 to F12, or none. |
| `Language` | `auto` | The page's language: the game's, or a language's name in English. |

## Help and bug reports

Send the log with a report: `FPSUnlock\ER-FPS-Unlock.log`, and the `.dmp` file beside it when there is one. The log holds the game folder's path.

## Build

Visual Studio 2022 with the C++ tools: `build.bat` (a test build, with a save folder of its own), `build.bat release`. The build fetches dearxan's release once and checks its SHA-256.

`src/er` and `src/common` are also what Prepare to Co-op for Elden Ring is built from: it compiles `sources.txt` with names, message boxes and an address table of its own in the place of `standalone/`. `src/common` comes from the FPS Unlock for Dark Souls 1; `tools/common_check.py` says whether the two are the same.

## Credits and licenses

The FPS Unlock is under the GNU General Public License, version 3 or later (`LICENSE`); its `src/common` is under the MIT License. `NOTICE.md` names everything that is built in. dearxan by tremwil switches off the game's Arxan protection; SafetyHook by cursey and Zydis by zyantific change the game's code in memory; uberhalit's *Elden Ring FPS Unlocker and More* showed where the game keeps its frame time, its refresh rate, its field of view and its speed.
