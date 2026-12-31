#!/usr/bin/env python3
"""Overlays, on the real program: python3 tools/test_overlay.py ROM [ROM_WITH_FEWER_LINES STATE] (Linux, after python build.py
linux). The second game: one whose picture loses its HUD lines (Super Metroid), and a save state where it does. Works in build/t/overlay."""
import os, shutil, struct, subprocess, sys, zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
os.chdir(ROOT)
sys.path.insert(0, "tools")
from overlay_templates import rect
D = "build/t/overlay"
shutil.rmtree(D, ignore_errors=True)
os.makedirs(D + "/a/overlays")
rom = sys.argv[1]
base = lambda r: os.path.splitext(os.path.basename(r))[0]
bad = 0


def check(what, ok):
    global bad
    bad += not ok
    print("ok  " if ok else "FAIL", what, flush=True)


class Bmp:
    def __init__(s, path):
        s.b = open(path, "rb").read()
        s.off, s.w, s.h = struct.unpack_from("<I", s.b, 10)[0], *struct.unpack_from("<ii", s.b, 18)
        s.n = struct.unpack_from("<H", s.b, 28)[0] // 8
        s.up, s.h = s.h > 0, abs(s.h)

    def row(s, y, x, w):
        p = s.off + (s.h - 1 - y if s.up else y) * ((s.w * s.n + 3) & ~3)
        return s.b[p + x * s.n:p + (x + w) * s.n]

    def at(s, x, y):
        return tuple(s.row(y, x, 1)[2::-1])


def run(size, *args, r=rom, script=None, n="s", state=None):
    w, h = size
    open(D + "/s.txt", "w").write((script or f"900 SHOT:{D}/{n}.bmp") + "\n920 QUIT\n")
    env = dict(os.environ, SDL_VIDEODRIVER="offscreen", SDL_AUDIODRIVER="dummy", SNESDUAL_AUDIO_SAMPLES="480", SNESDUAL_WINDOW=f"{w}x{h * 2}", SNESDUAL_LANG_ASK="0", SNESDUAL_NOPACE="1")
    p = subprocess.run([os.path.abspath("build/linux/snes-dual"), f"--state-dir={D}/st", f"--save-dir={D}/st", f"--screenshot-dir={D}/shots", f"--asset_dir={D}/a", "--rom-dir=" + D,
                        "--quick_bar_hint=0", "--auto_load=0", "--save_on_quit=0", f"--input-script={D}/s.txt"] + ([f"--load-state={state}"] if state else []) + list(args) + [r], env=env, capture_output=True, text=True, errors="replace")
    if p.returncode:
        check("ends well " + " ".join(args), False)
    return p.stderr, Bmp(f"{D}/{n}.bmp") if os.path.exists(f"{D}/{n}.bmp") else None


def png(name, color, w=640, h=480, hole=None, alpha=255):
    x, y, pw, ph = hole or (45, 0, 549, 480)
    s, c = bytes(color) + bytes([alpha]), b"\xff\0\xff\0"
    rows = b"".join(b"\0" + (s * x + c * pw + s * (w - x - pw) if y <= k < y + ph else s * w) for k in range(h))
    part = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    open(f"{D}/a/overlays/{name}.png", "wb").write(b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) + part(b"IDAT", zlib.compress(rows)) + part(b"IEND", b""))


def clear():
    for f in os.listdir(D + "/a/overlays"):
        if f.endswith(".png"):
            os.remove(f"{D}/a/overlays/{f}")


S, P = (640, 480), (1024, 768)
RED, GREEN, BLUE, GOLD = (200, 20, 20), (20, 200, 20), (20, 20, 200), (200, 160, 20)
BODY = {"purple": (0xD2, 0xCF, 0xD7), "colors": (0xD6, 0xD4, 0xCF)}
FOUR = {"purple-light": BODY["purple"], "purple-dark": (0x36, 0x35, 0x3B), "colors-light": BODY["colors"], "colors-dark": (0x34, 0x37, 0x3B)}


def same_inside(a, b, size, mode, scr):
    x, y, w, h = rect(*size, mode)
    y += scr * size[1]
    return all(a.row(k, x, w) == b.row(k, x, w) for k in range(y, y + h))


