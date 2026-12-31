#!/bin/bash
# BananaOS asks this just before a game of its Super Nintendo list starts
# (systems.conf's pick key; SNES DS's Settings > System puts it there): it
# prints SNES DS's command for a game with second-screen support, and nothing
# for the others, which then start as they always did.
DIR="$(cd "$(dirname "$0")" && pwd)"
. "$DIR/runnable.sh"
[ -n "$APP" ] && exec "$APP" --pick "$1" 2>/dev/null
exit 1
