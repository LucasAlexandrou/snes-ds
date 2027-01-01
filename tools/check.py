#!/usr/bin/env python3
"""Every game's tests: tools/check.py ROMDIR [ID...] [-j N] [--recordings DIR] [--changed [REF]]

A game's scripts are listed in games/<id>/tests/order and run by the harness (tools/harness.c), with one output
folder (build/check/<id>). A script that loads a state waits for the one before it in the list that saves it; the
others run side by side, at most N at once (5). The ROM is the one in ROMDIR with a CRC32 of the game's profile.
NAME.expected beside NAME.txt holds the "hash" lines it must print. Exits 1 if anything failed.

--recordings DIR  play sessions recorded by test versions (*.snrec, docs/TESTING.md) too: each must go the way it did,
                  and its second screen, as the profiles are now, be no worse (the HUD back on the game's screen, back to
                  the title, flickering, blank)
--changed [REF]   only the games that what changed since REF (HEAD: what isn't committed yet) can touch

HARNESS says which harness (build/snesds-test.exe or build/harness by default)."""
import argparse, concurrent.futures as cf, glob, os, re, subprocess, sys, threading, time, zlib

os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
ap.add_argument("roms")
ap.add_argument("ids", nargs="*")
ap.add_argument("-j", type=int, default=min(5, os.cpu_count() or 1))
ap.add_argument("--recordings")
ap.add_argument("--changed", nargs="?", const="HEAD")
a = ap.parse_args()
harness = os.path.abspath(os.environ.get("HARNESS") or next((h for h in ("build/snesds-test.exe", "build/harness") if os.path.exists(h)), "no harness: python build.py harness"))
every = sorted(os.path.basename(os.path.dirname(p)) for p in glob.glob("games/*/profile.c"))

# what the games' tests are made of, but for the games: a change there is a change to all of them
SHARED = re.compile(r"games/[^/]+$|third_party/(lakesnes|zip)/|src/(core|mapcap|screen2|profiles|romfile|logo|record)\.|tools/(harness|replay)\.c|tools/check\.py|build\.py")


def touched(ref):
    git = lambda *c: subprocess.run(["git", *c], capture_output=True, text=True, check=True).stdout.splitlines()
    files = git("diff", "--name-only", ref) + git("ls-files", "--others", "--exclude-standard")
    shared = [f for f in files if SHARED.match(f)]
    if shared:
        print(f"every game: {shared[0]} changed" + (f" and {len(shared) - 1} more" if shared[1:] else ""))
        return every
    got = sorted({f.split("/")[1] for f in files if f.startswith("games/") and f.count("/") > 1 and not f.endswith(".md")})
    print("changed: " + (", ".join(got) or "nothing these tests look at"))
    return [g for g in got if g in every]


r = subprocess.run([harness, "--profiles"], capture_output=True, text=True)
print(r.stdout, end="")
failed = r.returncode != 0

ids = a.ids or (touched(a.changed) if a.changed else every)
for i in ids:
    if i not in every:
        sys.exit(f"no game {i} in games/")
roms, crcs = {}, {}
for f in glob.glob(os.path.join(glob.escape(a.roms), "*")):
    if f.lower().endswith((".sfc", ".smc")):
        d = open(f, "rb").read()
        roms[zlib.crc32(d[len(d) % 1024:])] = f
for i in every:
    src = re.sub(r"/\*.*?\*/", "", open(f"games/{i}/profile.c", encoding="utf-8").read(), flags=re.S)
    crcs[i] = [int(c, 16) for c in re.findall(r"0x([0-9A-Fa-f]+)", re.search(r"\.crc32 = \{(.*?)\}", src, re.S)[1])]

say = threading.Lock()


def result(name, ok, why, t0):
    with say:
        print(f"{'ok   ' if ok else 'FAIL '} {name}  {time.time() - t0:.0f} s" + ("" if ok else "  " + why), flush=True)
    return ok


def last(text, otherwise):
    return (text.strip().splitlines() or [otherwise])[-1]