print("-- SNES DS's own: never over the picture, there where there's room")
for size in (S, P):
    for mode, name in (("fill", "fill"), ("square", "square"), ("integer", "whole"), ("stretch", "stretch")):
        m = (f"--scale={mode}", f"--map_scale={mode}", "--map=0")
        _, off = run(size, *m, "--overlay=off", n="off")
        for look in FOUR:
            _, on = run(size, *m, "--overlay=" + look)
            ok = all(same_inside(off, on, size, name, s) for s in (0, 1))
            for s in (0, 1):
                corner = on.at(3, s * size[1] + 3)
                ok &= corner == FOUR[look] if name in ("square", "whole") else corner == off.at(3, s * size[1] + 3)
            check(f"{size[0]}x{size[1]} {name} {look}", ok)
print("-- not chosen yet: the light one of the look; chosen: with either look")
for look in BODY:
    for o in ("auto", "snesds"):  # (snesds: 0.2.0-test1's)
        _, b = run(S, "--scale=square", "--look=" + look, "--overlay=" + o)
        check(f"{o} {look}", b.at(3, 3) == BODY[look])
_, b = run(S, "--scale=square", "--look=purple", "--overlay=colors-dark")
check("colors-dark in the Purple look", b.at(3, 3) == FOUR["colors-dark"])
print("-- with every shader")
for sh in ("sharp", "grid", "scanlines", "lcd", "subpixel", "crt", "soft", "nearest"):
    m = ("--scale=square", "--map_scale=integer", "--map=0", "--shader=" + sh)
    _, off = run(S, *m, "--overlay=off", n="off")
    _, on = run(S, *m)
    check(sh, same_inside(off, on, S, "square", 0) and same_inside(off, on, S, "whole", 1) and on.at(3, 3) == BODY["purple"] == on.at(3, 483))
SQ = ("--scale=square", "--map_scale=square")
print("-- which screens")
for args, top, bottom in ((("--overlay_screens=top",), True, False), (("--overlay_screens=bottom",), False, True), (("--overlay_screens=top", "--swap=1"), True, False)):
    _, b = run(S, *SQ, *args)
    check(" ".join(args), (b.at(3, 3) == BODY["purple"], b.at(3, 483) == BODY["purple"]) == (top, bottom))
OWN = SQ + ("--overlay=own",)
print("-- your own: the most specific file")
g = base(rom)
order = [("top", RED), ("top-square", GREEN), (g + "-top", BLUE), (g + "-top-square", GOLD)]
for name, color in order:
    png(name, color)
    log, b = run(S, *OWN)
    check(name + ".png", b.at(3, 3) == color and b.at(3, 483) == BODY["purple"] and "bottom screen, square: no file" in log)
