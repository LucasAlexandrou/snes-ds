#!/usr/bin/env python3
"""The first draft of a new game's second screen: tools/newgame.py ROM ID [--title NAME] [--at FRAME] [--way N] [--write]

Plays the ROM by itself (START, A and B tapped in turn) until the player is in control, compares the game's memory there
with its title and menus, and suggests what a profile needs: the rule that says "in play", the HUD's layer and lines, the
logo, the stage's layers, screens that a button opens and a picture sign for each. It all goes to build/newgame/ID:

  report.txt         what was found, and the other candidates
  way_N.png          pictures of each way it played, FRAME by FRAME (none of them in play? give --way and --at)
  play.png ...       the pictures that the suggestions come from

--write makes games/ID (profile.c, README.md, game.json, tests/) and the lists (tools/gamelists.py). Then build the
harness again and run tools/check.py ROMDIR ID. It's a draft: look at every picture, play further than this did, and fill
in what says TO DO. It never changes a game that's there. Needs Pillow, and the harness (python build.py harness)."""
import argparse, collections, concurrent.futures as cf, glob, json, os, re, subprocess, sys, zlib

os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
W, H = 256, 224
LAYERS = ["LAYER_BG1", "LAYER_BG2", "LAYER_BG3", "LAYER_BG4", "LAYER_OBJ"]
WAYS = ["START", "START,A", "START,B", "START,A,B,-,-"]
STEP, LONG = 300, 12000
ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
ap.add_argument("rom")
ap.add_argument("id")
ap.add_argument("--title")
ap.add_argument("--at", type=int, help="the frame where play starts, a multiple of %d" % STEP)
ap.add_argument("--way", type=int, default=None, choices=range(len(WAYS)))
ap.add_argument("--write", action="store_true")
a = ap.parse_args()
if not re.fullmatch(r"[a-z][a-z0-9_]*", a.id):
    sys.exit("ID: small letters, digits and _")
if a.write and os.path.exists(f"games/{a.id}"):
    sys.exit(f"games/{a.id} is there already")
harness = os.path.abspath(os.environ.get("HARNESS") or next((h for h in ("build/snesds-test.exe", "build/harness") if os.path.exists(h)), "no harness: python build.py harness"))
OUT = f"build/newgame/{a.id}"
os.makedirs(OUT, exist_ok=True)
for f in glob.glob(OUT + "/*.*"):
    os.remove(f)
said = []


def say(s=""):
    print(s, flush=True)
    said.append(s)


def play(name, lines):
    open(f"{OUT}/{name}.txt", "w").write("\n".join(lines) + "\n")
    r = subprocess.run([harness, a.rom, OUT, f"{OUT}/{name}.txt"], capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"{name}: " + (r.stderr.strip() or "the harness stopped"))
    return r.stdout


def read(name):
    return open(f"{OUT}/{name}", "rb").read()


# ---------------------------------------------------------------- to play
def go(n):
    s = []
    for f in range(STEP, LONG + 1, STEP):
        s += [f"mash {WAYS[n]} 90 {STEP}", f"echo at {f}", "control", f"save w{n}_{f}", f"shot w{n}_{f}"]
    return play(f"way{n}", s)


first = play("info", ["frame"])
m = re.search(r'rom: "(.*?)\s*", crc32 (\w+)', first)
header, crc = m[1], m[2]
title = a.title or header.title()
say(f"{title}: header \"{header}\", CRC32 {crc}")
ways = [a.way] if a.way is not None else list(range(len(WAYS)))
with cf.ThreadPoolExecutor(4) as ex:
    logs = dict(zip(ways, ex.map(go, ways)))
inplay = {}
for n, log in logs.items():
    got = re.findall(r"at (\d+)\ncontrol: (\w+), (\d+) both ways \(first (\$\w+)\), \d+ to the right only, (\d+)", log)
    inplay[n] = {int(f): (int(b), x) for f, yes, b, x, p in got if yes == "yes"}
    say(f"way {n} ({WAYS[n]}): in control at " + (" ".join(map(str, inplay[n])) or "no frame"))

from PIL import Image  # noqa: E402


