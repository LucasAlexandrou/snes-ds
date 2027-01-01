#!/usr/bin/env python3
"""The zip for the RG DS: python tools/package.py (after python build.py arm). Fixed list of files, so nothing of a game's can get in."""
import os, zipfile
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
v = open("VERSION").read().strip()
D = "snes-dual/"
files = {"SNES DS Dual.sh": "dist/SNES DS Dual.sh", D + "README.txt": "dist/README.txt", D + "snes-dual": "build/arm/snes-dual"}
for f in ("launch.sh", "runnable.sh", "banana-pick.sh", "banana-play.sh", "gamecontrollerdb.txt"):
    files[D + f] = "dist/" + f
for f in ["README.txt"] + [f"templates/{m}-{s}.png" for m in ("square", "whole") for s in ("640x480", "1024x768")]:
    files[D + "overlays/" + f] = "dist/overlays/" + f
L = D + "licenses/"
files.update({L + "SNES-DS-GPL-3.0.txt": "LICENSE", L + "CREDITS.md": "CREDITS.md", L + "LakeSnes-MIT.txt": "third_party/lakesnes/LICENSE.txt",
              L + "ares-ISC.txt": "third_party/ares/LICENSE", L + "zip-miniz-Unlicense.txt": "third_party/zip/UNLICENSE",
              L + "libwebp-BSD.txt": "third_party/libwebp/COPYING", L + "rcheevos-MIT.txt": "third_party/rcheevos/LICENSE",
              L + "Jost-OFL.txt": "assets/fonts/Jost-OFL.txt", L + "BarlowSemiCondensed-OFL.txt": "assets/fonts/BarlowSemiCondensed-OFL.txt", 
              L + "NotoSans-OFL.txt": "assets/fonts/NotoSansJP-OFL.txt"})
# nothing of a game's or a player's, whatever gets into the list above; and the recorder (src/record.h) in test versions only
bad = [n for n in files if n.lower().endswith((".snrec", ".sfc", ".smc", ".zip", ".srm", ".sav", ".state", ".st", ".log", ".cfg", ".bmp")) or "/recordings/" in n or "/states/" in n]
if bad:
    raise SystemExit(f"not for a zip: {bad}")
test = "-test" in v or "-dev" in v
if (b"SNDSREC1" in open("build/arm/snes-dual", "rb").read()) != test:
    raise SystemExit(f"build/arm/snes-dual isn't a build of {v}: it " + ("has no recorder" if test else "records play, which only a test version may"))
out = f"build/snes-ds-v{v}-bananaos-aarch64.zip"
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for name, src in files.items():
        data = open(src, "rb").read()
        if not src.startswith("build/") and not src.endswith(".png"):
            data = data.replace(b"\r\n", b"\n")
        i = zipfile.ZipInfo(name, (2026, 12, 31, 0, 0, 0))
        i.compress_type = zipfile.ZIP_DEFLATED
        i.create_system = 3
        i.external_attr = (0o100755 if name.endswith((".sh", "/snes-dual")) else 0o100644) << 16
        z.writestr(i, data)
print(out, os.path.getsize(out))
import hashlib
print("SHA-256", hashlib.sha256(open(out, "rb").read()).hexdigest())
