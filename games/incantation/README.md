# Incantation

| | |
|---|---|
| Module | `incantation` ([profile.c](profile.c)) |
| ROM | USA, LoROM, 512 KB, no SRAM |
| CRC32 | `D0FF7E9F` |
| SHA-1 | `6AD0B48E12CEDDBFA00D4DFC8635B9EB4D692A66` |
| Address sources | Found with the harness (RAM dumps compared between screens, pokes watched on the screen) |

## Rules: what the second screen shows

- **INC-1** In a stage: the whole HUD (lives, energy, a boss's power, feathers, coins, potions), over the game's logo.
- **INC-2** It is taken off the game screen. "Stage 1, get ready" stays there.
- **INC-3** Paused, dying and starting again: the HUD stays.
- **INC-4** Title and "Press Start to continue": the game's logo, two seconds after the HUD has gone.
- **INC-5** Behind the HUD and the logo: the stage where it starts, without anyone in it (BG1 and BG2; coins and
  feathers are on BG1), darkened and still.
- The game has no map and no inventory screen, so there is nothing for a silent copy to open.

## Memory (WRAM, checked with the harness)

| Address | What it is | Values seen |
|---|---|---|
| `$7E0000` (24-bit) | The stage's data | `8BBD19` in stage 1, `000000` on the title |
| `$7E0052` | In a stage | `01` from a stage's loading on, paused and dying too; `00` title, continue |
| `$7E0056` | Layers shown | `13` in a stage |
| `$7E0702` / `$7E0703` | Leaving to the title / the game's own free-flight test mode | used to look around |
| `$7E070A` | `1` starts the stage again | |
| `$7E0846` | Lives, one more than the HUD shows | `03` at the start |
| `$7E0CAA` | A boss's power bar | `1` shows it |
| `$7E0E69` | Feathers | the gate before the first boss takes 3 |

## Findings

- The HUD is all there is on BG3: lines 4-18, to line 27 with a boss's power bar. Feathers join it in the middle.
- Stage 1 was played to its boss with the harness (energy lost, feathers, coins, the gate, the boss).

## Tests

`python tools/check.py ROMDIR incantation` (`new_game.txt`: from power-on to stage 1; `second_screen.txt`: walking,
paused, with a boss's bar, starting again).

## To do

- **Only stage 1 has been seen.** To check: whether a later stage uses BG3 for something else at the top.
