#!/bin/bash
# On a BananaOS from before the pick key, its Super Nintendo list runs this for
# every game once SNES DS is switched on there (Settings > System): games
# with second-screen support start in SNES DS, the others in the list's own
# emulator, kept in systems.conf as "# snes-ds orig: ...".
DIR="$(cd "$(dirname "$0")" && pwd)"
ROM="$1"
. "$DIR/runnable.sh"
if [ -n "$APP" ] && "$APP" --supported "$ROM" >/dev/null 2>&1; then
	banana-perf performance >/dev/null 2>&1
	exec bash "$DIR/launch.sh" "$ROM"
fi
ORIG=$(sed -n 's/^# snes-\(ds\|dual\) orig: //p' /data/banana/systems.conf 2>/dev/null | head -n 1)
[ -n "$ORIG" ] || ORIG='/usr/libexec/banana/run-retroarch snes9x %ROM%'
export SNESDS_ROM="$ROM"
ORIG=${ORIG//%ROM%/\"\$SNESDS_ROM\"}
ORIG=${ORIG//%SYSTEM%/snes}
exec sh -c "$ORIG"
