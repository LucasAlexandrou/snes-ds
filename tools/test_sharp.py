#!/usr/bin/env python3
"""Every letter, button, arrow and star of the menus is drawn at the size its picture was made: python3 tools/test_sharp.py ROM
(Linux, after python build.py linux). Walks the menus in both looks at both screens' sizes and fails if the log says "stretched"."""
import os, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
os.chdir(ROOT)
D = "build/t/sharp"
os.makedirs(D, exist_ok=True)
rom = sys.argv[1]
LIST = "X Y START A B DOWN A B DOWN A A B B B".split()
GAME = "HOME DOWN DOWN DOWN A B R UP RIGHT DOWN RIGHT LEFT R DOWN R DOWN DOWN DOWN DOWN DOWN DOWN DOWN HOME".split()
bad = 0
for size in ("640x960", "1024x1536"):
    for look in ("purple", "colors"):
        for name, steps, args in (("list", LIST, []), ("grid", ["RIGHT", "X"], ["--library-view=grid"]), ("game", GAME, ["--auto_load=0", rom])):
            t, out = 90, []
            for s in steps:
                out += [f"{t} {s}", f"{t + 3} -"]
                t += 7
            if name == "game":
                out += [f"{t} SWIPE:0.5,0.99,0.5,0.8", f"{t + 30} -"]
                t += 40
            open(D + "/s.txt", "w").write("\n".join(out + [f"{t} QUIT"]) + "\n")
            env = dict(os.environ, SDL_VIDEODRIVER="offscreen", SDL_AUDIODRIVER="dummy", SNESDUAL_AUDIO_SAMPLES="480", SNESDUAL_WINDOW=size, SNESDUAL_LANG_ASK="0")
            p = subprocess.run([os.path.abspath("build/linux/snes-dual"), f"--state-dir={D}/st", f"--save-dir={D}/st", "--rom-dir=" + os.path.dirname(rom), "--look=" + look,
                                f"--input-script={D}/s.txt"] + args, env=env, capture_output=True, text=True, errors="replace")
            lines = sorted({l for l in p.stderr.splitlines() if l.startswith("stretched")})
            ok = not p.returncode and not lines and "renderer: " in p.stderr
            bad += not ok
            print("ok  " if ok else "FAIL", size, look, name, *lines[:4], sep="  ")
sys.exit(bad != 0)
