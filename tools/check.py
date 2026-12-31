#!/usr/bin/env python3
"""Every game's tests: tools/check.py ROMDIR [ID...]

A game's scripts are listed in games/<id>/tests/order and run in that order by
the harness (tools/harness.c), with one output folder (build/check/<id>), so
later ones can use the states earlier ones leave. The ROM is the one in ROMDIR
with a CRC32 of the game's profile. NAME.expected beside NAME.txt holds the
"hash" lines it must print. Exits 1 if anything failed.

HARNESS says which harness (build/snesds-test.exe or build/harness by default)."""
import glob, os, re, subprocess, sys, zlib

os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
if len(sys.argv) < 2:
    sys.exit(__doc__)
harness = os.environ.get("HARNESS") or next(h for h in ("build/snesds-test.exe", "build/harness") if os.path.exists(h))
roms = {}
for f in glob.glob(os.path.join(glob.escape(sys.argv[1]), "*")):
    if f.lower().endswith((".sfc", ".smc")):
        d = open(f, "rb").read()
        roms[zlib.crc32(d[len(d) % 1024:])] = f
ids = sys.argv[2:] or sorted(os.path.basename(os.path.dirname(p)) for p in glob.glob("games/*/profile.c"))
failed = 0
for i in ids:
    src = open(f"games/{i}/profile.c", encoding="utf-8").read()
    crcs = re.search(r"\.crc32 = \{(.*?)\}", re.sub(r"/\*.*?\*/", "", src, flags=re.S), re.S)
    rom = next((roms[int(c, 16)] for c in re.findall(r"0x([0-9A-Fa-f]+)", crcs[1]) if int(c, 16) in roms), None)
    order = f"games/{i}/tests/order"
    if not rom or not os.path.exists(order):
        print(f"skip  {i}: " + ("no tests" if rom else "no ROM"))
        continue
    out = f"build/check/{i}"
    os.makedirs(out, exist_ok=True)
    for s in (l.strip() for l in open(order)):
        if not s or s.startswith("#"):
            continue
        r = subprocess.run([os.path.abspath(harness), rom, out, f"games/{i}/tests/{s}"], capture_output=True, text=True)
        open(f"{out}/{s}.log", "w").write(r.stdout + r.stderr)
        ok = r.returncode == 0
        exp = f"games/{i}/tests/{s[:-4]}.expected"
        if ok and os.path.exists(exp):
            want = [l for l in open(exp).read().splitlines() if not l.startswith("#")]
            ok = want == [l for l in r.stdout.splitlines() if l.startswith("hash")]
        failed += not ok
        print(("ok    " if ok else "FAIL  ") + f"{i}/{s}" + ("" if ok else "  " + (r.stderr.strip().splitlines() or ["hashes differ"])[-1]), flush=True)
sys.exit(failed > 0)
