# Cybernator

| | |
|---|---|
| Module | `cybernator` ([profile.c](profile.c)) |
| ROM | USA, LoROM, 1 MB, no SRAM (passwords) |
| CRC32 | `4DFA05B3` |
| SHA-1 | `F629DEEA9D7CF6903BA8A4B81DA96624C0B056AB` |
| Address sources | Found with the harness (RAM dumps compared between screens, the tilemap copy) |

## Rules: what the second screen shows

- **CYB-1** In a stage: the HUD (score, armor, weapon) at the top, and under it the stage's map from the pause screen,
  twice its size, with the marker of where you are. The game isn't paused for it.
- **CYB-2** The HUD is taken off the game screen; notices ("GOOD LUCK") and radio messages stay there.
- **CYB-3** The marker is shown steadily: it blinks on the pause screen.
- **CYB-4** Where the game can't pause (a stage's opening, some messages) the last map stays.
- **CYB-5** Title, briefings, the ship's scenes: the game's title, two seconds after the HUD has gone.
- **CYB-6** The player pauses: the pause map comes up on the game screen as always; the second screen stays as it is.

## Memory (WRAM, checked with the harness)

| Address | What it is | Values seen |
|---|---|---|
| `$7E01FC` | Paused | `01` paused, `00` not |
| `$7E8000`- | BG3's tilemap before it goes to video memory, 64 bytes a row | |
| `$7E8294` | Its row 10, column 10: the S of SCORE | `1D 20` in a stage, also in the last scene before the HUD shows |
| `$7E8378` / `$7E8538` | The pause window's top left / bottom left corner | `6C 20` / `6E 20` with the window up |

## Findings

- The HUD is BG3, lines 5-22; the pause map's window BG3, x 155-244, lines 34-91; the marker is the only sprite with
  tile `$06A`, 4 frames on and 4 off. The window's frame comes up at once, the map in it 22 frames after the press.
- The HUD's tiles are written some time before it slides in, so it counts as up once it's drawn (`hudMin`).
- "L1" beside the weapon is the weapon's level.

## Tests

`python tools/check.py ROMDIR cybernator` (`new_game.txt`: from power-on to the first stage; `second_screen.txt`: the
map, the HUD, paused).

## To do

- **Only the first stage has been seen.** The others weren't reached; the profile looks at the HUD and the pause
  window, not at a stage number, so they should behave the same. To check: every stage's map, the ones in space, bosses.
- Other versions (Japan's and Europe's *Assault Suits Valken*): their CRC32s and addresses.
