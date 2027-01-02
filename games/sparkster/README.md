# Sparkster

| | |
|---|---|
| Module | `sparkster` ([profile.c](profile.c)) |
| ROM | USA, 1024 KB |
| CRC32 | `40D11C94` |
| SHA-1 | `0AC5326401903212C6565A7A982F60A56017C1EF` |
| Address sources | Found with `tools/newgame.py` and the harness (video memory and RAM compared between screens, bytes frozen and the result watched) |

## Rules: what the second screen shows

- **SP-1** In a level: the HUD (score, lives, gems, rocket power, hearts), at its normal size, taken off the game screen.
- **SP-2** Behind it: the place where it starts, without anyone in it, darkened and still; the next one after a black screen.
- **SP-3** Title, story and continue: the game's logo.
- The game has no map and no other screen that opens in a level.

## Memory

| Address | What it is | Values seen |
|---|---|---|
| Video memory, word `$5800` | The HUD's own tilemap (BG3). Row 1 holds `SCORE` (from `$5821`) and `REST` (from `$5828`) | every level |
| `$7E0088` | Place in the game | `00`-`17`; the levels start at `00 03 05 08 0A 0D 11 14 17` |
| `$7E0168` | Lives | |
| `$7E0691` | Energy | `0E` full |
| `$7E1C00`-`$7E1C17` | The password room's twelve boxes, a word each, from the top left | `0` nothing, `1` apple, `2` banana, `3` crystal |

## Findings

- After a death the screen comes back a few lines late, so for one frame half of the HUD is there: `.hudWhole`.
- Places opened by `$7E0088` alone have the wrong sprites where there's something to ride. Entered by password they're right.
- The password room is played like a level, with the HUD up, so it's on the second screen there too.

## Tests

`python tools/check.py ROMDIR sparkster` (`new_game.txt`: from power-on to the first level; `second_screen.txt`: moving, paused,
random play; `stages.txt`: 14 more places; `logo.txt`).

Seen: all nine levels from their real start (by password), 24,000 frames of random play in each: on foot, riding, flying
upwards, several bosses. On a real RG DS: the first level and a part of the second.

## To do

- The fight between the two robots and the ending.