def script(i, s, rom, needs):
    if not all([n.result() for n in needs]):
        return result(f"{i}/{s}", False, "the script whose state it loads failed", time.time())
    t0, out = time.time(), f"build/check/{i}"
    r = subprocess.run([harness, rom, out, f"games/{i}/tests/{s}"], capture_output=True, text=True)
    open(f"{out}/{s}.log", "w").write(r.stdout + r.stderr)
    ok, why, exp = r.returncode == 0, last(r.stderr, "no reason given"), f"games/{i}/tests/{s[:-4]}.expected"
    if ok and os.path.exists(exp):
        want = [l for l in open(exp).read().splitlines() if not l.startswith("#")]
        ok, why = want == [l for l in r.stdout.splitlines() if l.startswith("hash")], "hashes differ"
    return result(f"{i}/{s}", ok, why, t0)


def recording(f, rom):
    t0 = time.time()
    r = subprocess.run([harness, "--replay", "check", rom, f, "--delay", "50", "--not-worse", "--max-gaps", "0"], capture_output=True, text=True)
    os.makedirs("build/check", exist_ok=True)
    open(f"build/check/{os.path.basename(f)}.log", "w").write(r.stdout + r.stderr)
    why = "; ".join(l.strip() for l in r.stdout.splitlines() if "isn't" in l or "blank while" in l or "on the game's screen for" in l or "flickered\n" in l + "\n") or last(r.stderr, "see build/check")
    return result(os.path.basename(f), r.returncode == 0, why[:300], t0)


# a script waiting for another holds no place: it's handed in once what it needs is done
jobs, t0 = [], time.time()
with cf.ThreadPoolExecutor(a.j) as run:
    waiting = []
    for i in ids:
        rom, order = next((roms[c] for c in crcs[i] if c in roms), None), f"games/{i}/tests/order"
        if not rom or not os.path.exists(order):
            print(f"skip  {i}: " + ("no tests" if rom else "no ROM"))
            continue
        os.makedirs(f"build/check/{i}", exist_ok=True)
        saved = {}
        for s in (l.strip() for l in open(order)):
            if not s or s.startswith("#"):
                continue
            lines = [l.split("#")[0].split() for l in open(f"games/{i}/tests/{s}", encoding="utf-8")]
            needs, own = set(), set()
            for l in lines:
                if len(l) > 1 and l[0] in ("load", "loadsram") and l[1] not in own and l[1] in saved:
                    needs.add(saved[l[1]])
                if len(l) > 1 and l[0] in ("save", "savesram"):
                    own.add(l[1])
            me = cf.Future()
            for n in own:
                saved[n] = me
            waiting.append((me, needs, (i, s, rom)))
    if a.recordings:
        for f in sorted(glob.glob(os.path.join(glob.escape(a.recordings), "**", "*.snrec"), recursive=True)):
            inside = subprocess.run([harness, "--replay", "info", f], capture_output=True, text=True).stdout
            crc = re.search(r"^rom crc32: (\w+)", inside, re.M)
            crc = int(crc[1], 16) if crc else None
            if (a.ids or a.changed) and not any(crc in crcs[i] for i in ids):
                continue
            if crc not in roms:
                print(f"skip  {os.path.basename(f)}: " + ("no ROM" if crc else "can't be read"))
                continue
            jobs.append(run.submit(recording, f, roms[crc]))
    jobs += [w[0] for w in waiting]

    def go(me, args, needs):
        run.submit(script, *args, needs).add_done_callback(lambda f: (me.set_exception(f.exception()) if f.exception() else me.set_result(f.result())))

    while waiting:
        for w in [w for w in waiting if all(n.done() for n in w[1])]:
            waiting.remove(w)
            go(w[0], w[2], w[1])
        time.sleep(0.05)
    failed = not all([j.result() for j in jobs]) or failed
print(f"{'FAILED' if failed else 'all ok'}, {len(jobs)} tests in {time.time() - t0:.0f} s")
sys.exit(failed)
