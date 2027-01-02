# SPDX-License-Identifier: GPL-3.0-or-later
# Writes the build's ER-FPS-Unlock.ini (build.bat). Run from the repository root. `release` leaves [Diagnostics] out.
param([string]$Out = "build\out\FPSUnlock\ER-FPS-Unlock.ini", [string]$Kind = "")
$ErrorActionPreference = 'Stop'

$version = [regex]::Match((Get-Content -Raw 'standalone\version.h'), '#define\s+ER_FPS_UNLOCK_VERSION\s+"([^"]+)"').Groups[1].Value
if (-not $version) { throw "could not read the version from standalone\version.h" }

$text = @"
# Elden Ring FPS Unlock  v$version
#
# Start the game with ER-FPS-Unlock.exe. It lies in the game's Game folder, beside eldenring.exe,
# with the FPSUnlock folder this file is in.
#
# The launcher starts the game without Easy Anti-Cheat and, before the game runs, cuts it off
# from FromSoftware's servers: this is for offline play. Your characters are your usual ones.
#
# To play normally: start Elden Ring from Steam, as always. Nothing of this mod is loaded
# then, and nothing has to be taken out of the folder.
#
# In this file, '#' starts a comment, and so does ';' after a value.

[FPSUnlock]
# The highest frame rate the game runs at (30 to 1000; the game's own is 60). Keep it a little
# below what your PC holds in busy places, and below your display's refresh rate.
MaxFPS = 120

# In fullscreen the game by itself always switches the display to 60 Hz. 0 = your display's
# fastest rate at the game's resolution. A number = that many Hz. -1 = the game's 60 Hz.
FullscreenRefreshRate = 0

# true = each frame waits for the display, so that no picture is torn. false = no wait, and more
# frames than the display shows.
VSync = true

# true = loading screens end sooner: the game loads at full speed behind them, also when your PC is
# busy. The two settings above do not count while a loading screen is up.
FasterLoads = true

# true = the game starts straight at its title screen, without the logos before it.
SkipIntro = true

# How wide the camera sees, in percent of the game's own (50 to 200).
FieldOfView = 100

# How fast the game runs, in percent (10 to 500).
GameSpeed = 100

# Distant characters, and some near ones in a crowd, are not animated in every frame. game = as it
# is. more = three times as many are, and twice as far away. all = everyone is. Both cost some
# performance.
DistantAnimations = game

# true = an enemy whose eyes glow gold may also drop a Rune Arc, besides the five times as many
# runes it gives anyway. The chance is 50% at 100 item discovery, 60% at 150 and 67% at 200.
GoldenEyesRuneArc = true

[Settings]
# The settings page in the game: this key, or Y on a controller in the pause menu and on
# the title menu.
# SettingsMenu = false turns the page off. SettingsMenuKey: F1 to F12, or none.
SettingsMenu = true
SettingsMenuKey = F1

# The language of the settings page: auto (the game's), or a language's name in English.
Language = auto

"@
if ($Kind -ne 'release') {
    $text += @"

[Diagnostics]
# Test builds only. RemoteControl: commands from fpsu-cmd.txt in this folder, answers in
# fpsu-remote.txt. TestFolder: where the game keeps its saves and settings in a test build (empty:
# TestFolder in this folder). A test build never opens your own.
RemoteControl = false
TestFolder =

"@
}
$text = $text.Replace("`r`n", "`n")
$dir = Split-Path -Parent $Out
if ($dir -and -not (Test-Path $dir)) { New-Item -ItemType Directory -Force $dir | Out-Null }
[IO.File]::WriteAllText((Join-Path (Get-Location) $Out), $text, (New-Object Text.UTF8Encoding $false))
