#!/usr/bin/env python3
"""The pause menu's This game / All games, on the real program: python3 tools/test_scope.py ROM OTHER_ROM (Linux, after
python build.py linux; LD_LIBRARY_PATH as the program needs it). Works in build/t/scope."""
import os, shutil, struct, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
os.chdir(ROOT)
D = "build/t/scope"
rom, other = sys.argv[1:3]
bad = 0


def check(what, ok):
    global bad
    bad += not ok
    print("ok  " if ok else "FAIL", what)


def cfg(path):
    out = {}
    if os.path.exists(path):
        for line in open(path):
            if "=" in line and line[0] != "#":
                k, v = line.split("=", 1)
                out[k.strip()] = v.strip()
    return out


def run(r, *steps):
    """plays r, presses the steps ("=name": a picture); the log"""
    t, out = 1500, []  # (the picture has faded in)
    for s in steps:
        if s[0] == "=":
            out.append(f"{t + 10} SHOT:{D}/{s[1:]}.bmp")
            t += 14
        else:
            out += [f"{t} {s}", f"{t + 3} -"]
            t += 7
    out.append(f"{t + 10} QUIT")
    open(D + "/s.txt", "w").write("\n".join(out) + "\n")
    env = dict(os.environ, SDL_VIDEODRIVER="offscreen", SDL_AUDIODRIVER="dummy", SNESDUAL_AUDIO_SAMPLES="480", SNESDUAL_WINDOW="640x960", SNESDUAL_LANG_ASK="0", SNESDUAL_NOPACE="1")
    p = subprocess.run([os.path.abspath("build/linux/snes-dual"), f"--state-dir={D}/st", f"--save-dir={D}/st", "--rom-dir=" + D, "--quick_bar_hint=0",
                        f"--input-script={D}/s.txt", r], env=env, capture_output=True, text=True, errors="replace")
    check("ends well", p.returncode == 0)
    return p.stderr


def bars(name):
    """does the picture on the top screen leave its sides empty (Square pixels), instead of filling it?"""
    b = open(f"{D}/{name}.bmp", "rb").read()
    off, w, h, bpp = struct.unpack_from("<I", b, 10)[0], *struct.unpack_from("<ii", b, 18), struct.unpack_from("<H", b, 28)[0]
    step, row = bpp // 8, (w * bpp // 8 + 3) & ~3
    lit = 0
    for y in range(100, 400):
        yy = y if h < 0 else h - 1 - y
        for x in (4, 12, 20):
            lit += any(b[off + yy * row + x * step:off + yy * row + x * step + 3])
    return lit == 0


shutil.rmtree(D, ignore_errors=True)
os.makedirs(D + "/st")
base = lambda r: os.path.splitext(os.path.basename(r))[0]
G, O, P = f"{D}/st/{base(rom)}.cfg", f"{D}/st/{base(other)}.cfg", f"{D}/st/prefs.cfg"
# as 0.2.0 left them, its theme and color included; both games with a map size of their own
open(P, "w").write("scale = fill\nmap_scale = fill\ntheme = light\naccent = red\nauto_load = 0\noverlay = off\nshow_fps = 0\n")
for f in (G, O):
    open(f, "w").write("map_scale = square\n")
otherWas = open(O).read()

ALL = ("HOME", "R", "UP", "RIGHT")  # Display, Applies to: All games
print("-- this game")
run(rom, "HOME", "R", "=fill", "RIGHT", "=own", "HOME")
check("saved for this game", "scale" in cfg(G) and cfg(G)["scale"] != "fill")
check("not for the others", cfg(P)["scale"] == "fill")
check("seen at once", not bars("fill") and bars("own"))
print("-- after a restart")
run(rom, "HOME", "R", "=again", "X", "=reset", "HOME")
check("kept", bars("again"))
print("-- X: the same as all games again")
check("this game's value gone, seen at once", "scale" not in cfg(G) and not bars("reset"))
check("its other value stays", cfg(G).get("map_scale") == "square")
print("-- all games, this game having a value of its own")
run(rom, "HOME", "R", "RIGHT", "HOME")
run(rom, *ALL, "DOWN", "DOWN", "LEFT", "=drop1", "LEFT", "=drop2", "HOME")
a = cfg(P)["scale"]
check("saved for all games", a != "fill")
check("this game's own value dropped", "scale" not in cfg(G))
check("its other value stays", cfg(G).get("map_scale") == "square")
check("other games' own values untouched", open(O).read() == otherWas)
run(rom, "HOME", "R", "RIGHT", "LEFT", "HOME")
check("the same as all games again needs no value of its own", "scale" not in cfg(G))
print("-- all games, seen at once and kept")
kv = open(P).read().replace("scale = " + a, "scale = fill", 1)
open(P, "w").write(kv)
run(rom, *ALL, "=f1", "DOWN", "DOWN", "RIGHT", "=f2", "HOME")
check("seen at once", not bars("f1") and bars("f2"))
run(rom, "=f3")
check("after a restart", bars("f3"))
run(other, "=f4")
check("in another game too", bars("f4"))
check("other games' own values untouched", open(O).read() == otherWas)
print("-- the look")
log = run(rom, *ALL, "DOWN", "=l1", "RIGHT", "=l2", "HOME")
check("switched at once", cfg(P).get("look") == "colors" and open(D + "/l1.bmp", "rb").read() != open(D + "/l2.bmp", "rb").read())
check("never this game's", "look" not in cfg(G))
print("-- every row of all games steps")
for tab in (1, 2, 3):
    log = run(rom, "HOME", *["R"] * tab, "UP", "RIGHT", *["DOWN", "RIGHT"] * 16, "HOME")
    n = log.count("(all games)")
    print("    tab", tab, "-", n, "changes")
    check("rows change", n >= 10)
check("other games' own values untouched", open(O).read() == otherWas)
print("FAILED" if bad else "all ok")
sys.exit(bad != 0)
