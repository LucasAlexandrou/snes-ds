#!/bin/bash
# Ports entry for SNES DS: its game list. (Run with bash, so that files which
# lost their permissions on the way still work.)
D="$(cd "$(dirname "$0")" && pwd)"
if [ ! -f "$D/snes-dual/launch.sh" ]; then
	echo "SNES DS: $D/snes-dual/launch.sh is missing: unzip the whole zip into this folder" > "$D/snes-dual-error.log"
	exit 1
fi
exec bash "$D/snes-dual/launch.sh" "$@"
