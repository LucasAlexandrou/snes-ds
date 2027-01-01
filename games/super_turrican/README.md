# Super Turrican

| | |
|---|---|
| Module | `super_turrican` ([profile.c](profile.c)) |
| ROM | USA, LoROM, 512 KB, no SRAM |
| CRC32 | `3A7E8215` |
| SHA-1 | `9B06E78849F68B78E1E9581E04A6BE2892543C0B` |
| Address sources | Found with the harness (RAM and sprite dumps compared between screens, pokes watched on the screen) |

## Rules: what the second screen shows

- **ST-1** In a stage: the whole HUD where the game has it (score, time, energy and special weapon at the top, lives and
  power lines at the bottom), over the game's logo.
- **ST-2** It is taken off the game screen; every other sprite stays there, whole.
- **ST-3** Paused: the HUD stays. Title, continue and game over: the game's logo, two seconds later.
- **ST-4** Behind the HUD and the logo: the stage where it starts, without anyone in it (everything but sprites),
  darkened and still. Seen in all 13 stages.
- The game has no map and no inventory screen, so there is nothing for a silent copy to open.

## Memory (WRAM, checked with the harness)

| Address | What it is | Values seen |
|---|---|---|
| `$7E431C`-`$7E431F` | The HUD's first sprite in the game's list | `04 02 C6 32` once a stage has started |
| `$7E049E` | Stage | `01`-`0D`, read when a stage loads |

## Findings

- The HUD is made of sprites, always the first 20, of palette 1 at priority 3. Shots have the same palette and priority
  but come later in the list.

## Tests

`python tools/check.py ROMDIR super_turrican` (`new_game.txt`: from power-on to stage 1-1; `second_screen.txt`: playing,
paused, dying, continue, game over, then the start of every other stage).

## To do

- The bosses and the ending.
