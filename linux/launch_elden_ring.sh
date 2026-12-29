#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 zofrea1. See LICENSE.
#
# Elden Ring on the Steam Deck and other Linux PCs: Steam's Play button asks which game to start. It works in Game Mode, with
# the controller, the touchscreen, a mouse or a keyboard.
#
#   A  Prepare to Co-op
#   X  Seamless Co-op (with the Elden Ring FPS Unlock, if that is installed)
#   Y  the normal game without Easy Anti-Cheat: offline (with the Elden Ring FPS Unlock, if that is installed)
#   B  the normal game with Easy Anti-Cheat: online, as Steam starts it
#
# A and X are offered only when they are installed.
#
# Setting it up, once: this file lies in the game's folder "Game", beside eldenring.exe. In Steam: Elden Ring, Properties,
# General, Launch Options, this one line (without the # in front):
#/bin/bash ./launch_elden_ring.sh %command%

ptc_exe='PrepareToCoop-ER.exe'
ptc_dir='PrepareToCoop'
seamless_exe='ersc_launcher.exe'
seamless_fps_exe='ER-FPS-Unlock-Seamless.exe' # the FPS Unlock's program that starts Seamless Co-op too
fps_exe='ER-FPS-Unlock.exe'
bare_exe='eldenring.exe'

# Seamless Co-op needs the game's drive in Proton. It does the others no harm.
export PROTON_SET_GAME_DRIVE="${PROTON_SET_GAME_DRIVE:-1}"

# Steam's command as it came. It ends with start_protected_game.exe, which starts the game with Easy Anti-Cheat.
steam=("$@")

# start EXE: Steam's command with EXE in place of start_protected_game.exe. Without EXE: as it came.
start() {
  local part line=() with=()
  for part in "${steam[@]}"; do
    [ -n "$1" ] && [ "${part##*/}" = start_protected_game.exe ] && part="$1"
    line+=("$part")
  done
  command -v gamemoderun >/dev/null && with=(gamemoderun)
  "${with[@]}" "${line[@]}"
}

# The system's own programs, without the libraries Steam loads into everything it starts.
host() { env -u LD_PRELOAD -u LD_LIBRARY_PATH "$@"; }

# menu TITLE TEXT "a|text" "x|text" ...: prints the letter that was chosen, or nothing.
# With Steam's own environment, not through host(): the launch options run outside the game's process tree, and Game Mode
# shows only a window that Steam's preloaded library has marked as the game's.
menu() {
  if python3 -c 'import tkinter' 2>/dev/null; then
    python3 - "$@" 2>>"$menu_errors" <<'EOF'
import glob
import os
import select
import struct
import sys
import tkinter as tk
from tkinter import font

EVENT = 'IhBB'  # a joystick event: time, value, type, number
SIZE = struct.calcsize(EVENT)
BUTTONS = {0: 'a', 1: 'b', 2: 'x', 3: 'y'}
SIGNS = {'a': '\u24b6', 'b': '\u24b7', 'x': '\u24cd', 'y': '\u24ce'}

title, text = sys.argv[1:3]
choices = [c.split('|', 1) for c in sys.argv[3:]]
rows = {}
chosen = []


def choose(key):
    if chosen or key not in rows:
        return
    chosen.append(key)
    rows[key].configure(relief='solid')
    root.after(250, root.destroy)


pads = []
for path in glob.glob('/dev/input/js[0-9]*'):
    try:
        pads.append(os.open(path, os.O_RDONLY | os.O_NONBLOCK))
    except OSError:
        pass


def read_pads():
    for pad in list(pads):
        try:
            while select.select([pad], [], [], 0)[0]:
                data = os.read(pad, SIZE)
                if len(data) < SIZE:
                    raise OSError
                _, value, kind, number = struct.unpack(EVENT, data)
                # 1: a button. (0x81 tells how it stands as the pad is opened: the A that pressed Play in Steam does
                # not choose here.)
                if kind == 1 and value == 1 and number in BUTTONS:
                    choose(BUTTONS[number])
        except BlockingIOError:
            pass
        except OSError:
            pads.remove(pad)
    root.after(30, read_pads)


root = tk.Tk()
root.title(title)
fixed = font.nametofont('TkFixedFont')
fixed.configure(size=18)
root.option_add('*Font', fixed)
frame = tk.Frame(root)
frame.pack(expand=True, padx=20, pady=12)
tk.Label(frame, text=text, justify='left').pack(pady=8, anchor='w')
for key, label in choices:
    rows[key] = tk.Button(frame, text=f'{SIGNS[key]} {label}', anchor='w', padx=12, pady=8,
                          command=lambda k=key: choose(k))
    rows[key].pack(fill='x', pady=6)
root.bind('<Escape>', lambda e: root.destroy())
root.bind('<KeyPress>', lambda e: choose(e.keysym.lower()))
root.update_idletasks()
# As large as the screen allows.
size = 18
while size > 8 and (root.winfo_reqwidth() > root.winfo_screenwidth() - 40
                    or root.winfo_reqheight() > root.winfo_screenheight() - 60):
    size -= 1
    fixed.configure(size=size)
    root.update_idletasks()
root.minsize(root.winfo_reqwidth(), root.winfo_reqheight())
root.after(30, read_pads)
root.mainloop()
if chosen:
    print(chosen[0])
EOF
  elif command -v zenity >/dev/null; then
    local title="$1" text="$2" first=TRUE choice rows=()
    shift 2
    for choice in "$@"; do
      rows+=("$first" "${choice%%|*}" "${choice#*|}")
      first=FALSE
    done
    zenity --title="$title" --list --radiolist --text="$text" --width=800 --height=450 \
      --column='' --column='key' --column='Choice' --hide-column=2 --print-column=2 "${rows[@]}" 2>>"$menu_errors"
  fi
}

