#!/usr/bin/env python3
"""The lists of supported games, made from games/<id>/game.json and profile.c: tools/gamelists.py [--check]

games/games.c, the table in README.md and the one in SUPPORTED-GAMES.md. The title and the CRC32s are the profile's.
game.json: order (in README.md and games.c), version, second (what its second screen shows) and short (the same in a few
words, for README.md), checked (where it was tried) and checked_short (for README.md, if it says more), notes.
--check writes nothing and fails if one of them isn't up to date."""
import glob, json, os, re, sys

os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
games, bad = [], []
for p in sorted(glob.glob("games/*/profile.c")):
    i = os.path.basename(os.path.dirname(p))
    src = re.sub(r"/\*.*?\*/", "", open(p, encoding="utf-8").read(), flags=re.S)
    try:
        g = json.load(open(f"games/{i}/game.json", encoding="utf-8"))
        missing = {"order", "version", "second", "short", "checked", "notes"} - set(g)
        if missing:
            bad.append(f"games/{i}/game.json: no " + ", ".join(sorted(missing)))
            continue
    except (OSError, ValueError) as e:
        bad.append(f"games/{i}/game.json: {e}")
        continue
    g["id"] = i
    if not re.search(r"\bgame_%s = \{" % i, src) or f'.id = "{i}"' not in src:
        bad.append(f"games/{i}/profile.c: its name and .id must be {i}")
    g["title"] = re.search(r'\.title = "((?:[^"\\]|\\.)*)"', src)[1].replace('\\"', '"')
    g["crc"] = re.findall(r"0x([0-9A-Fa-f]+)", re.search(r"\.crc32 = \{(.*?)\}", src, re.S)[1])
    games.append(g)
if bad:
    sys.exit("\n".join(bad))
games.sort(key=lambda g: (g["order"], g["id"]))

changed = []


def put(path, text):
    was = open(path, encoding="utf-8").read()
    if was != text:
        changed.append(path)
        if "--check" not in sys.argv:
            open(path, "w", encoding="utf-8", newline="\n").write(text)


def table(path, head, rows):
    """the table that starts with this line, with these rows"""
    lines = open(path, encoding="utf-8").read().split("\n")
    i = lines.index(head) + 2
    j = i
    while lines[j].startswith("|"):
        j += 1
    put(path, "\n".join(lines[:i] + ["| " + " | ".join(r) + " |" for r in rows] + lines[j:]))


src = open("games/games.c", encoding="utf-8").read()
src = re.sub(r"(?:extern const Profile game_\w+;\n)+", lambda m: "".join(f"extern const Profile game_{g['id']};\n" for g in games), src)
src = re.sub(r"(?:\t&game_\w+,\n)+", lambda m: "".join(f"\t&game_{g['id']},\n" for g in games), src)
put("games/games.c", src)
table("README.md", "| Game | Second screen | Checked |", [[g["title"], g["short"], g.get("checked_short", g["checked"])] for g in games])
name = lambda g: re.sub(r"^the ", "", g["title"].lower())
table("SUPPORTED-GAMES.md", "| Game | Version and CRC32 | Second screen | Checked | Notes |",
      [[f"[{g['title']}](games/{g['id']}/README.md)", g["version"] + "<br>" + ", ".join(f"`{c}`" for c in g["crc"]), g["second"], g["checked"], g["notes"]]
       for g in sorted(games, key=name)])
print(f"{len(games)} games: " + (("not up to date: " if "--check" in sys.argv else "written: ") + ", ".join(changed) if changed else "the lists are up to date"))
sys.exit("--check" in sys.argv and bool(changed))