_, b = run(S, *OWN, "--scale=integer")
check("a size without a file of its own takes the game's", b.at(3, 3) == BLUE)
_, b = run(S, *OWN, "--swap=1")
check("swapped: the file stays on its screen", b.at(3, 3) == GOLD)
clear()
png("top", RED), png("bottom-whole", GREEN, hole=(64, 16, 512, 448))
_, b = run(S, *OWN, "--map_scale=integer")
check("a file for each screen", b.at(3, 3) == RED and b.at(3, 483) == GREEN)
print("-- files that don't work")
clear()
open(f"{D}/a/overlays/top-square.png", "w").write("not a picture")
log, b = run(S, *OWN)
check("broken: SNES DS's own, and the log says so", b.at(3, 3) == BODY["purple"] and "top-square.png can't be used" in log)
check("said once, not every frame", log.count("top-square.png") == 1)
png("top", BLUE)
_, b = run(S, *OWN)
check("broken: the next name first", b.at(3, 3) == BLUE)
data = open(f"{D}/a/overlays/top.png", "rb").read()
open(f"{D}/a/overlays/top-square.png", "wb").write(data[:len(data) // 2])
_, b = run(S, *OWN)
check("cut short", b is not None and b.at(630, 300) == BLUE)
open(f"{D}/a/overlays/top-square.png", "wb").write(data[:16] + struct.pack(">II", 8000, 8000) + data[24:])
log, b = run(S, *OWN)
check("far too large: left out", b.at(3, 3) == BLUE and "left out" in log)
open(f"{D}/a/overlays/top-square.png", "wb").close()
_, b = run(S, *OWN)
check("empty", b.at(3, 3) == BLUE)
print("-- stretched, half see-through, over the picture")
clear()
png("top", GREEN, 1024, 768, (73, 0, 878, 768)), png("bottom", GREEN, 320, 240, (24, 0, 272, 240))
_, b = run(S, *OWN)
check("other sizes fit the screen", b.at(3, 3) == GREEN == b.at(636, 470) and b.at(3, 483) == GREEN)
pink = [1 for y in range(0, 960, 7) for x in range(640) if (lambda c: c[0] > 230 and c[1] < 40 and c[2] > 230)(b.at(x, y))]
check("the see-through part's color stays out", not pink)
clear()
png("top", (200, 100, 50), alpha=128)
_, b = run(S, *OWN)
check("half see-through on black", all(abs(a - e) <= 2 for a, e in zip(b.at(3, 3), (100, 50, 25))))
png("top-fill", GOLD, hole=(20, 20, 600, 440))
_, b = run(S, *OWN, "--scale=fill")
check("over the picture where you drew", b.at(3, 3) == GOLD)
print("-- folders")
clear()
for d, c in (("My bezel", BLUE), ("templates", GOLD)):
    os.makedirs(f"{D}/a/overlays/{d}")
    png(d + "/top", c)
os.makedirs(D + "/a/overlays/Empty")
png("top", RED)
_, b = run(S, *SQ, "--overlay=own/My bezel")
check("a folder's file", b.at(3, 3) == BLUE and b.at(3, 483) == BODY["purple"])
png("My bezel/" + g + "-top", GREEN)
_, b = run(S, *SQ, "--overlay=own/My bezel")
check("the game's own in it", b.at(3, 3) == GREEN)
log, b = run(S, *SQ, "--overlay=own/Gone")
check("a folder that's gone: SNES DS's own", b.at(3, 3) == BODY["purple"] and "no file of your own" in log)
os.remove(f"{D}/a/overlays/My bezel/{g}-top.png")
print("-- a game that shows fewer lines")
if len(sys.argv) > 3:
    r2, st = sys.argv[2:4]
    clear()
    png("top-square", RED)
    _, off = run(S, *SQ, "--overlay=off", r=r2, state=st, n="off")
    log, b = run(S, *OWN, r=r2, state=st)
    check("its picture is the larger one", " 192 0 made" in log)
    check("a file for every game stays off it", off.row(240, 0, 640) == b.row(240, 0, 640))
    png(base(r2) + "-top-square", BLUE, hole=(10, 10, 620, 460))
    _, b = run(S, *OWN, r=r2, state=st)
    check("the game's own file is drawn as it is", b.at(3, 3) == BLUE)
else:
    print("    left out")
print("-- in the menu")
clear()
png("top", RED)
t, out = 700, []


def press(b):
    global t
    out.append(f"{t} {b}\n{t + 3} -")
    t += 7


def shot(n):
    global t
    out.append(f"{t + 4} SHOT:{D}/{n}.bmp")
    t += 8


for b in "HOME R DOWN DOWN".split():  # (Picture size, Map size, Overlay)
    press(b)
for i in range(8):
    shot(f"m{i}"), press("RIGHT")
press("LEFT"), press("LEFT"), press("DOWN"), press("LEFT"), shot("m8")
log, _ = run(S, *SQ, script="\n".join(out), n="none")
px = [Bmp(f"{D}/m{i}.bmp").at(3, 3) for i in range(9)]
names = [l.split("= ")[1][:-12] for l in log.splitlines() if l.startswith("setting: overlay =")]
print("   ", ", ".join(names))
check("each by its name", names[:7] == ["Purple dark", "Four colors light", "Four colors dark", "My own", "My bezel", "Off", "Purple light"])
check("each seen at once", px[:8] == [FOUR["purple-light"], FOUR["purple-dark"], FOUR["colors-light"], FOUR["colors-dark"], RED, BLUE, (0, 0, 0), FOUR["purple-light"]])
check("Overlay on: Bottom screen, seen at once", px[8] == (0, 0, 0))
kv = open(f"{D}/st/{g}.cfg").read()
check("kept for this game", "overlay_screens = bottom" in kv and "overlay = off" in kv)
open(f"{D}/st/{g}.cfg", "w").write("overlay = own/My bezel\n")
_, b = run(S, *SQ)
check("a folder kept in a game's settings", b.at(3, 3) == BLUE)
shutil.rmtree(D + "/st")
print("-- Take screenshot")
t, out = 700, []
for b in "HOME DOWN DOWN DOWN DOWN DOWN A".split():
    press(b)
log, _ = run(S, *SQ, script="\n".join(out), n="none")
shots = os.listdir(D + "/shots") if os.path.exists(D + "/shots") else []
check("one taken", len(shots) == 1 and "screenshot 640x960" in log)
print("FAILED" if bad else "all ok")
sys.exit(bad != 0)