# KEY of the mod's INI.
ini() {
  sed -n "s/^[[:space:]]*$1[[:space:]]*=[[:space:]]*//p" "$ptc_dir/ER-Prepare-to-Coop.ini" 2>/dev/null |
    tr -d '\r' | sed 's/[[:space:]]*$//' | head -n 1
}

# Where the game keeps the characters of the account that is signed in: %APPDATA%\EldenRing\<number>.
save_folder() {
  local base="$STEAM_COMPAT_DATA_PATH/pfx/drive_c/users/steamuser/AppData/Roaming/EldenRing" all=() d now
  [ -n "$STEAM_COMPAT_DATA_PATH" ] || return
  for d in "$base"/[0-9]*/; do [ -d "$d" ] && all+=("${d%/}"); done
  if [ "${#all[@]}" -eq 1 ]; then
    echo "${all[0]}"
  elif [ "${#all[@]}" -gt 1 ]; then
    # Several accounts have played here: the one Steam was signed in with last.
    now="$(tr -d '\r' < "${STEAM_COMPAT_CLIENT_INSTALL_PATH:-$HOME/.local/share/Steam}/config/loginusers.vdf" 2>/dev/null |
      awk -F'"' '$2 ~ /^[0-9]+$/ {id = $2} tolower($2) == "mostrecent" && $4 == "1" {print id; exit}')"
    if [ -n "$now" ] && [ -d "$base/$now" ]; then echo "$base/$now"; fi
  fi
}

# Prepare to Co-op has a save of its own. As long as there is none, it can begin as a copy of the characters that are
# here. The other saves are only read, and a save of Prepare to Co-op is never replaced.
first_characters() {
  local folder choices=() from
  [ "$(ini SaveFileExtension)" = ptc ] || return
  folder="$(save_folder)"
  if [ -z "$folder" ] || [ -e "$folder/ER0000.ptc" ]; then return; fi
  [ -f "$folder/ER0000.sl2" ] && choices+=('a|Copy the characters of the normal game')
  [ -f "$folder/ER0000.co2" ] && choices+=('x|Copy my Seamless Co-op characters (not tested yet)')
  [ "${#choices[@]}" -gt 0 ] || return
  choices+=('b|Start with no characters')
  case "$(menu 'PREPARE TO CO-OP' \
    $'Prepare to Co-op keeps its characters in a save of its own.\nWhich ones shall it begin with? (Your other saves stay as they are.)' \
    "${choices[@]}")" in
  a) from=sl2 ;;
  x) from=co2 ;;
  *) return ;;
  esac
  cp -- "$folder/ER0000.$from" "$folder/ER0000.ptc.new" && mv -n -- "$folder/ER0000.ptc.new" "$folder/ER0000.ptc"
}

