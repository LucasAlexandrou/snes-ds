# Super Star Wars

| | |
|---|---|
| Module | `super_star_wars` ([profile.c](profile.c)) |
| ROM | USA, LoROM, 1 MB, no SRAM |
| CRC32 | `ACBCAE7C` |
| SHA-1 | `DBFF9BBB155F09376C4C7FE3D68E77C4A444AE3C` |
| Address sources | Found with the harness (RAM and sprite dumps compared between screens, pokes watched on the screen) |

## Rules: what the second screen shows

- **SSW-1** In a stage: the whole HUD (character, lives, health, score, time, weapon), over the game's logo.
- **SSW-2** It is taken off the game screen. The stage's title card and the enemies that fly behind the HUD stay there.
- **SSW-3** Paused: the HUD stays. Dying, while the stage starts again: the last whole HUD stays, without fading.
- **SSW-4** Title, opening and game over: the game's logo, five seconds after the HUD has gone.
- **SSW-5** Behind the HUD and the logo: the stage where it starts, without anyone in it (BG1 and BG2), darkened and
  still, taken again after each black screen.
- The game has no map and no inventory screen, so there is nothing for a silent copy to open.

## Memory (WRAM, checked with the harness)

| Address | What it is | Values seen |
|---|---|---|
| `$7E00BB` | How deep the parts of a frame are nested | `03` in a stage from its title card on, `02` on busy frames, rarely `00`, `01` or `FF` for one; `00` title, opening, game over |
| `$7E038D` | In a stage | `01` from its loading to the game over; `00` title, opening |
| `$7E08C0` | Where the stage starts again | `01` further on in the Dune Sea |

## Findings

- The HUD is on BG3, lines 7-30, with the character's face in the first sprite (palette 7, priority 3). The title card
  is on BG3 as well, from line 32.
- Between lives the HUD fades to black by its palette, so only a HUD with enough bright pixels is taken (`hudBright`).

- `$7E00BB` drops on busy frames, so the rule tests only its second bit, and the HUD is kept off the game screen for 6
  frames after it stops matching (`hudHold`). Testing for `03` alone let the HUD jump back about 12 times a minute.

## Tests

`python tools/check.py ROMDIR super_star_wars` (`new_game.txt`: from power-on through the opening to the Dune Sea;
`second_screen.txt`: walking, paused, dying, starting again, game over; `steady.txt`: busy play, the HUD must
never be back on the game screen).

## To do

- **Only the first stage, the Dune Sea, has been seen.** To check: the other characters, the stages in the landspeeder
  and the X-wing, whose HUD may be another one, and the bosses.
