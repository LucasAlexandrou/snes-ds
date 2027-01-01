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
- **SSW-3** Paused: the HUD stays. Dying, while the stage starts again, and from one stage to the next (the bonuses, the
  scene, loading): the last whole HUD stays, without fading.
- **SSW-4** Title, opening and game over: the game's logo, five seconds after the HUD has gone.
- **SSW-5** Behind the HUD and the logo: the stage where it starts, without anyone in it (BG1 and BG2), darkened and
  still, taken again after each black screen.
- The game has no map and no inventory screen, so there is nothing for a silent copy to open.

## Memory (WRAM, checked with the harness)

| Address | What it is | Values seen |
|---|---|---|
| `$7E00BB` | How deep the parts of a frame are nested: **no use as a rule** | `03` or `02` in the Dune Sea; anything from `EA` to `FF` in the landspeeder's stage, as it drifts |
| `$7E038D` | In a stage | `01` from its loading to the game over; `00` title, opening |
| `$7E086E` | Jawas left in the landspeeder's stage | `0C` at its start; `00`: "Head towards Sandcrawler" |
| `$7E08C0` | Where the stage starts again | `01` further on in the Dune Sea |

## Findings

- The HUD is on BG3, lines 7-30, with the character's face in the first sprite (palette 7, priority 3). The title card
  is on BG3 as well, from line 32.
- Between lives the HUD fades to black by its palette, so only a HUD with enough bright pixels is taken (`hudBright`).

- The HUD is known by its word "SCORE:" in BG3's tilemap (profiles.h, `TileSign`), not by a byte. The landspeeder's stage
  has its tilemap at word `$4800`, not `$1000`, and its letters `$6C` tiles further on, but the same font, so how far each
  letter is from the S is the same.
- Up to 0.3.0-test2 the rule was `$7E00BB`'s second bit. In the landspeeder's stage that left the HUD on the game screen
  in 2146 of a session's 6634 frames, once for 11 seconds, after which the second screen had lost it too.
- "STAGE CLEAR" is on BG3 from line 24: with no HUD there, all of it stays on the game screen now.

## Tests

`python tools/check.py ROMDIR super_star_wars` (`new_game.txt`: from power-on through the opening to the Dune Sea;
`second_screen.txt`: walking, paused, dying, starting again, game over; `steady.txt`: busy play, the HUD must
never be back on the game screen).

## To do

- Seen: the Dune Sea, the landspeeder, outside the Sandcrawler. To check: the other characters, the X-wing's stages and the
  later bosses. A HUD without the word "SCORE:" would stay on the game screen, whole.