# The mod sends its own log when UploadLogs is on. What it could not send, a crash or a start that failed, goes from
# here, so that nobody has to fetch it from the Deck by hand.
# With a text as the third argument it is a report of this script itself: what it found and what the menu gave.
send_log() {
  host python3 - "$ptc_dir" "$1" "$2" "$(ini UploadLogs)" "$(ini UploadLogsTo)" "$(ini UploadLogsName)" "$3" <<'EOF'
import base64
import os
import re
import socket
import sys
import time
import urllib.parse
import urllib.request

folder, began, status, on, to, name, report = sys.argv[1:]
url = urllib.parse.urlsplit(to)
if on.lower() not in ('true', '1', 'yes', 'on') or url.scheme not in ('http', 'https') or not url.hostname:
    sys.exit()
log, sent = (os.path.join(folder, f) for f in ('ER-Prepare-to-Coop.log', 'ER-Coop-Log-Sent.txt'))
try:
    if report or os.path.getmtime(log) < int(began):
        raise OSError  # an earlier start's
    with open(log, 'rb') as f:
        body = f.read()[-(31 << 20):]
    with open(log, 'rb') as f:
        head = re.match(rb'\[(\d{4}-\d\d-\d\d) (\d\d):(\d\d):(\d\d)', f.read(32))
    stamp = '%s_%s-%s-%s' % tuple(x.decode() for x in head.groups())
    try:
        with open(sent) as f:
            if f.read().strip() == stamp:
                sys.exit()  # the mod has sent it
    except OSError:
        pass
except (OSError, AttributeError):
    # The start did not get as far as a log.
    stamp = time.strftime('%Y-%m-%d_%H-%M-%S', time.localtime(int(began))) + '-launch'
    files = '\n'.join(f'  {f} {os.path.getsize(f)}' for f in
                      ('eldenring.exe', 'PrepareToCoop-ER.exe', f'{folder}/er_prepare_to_coop.dll') if os.path.isfile(f))
    what = report or f'no log of this start, exit code {status}'
    body = (f'[{time.strftime("%Y-%m-%d %H:%M:%S")}.000] [info] launch script: {what}\n'
            f'Proton: {os.environ.get("STEAM_COMPAT_TOOL_PATHS", "?")}\n{files}\n').encode()
name = re.sub(r'[^A-Za-z0-9_-]', '_', name or socket.gethostname().split('.')[0].upper())[:37] + '-ER'
where = f'{url.scheme}://{url.hostname}{":%d" % url.port if url.port else ""}{url.path.rstrip("/")}/{name}/{stamp}.log'
user = f'{urllib.parse.unquote(url.username or "")}:{urllib.parse.unquote(url.password or "")}'
request = urllib.request.Request(where, data=body, method='PUT', headers={
    'Authorization': 'Basic ' + base64.b64encode(user.encode()).decode(), 'Content-Type': 'text/plain; charset=utf-8'})
try:
    with urllib.request.urlopen(request, timeout=4 if report else 20) as answer:
        answer.read()
    print('log sent as', name, stamp)
    if not stamp.endswith('-launch'):
        with open(sent, 'w') as f:
            f.write(stamp + '\n')
except Exception as e:
    print('log not sent:', e)
EOF
}

menu_errors="$(mktemp)"
began="$(date +%s)"
has() { if "$@" >/dev/null 2>&1; then echo yes; else echo no; fi; }
found="tkinter $(has python3 -c 'import tkinter'), zenity $(has command -v zenity), display ${DISPLAY:-none}"
send_log "$began" 0 "started; $found; the menu is not answered yet" >/dev/null 2>&1 &

choices=()
first=b # when the menu is closed, or cannot be shown
if [ -f "$seamless_fps_exe" ] && [ -f SeamlessCoop/ersc.dll ]; then
  first=x
  choices+=('x|Seamless Co-op, with the FPS Unlock')
  seamless_exe="$seamless_fps_exe"
elif [ -f "$seamless_exe" ]; then
  first=x
  choices+=('x|Seamless Co-op')
fi
[ -f "$ptc_exe" ] && first=a && choices=('a|Prepare to Co-op' "${choices[@]}")
if [ -f "$fps_exe" ]; then
  choices+=('y|FPS Unlock (offline, without Easy Anti-Cheat)')
  bare_exe="$fps_exe"
else
  choices+=('y|Normal game, offline (without Easy Anti-Cheat)')
fi
choices+=('b|Normal game, online (with Easy Anti-Cheat)')
choice="$(menu 'ELDEN RING' 'Which game do you want to start?' "${choices[@]}")"
answer="${choice:-none}"
choice="${choice:-$first}"
wait # (the first report, so that the second one takes its place)
send_log "$began" 0 "started; $found; offered: ${choices[*]}; the menu's answer: $answer; starting: $choice
$(tail -c 2000 "$menu_errors")" >/dev/null 2>&1 &

case "$choice" in
a)
  first_characters
  began="$(($(date +%s) + 1))" # (another second than the script's own report)
  start "$ptc_exe"
  status=$?
  send_log "$began" "$status"
  ;;
x)
  start "$seamless_exe"
  status=$?
  ;;
y)
  start "$bare_exe"
  status=$?
  ;;
*)
  start
  status=$?
  ;;
esac
rm -f "$menu_errors"
exit "$status"