def sheet(names, out, cols=8, k=2):
    pics = [Image.open(f"{OUT}/{n}.png").convert("RGB").resize((W // k, H // k)) for n in names]
    s = Image.new("RGB", (cols * (W // k + 2), (len(pics) + cols - 1) // cols * (H // k + 2)))
    for i, p in enumerate(pics):
        s.paste(p, (i % cols * (W // k + 2), i // cols * (H // k + 2)))
    s.save(f"{OUT}/{out}.png")


for n in ways:
    sheet([f"w{n}_{f}" for f in range(STEP, LONG + 1, STEP)], f"way_{n}")

# in control there and at one of the next two stops: a menu's cursor seldom does that
best = None
for n in ways:
    for f in sorted(inplay[n]):
        if any(f + k * STEP in inplay[n] for k in (1, 2)):
            if best is None or f < best[1]:
                best = (n, f)
            break
if a.at:
    best = (a.way or 0, a.at)
if not best:
    open(f"{OUT}/report.txt", "w").write("\n".join(said) + "\n")
    sys.exit(f"it never got to play by itself: look at {OUT}/way_*.png and give --way and --at, or write tests/new_game.txt by hand")
way, at = best
say(f"play: way {way}, frame {at}")

# ---------------------------------------------------------------- memory: in play, and not
MOVES = "RIGHT RIGHT+B RIGHT+Y LEFT RIGHT+A UP RIGHT+B DOWN RIGHT RIGHT+Y RIGHT+B LEFT RIGHT RIGHT".split()
s = [f"load w{way}_{at}", "layers in00", "dumpram in00", "peek 1000001 2", "shot in00"]
for i, b in enumerate(MOVES, 1):
    s += [f"hold {b} 50", f"layers in{i:02}", f"dumpram in{i:02}", "peek 1000001 2", f"shot in{i:02}"]
video = re.findall(r"\$1000001: (\w\w) (\w\w)", play("moves", s))
INS = [f"in{i:02}" for i in range(len(MOVES) + 1)]
sheet(INS, "moves", 5)
# (what comes right before play is its loading: neither)
outs = [f for f in range(60, max(at - STEP, 60) + 1, 60)]
s = []
for n, f in enumerate(outs):  # (a tap's place is counted from the start of its mash: one mash, looked at from states)
    back = (f - 1) // STEP * STEP
    s += [f"load w{way}_{back}", f"mash {WAYS[way]} 90 {f - back}"] if back else []
    if not back:
        continue
    s += [f"layers out{f}", f"dumpram out{f}", f"shot out{f}"]
outs = [f for f in outs if f > STEP]
play("outs", s + ["frame"])
# from power-on without a button, and with START once: intros, the title, its menu
RUNS = {"idle": 0, "tap400": 400, "tap700": 700, "tap1000": 1000}
IDLE = list(range(60, 1801, 60))


def boot(run):
    s, tap = [], RUNS[run]
    if tap:
        s += [f"wait {tap}", "hold START 4"]
    for f in IDLE:
        s += ["wait 60", f"layers {run}{f}", f"dumpram {run}{f}", f"shot {run}{f}"]
    play(run, s)


with cf.ThreadPoolExecutor(4) as ex:
    list(ex.map(boot, RUNS))
for run in RUNS:
    sheet([f"{run}{f}" for f in IDLE], run)
# the other times it was in control, after a game over or played another way; and paused
more = [(n, f) for n in ways for f in sorted(inplay[n]) if (n, f) != (way, at)]
more = more[::max(1, len(more) // 24)]
play("more", [x for n, f in more for x in (f"load w{n}_{f}", f"dumpram more{n}_{f}")] + [f"load w{way}_{at}", "tap START", "wait 60", "dumpram paused"])
I = [read(x + ".wram") for x in INS] + [read(f"more{n}_{f}.wram") for n, f in more]
paused = read("paused.wram")
O = [read(f"out{f}.wram") for f in outs] + [read(f"idle{f}.wram") for f in IDLE]
found = []
for adr in range(0x20000):
    v = I[0][adr]
    if any(x[adr] != v for x in I) or any(x[adr] == v for x in O):
        continue
    seen = collections.Counter(x[adr] for x in O)
    # best: a value of its own (not 0), the same single value everywhere else, low in memory
    found.append(((v == 0) * 4 + min(len(seen), 6) + (adr >= 0x2000) * 3 + (paused[adr] != v) * 2, adr, v, sorted(seen)))
found.sort()
say(f"bytes the same all through play ({len(I)} stops) and never so on the {len(O)} stops outside it: {len(found)}")
for _, adr, v, seen in found[:12]:
    say(f"  $7E{adr:04X}" .replace("$7E1", "$7E1") + f": {v:02X}, elsewhere " + " ".join(f"{x:02X}" for x in seen[:8]) if adr < 0x10000 else f"  $7F{adr - 0x10000:04X}: {v:02X}, elsewhere " + " ".join(f"{x:02X}" for x in seen[:8]))


def full(adr):
    return f"0x{0x7E0000 + adr:06X}"


rule = []
for _, adr, v, seen in found:
    if all(abs(adr - r[0]) > 8 for r in rule):
        rule.append((adr, v))
    if len(rule) == 2:
        break
if len(rule) < 2:
    say("TO DO: fewer than two bytes tell play from the rest: compare more places by hand")
probes = ", ".join(f"PROBE({full(x)}, 0x{v:02X})" for x, v in rule) or "PROBE(0, 0)"
what = [f"/* TO DO: what these are. The same all through the first {len(MOVES) * 50} frames of play, and", f" * never so at {len(O)} stops on the title and in the menus */"]

# ---------------------------------------------------------------- the HUD: lines of a layer that stay while the rest moves
SZ = W * H
lay = [read(x + ".lay") for x in INS]


def line(d, L, y):
    return d[L * SZ + y * W:L * SZ + (y + 1) * W]


def same(p, q):  # of what's drawn in either, how much is the same
    n = e = 0
    for x in range(0, W, 2):
        if p[x] or q[x]:
            n += 1
            e += p[x] == q[x]
    return e / n if n else None


steady = {}
for L in range(5):
    st = []
    for y in range(H):
        v = [same(line(lay[i], L, y), line(lay[i + 1], L, y)) for i in range(len(lay) - 1)]
        v = [x for x in v if x is not None]
        st.append(sum(v) / len(v) if len(v) >= len(lay) // 2 else None)
    steady[L] = st
moved = {L: sum(x is not None and x < 0.7 for x in steady[L]) for L in range(5)}
say("lines that changed while moving: " + ", ".join(f"{LAYERS[L][6:]} {moved[L]}" for L in range(5)))
hud = None
if not any(moved[L] > 40 for L in range(4)):
    say("nothing scrolled: the HUD can't be told from the place (--at another frame)")
else:
    for L in (2, 0, 1, 3, 4):
        # (a layer with nothing else on it may change more: a score, an icon that turns)
        alone = L < 4 and sum(any(any(line(d, L, y)) for d in lay) for y in range(H)) <= 64
        rows = [y for y in range(H) if steady[L][y] is not None and steady[L][y] >= (0.5 if alone else 0.85)]
        if len(rows) < 6:
            continue
        # from the top, or up from the bottom: gaps of up to 10 lines are the HUD's own
        runs = [[rows[0], rows[0]]]
        for y in rows[1:]:
            runs[-1][1:] = [y] if y - runs[-1][1] <= 10 else runs[-1][1:]
            if runs[-1][1] != y:
                runs.append([y, y])
        runs = [r for r in runs if r[1] - r[0] >= 5 and (r[0] < 64 or r[1] > 160)]
        say(f"  {LAYERS[L][6:]}: steady lines " + ", ".join(f"{p}-{q}" for p, q in runs))
        if hud is None and runs:
            hud = (L, *runs[0]) if runs[0][0] < 64 else (L, *runs[-1])
ins = [[sum(c != 0 for c in d[L * SZ + y0 * W:L * SZ + (y1 + 1) * W]) for d in lay] for L, y0, y1 in ([hud] if hud else [])]
if hud:
    L, y0, y1 = hud
    y0, y1 = max(0, y0 // 8 * 8), min(H, (y1 + 8) // 8 * 8)
    least = min(ins[0])
    say(f"HUD: {LAYERS[L]}, lines {y0}-{y1}, {least} pixels at least")
    if L == 4:
        say("TO DO: a HUD of sprites: tell them from the game's own (.sprites, .spriteMask, .spriteAttr; games/super_turrican)")
    play("hudpic", [f"load w{way}_{at}", f"split {1 << L} {y0} {y1}", "wait 1", "splitshot hud", "shot hud_gone"])
else:
    L, y0, y1, least = 2, 0, 32, 0

# ---------------------------------------------------------------- the HUD's own tiles: a better rule than any byte of memory
# A game often draws its HUD from a tilemap of its own, and something else (rain, water, text) from another one on the
# lines below, or instead of the HUD. So: which tilemap the HUD's lines come from, and which of its tiles never change.
hudmap = None
if hud and L < 4:
    s = []
    for m in [None, *range(0, 0x8000, 0x400)]:
        s += [f"load w{way}_{at}", f"split {1 << L} {y0} {y1}", f"splitmap {0 if m is None else L + 1} {m or 0:x}", "wait 1", "echo of", "splitbox"]
    n = [sum(map(int, re.findall(r"line +\d+: (\d+) px", part))) for part in play("hudmap", s).split("of\n")[1:]]
    if len(n) == 33 and n[0] and max(n[1:]) > n[0] * 0.6:  # (rain on some of the lines comes from another)
        hudmap = n.index(max(n[1:]), 1) * 0x400 - 0x400
        say(f"the HUD's tilemap: word ${hudmap:04X} of video memory, {max(n[1:]) / n[0]:.0%} of what's on those lines")
        VI = [read(x + ".vram") for x in INS]
        VO = [read(f"out{f}.vram") for f in outs] + [read(f"{r}{f}.vram") for r in RUNS for f in IDLE]
        cell = lambda v, w: v[w * 2:w * 2 + 2]
        words = [hudmap + r * 32 + c for r in range(y0 // 8, y1 // 8) for c in range(32)]
        often = collections.Counter(cell(VI[0], w) for w in words)  # (blanks and bars say little)
        fixed = [w for w in words if len({cell(v, w) for v in VI}) == 1 and often[cell(VI[0], w)] <= 2 and VI[0][w * 2]]
        # the other times it was in control, where most of these are there: a score or a weapon is another by then
        for v in (read(f"more{n}_{f}.vram") for n, f in more):
            still = [w for w in fixed if cell(v, w) == cell(VI[0], w)]
            if len(still) > len(fixed) / 2:
                fixed = still
        tiles = []
        for apart in (3, 1):  # the most telling first, and not all beside each other
            for w in sorted(fixed, key=lambda w: (sum(v[w * 2] == VI[0][w * 2] for v in VO), w)):
                if len(tiles) < 4 and all(abs(w - t) >= apart for t in tiles):
                    tiles.append(w)
        tiles.sort()
        fooled = sum(all(v[w * 2] == VI[0][w * 2] for w in tiles) for v in VO)
        say(f"tiles of the HUD that never change: {len(fixed)}; the rule's: " + " ".join(f"${w:04X}={VI[0][w * 2]:02X}" for w in tiles)
            + f"; there too at {fooled} of the {len(VO)} stops outside play")
        if len(tiles) >= 3:
            rule = [(0x2000000 + w * 2, VI[0][w * 2]) for w in tiles]
            probes = ", ".join(f"PROBE(AT_VRAM(0x{x - 0x2000000:04X}), 0x{v:02X})" for x, v in rule)
            what = [f"/* the HUD's own tiles, in its tilemap at word ${hudmap:04X} of video memory. TO DO: are they all of words,",
                    " * and none a number or a picture that changes later? Is the tilemap the same in every stage? */"]
            if fooled:
                what.insert(0, f"/* TO DO: these were there at {fooled} of {len(VO)} stops outside play too. Was the HUD up? */")
    else:
        say("the HUD's lines don't come from one tilemap")

# ---------------------------------------------------------------- the stage's own layers
back = [k for k in range(4) if not (hud and k == hud[0]) and sum(c != 0 for c in lay[0][k * SZ:(k + 1) * SZ]) > SZ // 20]
back = [k for k in back if moved[k] > 20] or back
say("stage: " + (" ".join(LAYERS[k] for k in back) or "no layer found"))

# ---------------------------------------------------------------- the logo: the longest still picture with something logo-like alone on a layer
cands = []
blocks = {}
for f in outs:
    for L2 in range(5):
        d = read(f"out{f}.lay")[L2 * SZ:(L2 + 1) * SZ]
        for y in range(0, H, 8):  # (what the way to play showed last counts most: the title comes after the makers' logos)
            if any(d[y * W:(y + 1) * W]):
                blocks[(L2, y, d[y * W:(y + 1) * W])] = f
for run in RUNS:
    L_ = [read(f"{run}{f}.lay") for f in IDLE]
    for i, f in enumerate(IDLE):
        for L2 in range(5):
            p = L_[i][L2 * SZ:(L2 + 1) * SZ]
            n = SZ - p.count(0)
            if not 3000 < n < SZ * 0.6:
                continue
            rows = [y for y in range(H) if W - p[y * W:(y + 1) * W].count(0) > 8]
            if not rows:
                continue
            # the tallest block of lines
            runs = [[rows[0], rows[0]]]
            for y in rows[1:]:
                if y - runs[-1][1] <= 3:
                    runs[-1][1] = y
                else:
                    runs.append([y, y])
            p0, p1 = max(runs, key=lambda r: r[1] - r[0])
            if not 24 <= p1 - p0 < 200:
                continue
            cut = slice(L2 * SZ + p0 * W, L2 * SZ + (p1 + 1) * W)
            still = 0
            while i + still + 1 < len(IDLE) and L_[i + still + 1][cut] == L_[i][cut]:
                still += 1
            if not still:
                continue
            there = [blocks.get((L2, y, p[y * W:(y + 1) * W]), 0) for y in range((p0 + 7) // 8 * 8, p1, 8)]
            there = sorted(there)[len(there) // 2]
            cands.append((min(still, 5) + min(len(set(L_[i][cut])), 24) / 6 + 10 * there / at - RUNS[run] / 1e4 - f / 1e5, f, L2, p0, p1 + 1, n, still, run))
cands.sort(reverse=True)
for c in cands[:4]:
    say(f"  logo? frame {c[1]}, {LAYERS[c[2]]}, lines {c[3]}-{c[4]}, {c[5]} pixels, still for {c[6] + 1} s ({c[7]})")
if cands:
    _, f, L2, p0, p1, _, _, run = cands[0]
    steps = [("0", RUNS[run]), ("PAD_START", 4), ("0", f)] if RUNS[run] else [("0", f)]
    logo = (steps, L2, p0, p1)
    say(f"logo: {run}, frame {f}, {LAYERS[L2]}, lines {p0}-{p1}")
    play("logopic", [f"hold {'START' if b != '0' else '-'} {n}" for b, n in steps] + [ f"split {1 << L2} {p0} {p1}", "wait 1", "splitshot logo"])
else:
    say("TO DO: no logo found (see idle.png and tap*.png)")

# ---------------------------------------------------------------- screens that a button opens
opened = []
later = f"load w{way}_{at}\n" + "\n".join(f"hold {b} 50" for b in MOVES) + "\nwait 30\nsave later"
play("later", later.split("\n"))
for b in "START SELECT X Y L R A".split():
    s = []
    for k, st in enumerate((f"w{way}_{at}", "later")):
        s += [f"load {st}", "wait 1", f"shot {b}_no{k}", f"load {st}", f"tap {b}", "wait 120", f"shot {b}_{k}", f"dumpram {b}_{k}",
              f"echo {b}_{k}", "control", f"tap {b}", "wait 120", f"shot {b}_back{k}", "control"]
    log = play("button_" + b, s)
    ctl = re.findall(r"control: (\w+)", log)
    P = [Image.open(f"{OUT}/{b}_{k}.png").convert("RGB").tobytes() for k in (0, 1)]
    N = [Image.open(f"{OUT}/{b}_no{k}.png").convert("RGB").tobytes() for k in (0, 1)]
    # the outlines, so a picture that's only darker is the same one
    edges = [[p[i:i + 3] != p[i + 3:i + 6] for i in range(0, len(p) - 3, 3)] for p in (*P, *N)]
    other = min(sum(x != y for x, y in zip(edges[k], edges[k + 2])) / max(1, sum(x or y for x, y in zip(edges[k], edges[k + 2]))) for k in (0, 1))
    shut = ctl[0] == ctl[2] == "no" and "yes" in (ctl[1], ctl[3])  # (an enemy may have got the player meanwhile)
    if not shut:
        continue
    say(f"{b} stops the game and starts it again: " + (f"another screen ({other:.0%} of the outlines)" if other > 0.5 else f"the same picture ({other:.0%} changed): a pause"))
    if other <= 0.5:
        continue
    # what says it's up: the same byte on it both times, and never so in play
    M = [read(f"{b}_{k}.wram") for k in (0, 1)]
    shown = [(M[0][x], x) for x in range(0x20000) if M[0][x] == M[1][x] and all(i[x] != M[0][x] for i in I)]
    shown = sorted((((v == 0) * 4 + (x >= 0x2000) * 3, x, v) for v, x in shown))[:2]
    # a sign: the busiest 48x8 that's the same from both places and not there in play
    lit = lambda p, x, y: max(p[(y * W + x) * 3:(y * W + x) * 3 + 3]) >= 150
    top = (0, 0, 0)
    for y in range(0, H - 8, 4):
        for x in range(0, W - 48, 8):
            if any(P[0][((y + r) * W + x) * 3:((y + r) * W + x + 48) * 3] != P[1][((y + r) * W + x) * 3:((y + r) * W + x + 48) * 3] for r in range(8)):
                continue
            edges = sum(lit(P[0], x + c, y + r) != lit(P[0], x + c + 1, y + r) for r in range(8) for c in range(47))
            top = max(top, (edges, x, y))
    sign = None
    if top[0] > 20:
        sign = re.search(r"sign: (\{.*\})", play("sign", [f"load w{way}_{at}", f"tap {b}", "wait 120", f"signhere {top[1]} {top[2]} 48 8"]))[1]
    say(f"  up when: " + ", ".join(f"PROBE({full(x)}, 0x{v:02X})" for _, x, v in shown) + f"; sign {sign}")
    opened.append((b, shown, sign))
sheet([f"{b}_{k}" for b in "START SELECT X Y L R A".split() for k in (0, 1)], "buttons", 2, 1)

# ---------------------------------------------------------------- the draft
sym = lambda s: s.replace("\\", "\\\\").replace('"', '\\"')
bg = lambda ks: " | ".join(LAYERS[k] for k in ks)
P = [f"/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */",
     f"/* {title}. Everything known about this game is here and in this directory",
     " * (README.md: the rules, the memory and how each value was found; tests/:",
     " * harness scripts). A draft by tools/newgame.py: TO DO says what's to check. */",
     '#include "profiles.h"', "",
     *what,
     f"#define IN_PLAY {probes}", "", f"const Profile game_{a.id} = {{", f'\t.id = "{a.id}",', f'\t.title = "{sym(title)}",', '\t.brief = "HUD",',
     "\t.about = {", '\t\t[LANG_EN] = "The HUD on the bottom screen.",', '\t\t[LANG_ES] = "El HUD en la pantalla de abajo.",', "\t},",
     f'\t.header = "{sym(header)}",', f"\t.crc32 = {{ 0x{crc} }},"]
if logo:
    P.append(f"\t.logo = {{ .steps = {{ {', '.join('{ %s, %d }' % x for x in logo[0])} }}, .layers = {LAYERS[logo[1]]}, .y0 = {logo[2]}, .y1 = {logo[3]} }},")
if hud:
    P += ["\t.split = {", f"\t\t{{ .when = {{ IN_PLAY }}, .kind = SPLIT_HUD, .layers = {LAYERS[L]}, .y0 = {y0}, .y1 = {y1}" + (f", .mapOf = {L + 1}, .map = 0x{hudmap:04X}" if hudmap is not None else "") + " },", "\t},",
          f"\t.hudShowY0 = {y0}, .hudShowY1 = {y1},", f"\t/* ({least} pixels at least) */", f"\t.hudMin = {max(1, least // 4)}, .idleAfter = 120,"]
if back:
    P += ["\t/* TO DO: .room, what changes with the place; without it: when the screen has been black */",
          f"\t.back = {{ .take = {{ IN_PLAY }}, .wait = 60, .layers = {bg(back)}" + (f", .y = {y1}, .w = {W}, .h = {H - y1}" if hud and y0 == 0 and y1 <= 64 else "") + " },"]
for b, shown, sign in opened[:1]:
    P += [f"\t/* TO DO: {b} opens another screen ({b}_0.png): worth showing? As a start:",
          f"\t.map = {{ .enabled = true, .open = {{ {{ PAD_{b}, 4 }}, {{ 0, 30 }} }}, .live = {{ IN_PLAY }},",
          "\t         .shown = { " + ", ".join(f"PROBE({full(x)}, 0x{v:02X})" for _, x, v in shown) + " },", f"\t         .sign = {{ {sign or 'TO DO'} }},",
          "\t         .openWithin = 180, .settleMax = 120, .stableFrames = 4, .maxDiff = 200,", "\t         .minForeground = 500, .animFrames = 1, .refresh = 300 }, */"]
P += ["};", ""]
route = "\n".join([f"mash {WAYS[way]} 90 {STEP}"] * (at // STEP))
files = {"profile.c": "\n".join(P)}
files["game.json"] = json.dumps({"order": 1000, "version": "TO DO: region", "second": "In play: the HUD", "short": "HUD", "checked": "On a PC only",
                                 "notes": "Only the start of the game was checked"}, indent=1, ensure_ascii=False) + "\n"
rom = open(a.rom, "rb").read()
rom = rom[len(rom) % 1024:]
import hashlib  # noqa: E402

files["README.md"] = f"""# {title}

| | |
|---|---|
| Module | `{a.id}` ([profile.c](profile.c)) |
| ROM | TO DO: region, {len(rom) // 1024} KB |
| CRC32 | `{crc}` |
| SHA-1 | `{hashlib.sha1(rom).hexdigest().upper()}` |
| Address sources | Found with `tools/newgame.py` (memory compared between play and the title and menus). TO DO: check each |

## Rules: what the second screen shows

- **1** In play: the HUD, over the game's logo. TO DO
- **2** Title and menus: the game's logo

## Memory (WRAM)

| Address | What it is | Values seen |
|---|---|---|
""" + "".join(f"| video memory, word `${(x - 0x2000000) // 2:04X}` | A tile of the HUD | `{v:02X}` in play |\n" if x >= 0x2000000 else f"| `${0x7E0000 + x:06X}` | In play (TO DO: what it is) | `{v:02X}` in play |\n" for x, v in rule) + f"""
## Tests

`python tools/check.py ROMDIR {a.id}` (`new_game.txt`: from power-on to play; `second_screen.txt`: moving, paused; `logo.txt`).

## To do

- Everything marked TO DO, and every place past the first minute of play.
"""
exp = [f"expect 0x{x if x >= 0x2000000 else 0x7E0000 + x:06X} {v:02X}" for x, v in rule]
files["tests/order"] = "new_game.txt\nsecond_screen.txt\n" + ("logo.txt\n" if logo else "")
files["tests/new_game.txt"] = "\n".join([f"# {title}: from power-on to play. Leaves in OUTDIR:", "#   play     the start of play", route, *exp, "save play", "both 60 play empty", ""])
files["tests/second_screen.txt"] = "\n".join([f"# {title}: the second screen while moving, paused and on", "load play", *(f"hold {b} 50" for b in MOVES[:6]), *exp, "both 90 moving" + (" back" if back else ""),
                                              "tap START", "wait 30", "both 60 paused", "tap START", "wait 30", "both 60 on", "sheet s", ""])
if logo:
    files["tests/logo.txt"] = "# the logo on the title screen (the profile's `logo`). TO DO: its size and CRC32 after it, once it's right\nlogo logo\n"
for f, t in files.items():
    for base in [f"{OUT}/draft"] + ([f"games/{a.id}"] if a.write else []):
        os.makedirs(os.path.dirname(f"{base}/{f}"), exist_ok=True)
        open(f"{base}/{f}", "w", encoding="utf-8", newline="\n").write(t)
if a.write:
    subprocess.run([sys.executable, "tools/gamelists.py"], check=True)
say(f"the draft: {'games/' + a.id if a.write else OUT + '/draft'}")
open(f"{OUT}/report.txt", "w", encoding="utf-8").write("\n".join(said) + "\n")
for f in glob.glob(OUT + "/*.wram") + glob.glob(OUT + "/*.vram") + glob.glob(OUT + "/*.cgram") + glob.glob(OUT + "/*.oam") + glob.glob(OUT + "/*.lay") + glob.glob(OUT + "/w[0-9]_*.*") + [f"{OUT}/{r}{f}.png" for r in RUNS for f in IDLE]:
    if not f.endswith(f"w{way}_{at}.state"):
        os.remove(f)
