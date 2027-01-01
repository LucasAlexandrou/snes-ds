#!/usr/bin/env python3
"""dist/overlays/templates: a gray PNG for each screen and picture size that leaves room, see-through where the picture goes.
python tools/overlay_templates.py [--table]: the same sums as src/ui_draw.c's fit_rect_at."""
import math, os, struct, sys, zlib

SCREENS = {"RG DS": (640, 480), "RG DS Plus": (1024, 768)}


def rect(sw, sh, mode, h=224):
    if mode == "stretch":
        return 0, 0, sw, sh
    aw = h * 4 / 3 if mode == "fill" else 256
    s = min(sw / aw, sh / h)
    if mode == "whole":
        s = int(s)
    w, k = min(sw, math.floor(aw * s + 0.5)), min(sh, math.floor(h * s + 0.5))
    return (sw - w) // 2, (sh - k) // 2, w, k


def png(w, h, hole):
    x, y, pw, ph = hole
    solid, clear = b"\x90\x90\x94\xff", b"\0\0\0\0"
    rows = b"".join(b"\0" + (solid * x + clear * pw + solid * (w - x - pw) if y <= r < y + ph else solid * w) for r in range(h))
    part = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    return b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) + part(b"IDAT", zlib.compress(rows, 9)) + part(b"IEND", b"")


if __name__ == "__main__":
    os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    for name, (w, h) in SCREENS.items():
        for lines in (224, 192):
            for m in ("fill", "square", "whole", "stretch"):
                x, y, pw, ph = rect(w, h, m, lines)
                if "--table" in sys.argv:
                    print(f"{name:11}{w}x{h}  {lines} lines  {m:8} picture {pw}x{ph}  left {x}  right {w - pw - x}  top {y}  bottom {h - ph - y}")
                elif lines == 224 and m in ("square", "whole"):
                    f = f"dist/overlays/templates/{m}-{w}x{h}.png"
                    open(f, "wb").write(png(w, h, (x, y, pw, ph)))
                    print(f)
