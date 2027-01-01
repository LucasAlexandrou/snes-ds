#!/usr/bin/env python3
"""Builds SNES DS with Zig's C compiler: python build.py linux|arm|harness [--zig PATH --sdl PREFIX --out DIR]

linux: x86_64, for tests on a PC; arm: the RG DS (aarch64, glibc 2.31 on).
harness: tools/harness.c for this computer, for the games' tests (needs no SDL).
--zig: Zig 0.17 (its C compiler); else the one on the PATH, or $ZIG.
--sdl: an SDL2 2.x for that target (PREFIX/include/SDL2, PREFIX/lib); else sdl/linux or sdl/arm.
src/fonts_data.c is made from assets/fonts the first time. Only files whose
sources or headers changed are compiled again."""
import argparse, concurrent.futures as cf, glob, hashlib, os, subprocess, sys

R = os.path.dirname(os.path.abspath(__file__))
os.chdir(R)
T = {
    "linux": (["-target", "x86_64-linux-gnu.2.31"], "sdl/linux"),
    "arm": (["-target", "aarch64-linux-gnu.2.31", "-mcpu=cortex_a55"], "sdl/arm"),
}
ap = argparse.ArgumentParser()
ap.add_argument("target", choices=[*T, "harness"])
ap.add_argument("--zig", default=os.environ.get("ZIG", "zig"))
ap.add_argument("--sdl")
ap.add_argument("--out")
ap.add_argument("-O", default="-O3")
a = ap.parse_args()
if a.target == "harness":
    src = ["tools/harness.c"] + ["src/%s.c" % f for f in ("core", "mapcap", "screen2", "fade", "profiles", "romfile", "logo")] + ["tools/replay.c"]
    src += glob.glob("games/*.c") + glob.glob("games/*/*.c") + glob.glob("third_party/lakesnes/*.c") + ["third_party/zip/zip.c"]
    os.makedirs("build", exist_ok=True)
    exe = "build/snesds-test.exe" if os.name == "nt" else "build/harness"
    sys.exit(subprocess.run([a.zig, "cc", "-O3", "-fno-sanitize=undefined", "-w", "-Ithird_party", "-Isrc", "-Ithird_party/lakesnes", "-Ithird_party/zip",
                             *src, "-o", exe, *([] if os.name == "nt" else ["-lpthread", "-lm"])]).returncode)
if not os.path.exists("src/fonts_data.c"):
    subprocess.run([sys.executable, "tools/embed_fonts.py"], check=True)
flags, sdl = T[a.target]
sdl = a.sdl or sdl
out = a.out or "build/" + a.target
os.makedirs(out, exist_ok=True)
version = open("VERSION").read().strip()

own = glob.glob("src/*.c") + glob.glob("games/*.c") + glob.glob("games/*/*.c")
libs = glob.glob("third_party/lakesnes/*.c") + ["third_party/zip/zip.c"]
libs += glob.glob("third_party/libwebp/src/**/*.c", recursive=True)
libs += [f for f in glob.glob("third_party/rcheevos/src/**/*.c", recursive=True)
         if not f.endswith(("rc_client_external.c",))]
# the same order on every system, so the program comes out the same
own, libs = (sorted(x.replace("\\", "/") for x in l) for l in (own, libs))
inc = ["src", "third_party/lakesnes", "third_party/zip", "third_party/libwebp", "third_party/rcheevos/include", "third_party/rcheevos/src", sdl + "/include/SDL2"]
base = [a.zig, "cc", *flags, "-std=gnu11", a.O, "-g1", "-ffile-prefix-map=" + R + "=.", "-fno-sanitize=undefined", "-ffunction-sections", "-fdata-sections", "-D_GNU_SOURCE", "-D_REENTRANT", "-DRC_DISABLE_LUA", "-DSNESDUAL_RA"]
if "-test" in version or "-dev" in version:
    base.append("-DSNESDUAL_RECORDER") # src/record.h: never in a release
base += ['-DSNESDUAL_VERSION="%s"' % version] + ["-I" + i for i in inc]
warn = ["-Wall", "-Wextra", "-Wno-unused-parameter", "-Wno-missing-field-initializers", "-Wno-sign-compare", "-Wno-format-truncation", "-Wno-unknown-warning-option"]
stamp = hashlib.sha1(" ".join(base + warn).encode()).hexdigest()

def deps_new(obj, dep):
    if not os.path.exists(obj) or not os.path.exists(dep) or not os.path.exists(obj + ".s") or open(obj + ".s").read() != stamp:
        return True
    t = os.path.getmtime(obj)
    text = open(dep, encoding="utf-8", errors="replace").read().replace("\\\n", " ").replace("\\\r\n", " ")
    for d in text.split(": ", 1)[1].split():
        if not os.path.exists(d) or os.path.getmtime(d) > t:
            return True
    return False

def cc(f):
    f = f.replace("\\", "/")
    obj = out + "/" + f.replace("/", "_")[:-2] + ".o"
    if not deps_new(obj, obj + ".d"):
        return obj, 0, ""
    w = warn if not f.startswith("third_party") else ["-w"]
    r = subprocess.run(base + w + ["-MMD", "-MF", obj + ".d", "-c", f, "-o", obj], capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode == 0:
        open(obj + ".s", "w").write(stamp)
    return obj, r.returncode, r.stderr

objs, bad = [], 0
with cf.ThreadPoolExecutor(max(2, (os.cpu_count() or 4))) as ex:
    for obj, rc, err in ex.map(cc, own + libs):
        objs.append(obj)
        bad += rc != 0
        if err.strip():
            print(err.strip())
if bad:
    sys.exit("%d file(s) failed" % bad)
app = out + "/snes-dual"
link = [a.zig, "cc", *flags, "-o", app, *objs, "-L" + sdl + "/lib", "-lSDL2", "-lpthread", "-lm", "-ldl", "-Wl,--gc-sections"]
if a.target == "arm":
    link.append("-s")
r = subprocess.run(link, capture_output=True, text=True)
print(r.stderr.strip())
if r.returncode:
    sys.exit("link failed")
print("built", app, version)
