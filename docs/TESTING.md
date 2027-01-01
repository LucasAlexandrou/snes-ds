# Testing

Everything here runs on a PC without a window, with your own ROMs. `python build.py harness` makes the harness
(`build/snesds-test.exe`, elsewhere `build/harness`); what it can do is at the top of [tools/harness.c](../tools/harness.c).

- `python tools/check.py ROMDIR [ID...]` runs the games' own tests (`games/<id>/tests`), five at once (`-j N`: N).
  - `--changed [REF]`: only the games that what changed since REF (left out: since the last commit) can touch. A change
    to `games/<id>` is that game's; one to the engine is every game's.
  - `--recordings DIR`: the recorded sessions in DIR (`*.snrec`, below) too. Each must play exactly as it did, and its
    second screen must be no worse with the profiles as they are now: the HUD back on the game's screen, back to the
    title, flickering (changed and back within half a second).
- `harness --profiles` checks every profile without a ROM: rules that can't be right, a rule that rests on a single byte
  of memory, a map or menu without a picture sign. What a profile says isn't verified (`noSign`, `thinRule`) is listed.
  `check.py` and the release build (`tools/ci.sh`, with `tools/test_rules.c`) run the same check.

A picture sign (`.sign` in a profile) is a part of a map that's always the same, such as a label. A capture without it
is some other screen and isn't shown. `map NAME` and then `sign X Y W H` in a harness script print one; take it from as many
places in the game as you can reach, and let a test go to them (`games/zelda_alttp/tests/signs.txt`).

## A new game

`python tools/newgame.py ROM ID` plays a ROM by itself until the player is in control, compares the game's memory there with
its title and menus, and suggests the rule for "in play", the HUD's layer and lines, the logo, the stage's layers, and the
screens that a button opens, with a picture sign. Everything is in `build/newgame/ID`: `report.txt` and the pictures it
decided from. With `--write` it makes `games/ID` (profile, README, `game.json`, tests) and the lists.

It's a draft, from the first minute of play. Look at every picture, play much further, and do what's marked TO DO. If it
can't get to play by itself (a long intro, a name to enter), its `way_*.png` say how far it got: `--way` and `--at`.

What a draft is worth, from Skyblazer, Axelay and Sparkster (version 0.4.0), two to three minutes each:

- Right each time: the HUD's background and lines, the stage's layers, that START only pauses, and the logo (but for Axelay's,
  whose frame is on a second layer: look at it beside the title screen).
- Wrong each time at first: the rule. Bytes of memory that are the same all through a minute of play are mostly chance. Now it
  takes tiles of the HUD itself, in the tilemap that the game draws it from, and keeps the split to that tilemap. Redone from
  nothing, it found the same as by hand for all three. Look out for a number or a weapon among the tiles it picked, such as
  Axelay's high score.
- Never there: the rest of the game. That is most of the work, and goes like this:
  1. Find the byte that says which stage to load: compare `dumpram` of two stages for bytes that went up by one or so, and
     `freeze` each on the title while starting a game. Passwords do it too.
  2. From every stage, with the lives or energy frozen, `trial NAME 20`, `random SEED 24000` and `trialend`, and look at every
     picture. That is what found a boss with its HUD elsewhere, and a HUD half drawn for one frame after a black screen
     (`.hudWhole`).

`games/ID/game.json` is the one place for what README.md and SUPPORTED-GAMES.md say about a game.
`python tools/gamelists.py` makes both tables and `games/games.c` from these files; the release build checks them.

## Recorded sessions

Test versions (a `VERSION` with `-test` or `-dev`) record every game played, from its start to its end, in
`snes-ds/recordings`, one `.snrec` file each. A release has no recorder in it: `build.py` leaves it out and
`tools/package.py` checks.

What's in one ([src/record.h](../src/record.h) has the format): the version, the ROM's CRC32, the buttons of every
frame, the whole state at the start, after a loaded state, a rewind or a restart, and every five minutes, a checksum of
the game's memory every ten seconds, the settings that matter, battery saves, and what the second screen did. No account,
no folder names, no ROM. The states do hold the game's memory and its battery save.

- Settings > System > Record play switches it off (from the next game on). `SNESDS_RECORD=0` or `1` does too, over the setting.
- A thread of its own writes, so the game never waits for the card. If the card is full, nearly full (100 MB) or too
  slow, the recording ends and the game goes on.
- After a crash or a dead battery the file is good up to about the last 7 seconds.
- The folder is kept under 256 MB: the oldest recordings go as a new one starts.

Playing one again:

    harness --replay info FILE
    harness --replay check ROM FILE [--from F --to F] [--out DIR --shots N --changes] [--max-title N --max-gaps N]
    harness --replay state ROM FILE FRAME OUT.state [--app]

`check` fails if the game went another way than it did then. It lists what the second screen showed and when, when the
HUD was back on the game's screen, and when the second screen was blank or not what it was. With `--delay 50` it takes
maps as the profile asks for them now, each after 50 frames, and not when the recording did: for a changed profile.
`state` writes the game as it was before any frame, for the harness's `load`, or with `--app` for SNES DS's own
`--load-state`.

Tests and debugging of the recorder itself: `SNESDS_RECORD_SLOW` (a card this slow, KB a second),
`SNESDS_RECORD_MAX_KB` (the folder) and `SNESDS_RECORD_FREE_MB` (what is left free).

`--watch FILE A,B..` writes a line per frame: whether the HUD rule holds, how many pixels are lit in the HUD's lines on the
game screen, whether the second screen has a HUD, and the bytes at those addresses. It shows which byte a rule got wrong.

A HUD that is letters on a background is best known by a word of it (`TileSign` in `src/profiles.h`): the harness's
`tiles BG X Y N` prints the numbers to put there.
