#!/bin/bash
# SNES DS on BananaOS (github.com/JorreFog/BananaLinux).
#   launch.sh                     the game list
#   launch.sh /path/Game.sfc      straight into one game
#   (any --option=value of snes-ds.cfg can be added)
# What it prints goes to snes-ds.log beside this script, through a pipe, so
# the game never waits for the card to take a log line.
. /etc/profile >/dev/null 2>&1

DIR="$(cd "$(dirname "$0")" && pwd)"
LOG="$DIR/snes-ds.log"
# The 9 runs before it are kept: old.log the last one, then old2.log to old9.log.
# Each moves up one, as far as the first number that's free.
old() { [ "$1" = 1 ] && O="$DIR/snes-ds.old.log" || O="$DIR/snes-ds.old$1.log"; }
if [ -f "$LOG" ]; then
	n=1
	while old $n; [ $n -lt 9 ] && [ -f "$O" ]; do n=$((n + 1)); done
	while [ $n -gt 1 ]; do
		to="$O"; n=$((n - 1)); old $n
		mv -f "$O" "$to"
	done
	mv -f "$LOG" "$O"
fi
: > "$LOG"
cd "$DIR" || exit 1

. "$DIR/runnable.sh"
if [ -z "$APP" ]; then
	echo "snes-ds won't run here: $("$DIR/snes-ds" --version 2>&1 | head -n 1)" >> "$LOG"
	exit 1
fi
[ -n "$APP_NOTE" ] && echo "$APP_NOTE" >> "$LOG"

# the files of 0.2.0 and before come over from the folder snes-dual first (src/oldfolder.h); this is the settings file then
CFG=$("$APP" --folder 2>>"$LOG")
[ -n "$CFG" ] || CFG="$DIR/snes-ds.cfg"
cfgval() { sed -n "s/^$1 *= *//p" "$CFG" 2>/dev/null | tail -n 1; }
# Settings > Screens > Layout: One screen (the app's prefs.cfg wins over snes-ds.cfg)
one=$(cat "$CFG" "${CFG%/*}/states/prefs.cfg" 2>/dev/null | sed -n 's/^one_screen *= *//p' | tail -n 1)

# BananaOS's menu starts it with HOME=/, which can't be written: the graphics
# driver keeps its compiled shaders here instead (a quicker start the next time)
if [ ! -w "${HOME:-/}" ] && mkdir -p "$DIR/states/cache" 2>/dev/null; then
	export XDG_CACHE_HOME="$DIR/states/cache"
fi

O=()
if [ -d /etc/banana ]; then
	# no compositor: SDL draws on both panels itself, a window on each, the top
	# panel display 0; touches are the bottom panel's own
	export SDL_VIDEODRIVER=kmsdrm SDL_KMSDRM_FIRST=${BANANA_TOP:-DSI-2}
	unset SDL_BANANA_PANELS
	O+=(--layout=dual --touch-map=screen)
	# the ports launcher switches the bottom panel's backlight off, and keeps
	# it off while this file is there (its first line is the backlight)
	if [ -f /run/banana/panel-off ] && [ "$one" != 1 ]; then
		BL=$(head -n 1 /run/banana/panel-off)
		rm -f /run/banana/panel-off
		[ -w "$BL/bl_power" ] && echo 0 > "$BL/bl_power"
	fi
	# games: the SNES folder, and the second card's while the system shows it
	if [ -z "$(cfgval rom_dir)" ]; then
		R=/data/roms/snes
		SD2=$(head -n 1 /run/banana/sd2/roms 2>/dev/null)
		[ -n "$SD2" ] && [ -d "$SD2/snes" ] && R="$R:$SD2/snes"
		O+=(--rom-dir="$R")
	fi
	# battery saves: the system's own for these games, so a game goes on from the
	# same save in either emulator (the first time one is written over, the
	# app keeps a copy in states/save-backups)
	if [ -z "$(cfgval save_dir)" ]; then
		mkdir -p /data/saves/snes 2>/dev/null
		O+=(--save-dir=/data/saves/snes --save-ext=srm)
	fi
	echo "BananaOS $(sed -n 's/^VERSION_ID=//p' /etc/os-release 2>/dev/null | tr -d '"'): ${O[*]}" >> "$LOG"
fi
exec "$APP" "${O[@]}" "$@" > >(exec cat >> "$LOG") 2>&1
