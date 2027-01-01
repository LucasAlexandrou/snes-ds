# Testing

Everything here runs on a PC without a window, with your own ROMs. `python build.py harness` makes the harness
(`build/snesds-test.exe`, elsewhere `build/harness`); what it can do is at the top of [tools/harness.c](../tools/harness.c).

- `python tools/check.py ROMDIR [ID...]` runs the games' own tests (`games/<id>/tests`).

## Recorded sessions

Test versions (a `VERSION` with `-test` or `-dev`) record every game played, from its start to its end, in
`snes-dual/recordings`, one `.snrec` file each. A release has no recorder in it: `build.py` leaves it out and
`tools/package.py` checks.

What's in one ([src/record.h](../src/record.h) has the format): the version, the ROM's CRC32, the buttons of every
frame, the whole state at the start, after a loaded state, a rewind or a restart, and every five minutes, a checksum of
the game's memory every ten seconds, the settings that matter, battery saves, and what the second screen did. No account,
no folder names, no ROM. The states do hold the game's memory and its battery save.

- Settings > System > Record play switches it off (from the next game on). `SNESDUAL_RECORD=0` or `1` does too, over the setting.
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

Tests and debugging of the recorder itself: `SNESDUAL_RECORD_SLOW` (a card this slow, KB a second),
`SNESDUAL_RECORD_MAX_KB` (the folder) and `SNESDUAL_RECORD_FREE_MB` (what is left free).
