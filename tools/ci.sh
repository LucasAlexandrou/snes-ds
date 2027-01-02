#!/bin/bash
# The release zip from nothing but this repository, on x86_64 Linux: Zig and SDL2 are downloaded and checked, the
# tests that need no game run, and build/snes-ds-v<VERSION>-bananaos-aarch64.zip and build/SHA256SUMS.txt come out.
# Needs curl, tar, xz, cmake, ninja and python3. DL: where the downloads are kept (build/dl).
set -euo pipefail
cd "$(dirname "$0")/.."
ZIG_V=0.17.1; ZIG_SHA=3581863e3cbcfd0fce0efc682ce7e9e93da96668a977791d356a26d2a7e9b17a
SDL_V=2.32.10; SDL_SHA=5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165
DL=${DL:-$PWD/build/dl}; mkdir -p "$DL" build
get() { # URL SHA256
	local f="$DL/${1##*/}"
	[ -f "$f" ] || curl -fsSL --retry 3 -o "$f" "$1"
	echo "$2  $f" | sha256sum -c -
	tar -C build -xf "$f"
}
get "https://ziglang.org/download/$ZIG_V/zig-x86_64-linux-$ZIG_V.tar.xz" $ZIG_SHA
get "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_V/SDL2-$SDL_V.tar.gz" $SDL_SHA
export ZIG="$PWD/build/zig-x86_64-linux-$ZIG_V/zig" ZIG_GLOBAL_CACHE_DIR="$PWD/build/zig-cache" ZIG_LOCAL_CACHE_DIR="$PWD/build/zig-cache"

echo "== SDL2, only to link against: the device brings its own"
B=build/sdl-arm; mkdir -p $B
printf '#!/bin/sh\nexec "%s" cc -target aarch64-linux-gnu.2.31 -mcpu=cortex_a55 "$@"\n' "$ZIG" > $B/cc
printf '#!/bin/sh\nexec "%s" ar "$@"\n' "$ZIG" > $B/ar
printf '#!/bin/sh\nexec "%s" ranlib "$@"\n' "$ZIG" > $B/ranlib
chmod +x $B/cc $B/ar $B/ranlib
cmake -S build/SDL2-$SDL_V -B $B/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
	-DCMAKE_C_COMPILER="$PWD/$B/cc" -DCMAKE_AR="$PWD/$B/ar" -DCMAKE_RANLIB="$PWD/$B/ranlib" -DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=ONLY \
	-DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=ONLY -DCMAKE_INSTALL_PREFIX="$PWD/$B/out" -DSDL_STATIC=OFF -DSDL_TEST=OFF -DSDL_UNIX_CONSOLE_BUILD=ON > $B/log.txt 2>&1 \
	&& cmake --build $B/build >> $B/log.txt 2>&1 && cmake --install $B/build >> $B/log.txt 2>&1 || { tail -40 $B/log.txt; exit 1; }

echo "== the program"
python3 build.py arm --sdl $B/out
echo "== tests"
python3 tools/i18n.py check
python3 tools/gamelists.py --check
T=build/tests; mkdir -p $T
cc() { "$ZIG" cc -target x86_64-linux-gnu.2.31 -std=gnu11 -O1 -w -D_GNU_SOURCE -Isrc -I$B/out/include/SDL2 -Ithird_party/lakesnes -Ithird_party/zip "$@" -lm -lpthread; }
# (it opens no sound device: SDL's functions are there only to link)
grep -ho 'SDL_[A-Za-z]*Audio[A-Za-z]*(\|SDL_GetError(' src/sound.c | sort -u | sed 's/(/() { return 0; }/; s/^/long /' > $T/nosdl.c
cc tools/test_sound.c src/sound.c $T/nosdl.c -o $T/sound; $T/sound
cc tools/test_i18n.c src/i18n.c src/textfont.c src/fonts_data.c -o $T/i18n; $T/i18n
cc tools/test_banana.c src/{esinteg,fileutil,i18n,i18n_data,profiles,romfile,core}.c third_party/lakesnes/*.c games/*.c games/*/*.c third_party/zip/zip.c -o $T/banana
rm -rf "$T/root"; mkdir "$T/root"; SNESDS_BANANA_ROOT="$PWD/$T/root" SNESDS_HOME="/x/it's here" $T/banana "$PWD/$T/root"
cc tools/test_oldfolder.c -o $T/oldfolder; rm -rf "$T/it's a card"; mkdir "$T/it's a card"; $T/oldfolder "$T/it's a card"
cc tools/test_rules.c src/{core,profiles}.c third_party/lakesnes/*.c games/*.c games/*/*.c -o $T/rules; $T/rules
cc tools/test_fade.c src/fade.c -o $T/fade; $T/fade
cc -DRC_DISABLE_LUA -Ithird_party/rcheevos/include -Ithird_party/rcheevos/src tools/test_ra.c src/{ra_progress,ra_signs,fileutil}.c $(find third_party/rcheevos/src -name '*.c' ! -name rc_client_external.c) -o $T/ra
rm -rf $T/rad; mkdir $T/rad; $T/ra $T/rad
printf '#include "ra.h"\n#include "platform.h"\nvoid ra_secrets(const char** o, int n) { o[0] = 0; } void platform_device(char* o, size_t n) { *o = 0; } const char* tr(const char* s) { return s; }\n' > $T/nora.c
cc -DSNESDS_VERSION='""' tools/test_report.c src/{report,paths,fileutil}.c $T/nora.c third_party/zip/zip.c -o $T/report; $T/report
echo "== the zip"
python3 tools/package.py
(cd build && sha256sum snes-ds-v*-bananaos-aarch64.zip > SHA256SUMS.txt && cat SHA256SUMS.txt)
sha256sum build/arm/snes-ds
