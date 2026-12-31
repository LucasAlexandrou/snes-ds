# Sourced by the scripts here, with DIR set: a snes-dual that runs, in APP. Files
# that lost their permissions (unzipped on a computer) are made runnable again;
# where the card won't run programs at all (mounted noexec), a copy in memory
# runs, with SNESDUAL_HOME pointing it back here.
APP="$DIR/snes-dual"
APP_NOTE=
[ -x "$APP" ] || chmod +x "$APP" 2>/dev/null
if ! "$APP" --version >/dev/null 2>&1; then
	APP=
	for t in "${XDG_RUNTIME_DIR:-/run}" /tmp /dev/shm; do
		c="$t/snes-dual.bin"
		[ -d "$t" ] || continue
		# (one from before is used again while it's the same program)
		cmp -s "$DIR/snes-dual" "$c" || cp "$DIR/snes-dual" "$c" 2>/dev/null || continue
		chmod +x "$c" 2>/dev/null
		if "$c" --version >/dev/null 2>&1; then
			APP="$c"
			export SNESDUAL_HOME="$DIR"
			APP_NOTE="this folder can't run programs: running a copy from $t"
			break
		fi
		rm -f "$c"
	done
fi
