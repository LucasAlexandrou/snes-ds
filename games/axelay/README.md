# Axelay

| | |
|---|---|
| Module | `axelay` ([profile.c](profile.c)) |
| ROM | USA, 1024 KB |
| CRC32 | `F812B533` |
| SHA-1 | `5EF7D869547A47CFB73402151330140A83FFED45` |
| Address sources | Found with `tools/newgame.py` and the harness (video memory and RAM compared between screens, bytes frozen and the result watched) |

## Rules: what the second screen shows

- **AX-1** In a stage: the HUD (score, high score, lives, the three weapons and which is chosen), at its normal size. It is
  taken off the game screen; the stars, the water and the fire on the same background stay there.
- **AX-2** Behind it: the stage where it starts, without anyone in it, darkened and still. Space is too dark for one at first.
- **AX-3** Title, WEAPON SELECT, game over and continue: the game's logo. WEAPON SELECT stays on the game's screen, as that's
  where the choice is made.
- The game has no map and no other screen that opens in a stage.

## Memory

| Address | What it is | Values seen |
|---|---|---|
| Video memory, word `$5800` | The HUD's own tilemap (BG3): `1P` is `2002 201A` at `$5821`, `HI` `2012 2013` at `$582B` | every stage |
| Video memory, word `$3800` | The same at the second stage's boss | |
| `$7E0E08` | Stage, read on the way to WEAPON SELECT | `00`-`05` |
| `$7E005E` | Lives | |
| `$7E032E`-`$7E0343` | The weapons there are to choose from (by what changes between stages) | |

## Findings

- BG3 is drawn from the HUD's tilemap at the top and from another below it. So the split keeps to that tilemap (`.mapOf`).
- While the last boss throws fire, the game moves BG3 to the sub screen (see-through): the split takes it from there.
- The logo is two parts: the letters are sprites, their frame is on BG1.
- Opening a stage by its number without the weapons of the ones before makes the game stop at the third stage's boss (an
  unknown kind of shot, `BRK` at `$0206B9`). A real game should never get there like that: with the weapons
  there it goes on.

## Tests

`python tools/check.py ROMDIR axelay` (`new_game.txt`: from power-on over WEAPON SELECT to the first stage; `second_screen.txt`:
shooting, paused, until the game is over; `stages.txt`: the other five stages; `logo.txt`).

Seen: all six stages from start to end with their bosses, 36,000 frames twice in each, up to the last boss. On
a real RG DS: the first stage up to its boss, game over and continuing.

## To do

- The ending.
