# Skyblazer

| | |
|---|---|
| Module | `skyblazer` ([profile.c](profile.c)) |
| ROM | USA, 1024 KB |
| CRC32 | `F13B00B0` |
| SHA-1 | `8426A16F7D8656C8D2CE4AC3151EC96B433F938D` |
| Address sources | Found with `tools/newgame.py` and the harness (video memory and RAM compared between screens, bytes frozen and the result watched) |

## Rules: what the second screen shows

- **SB-1** In a stage: the HUD (energy, magic and the chosen spell, lives, gems), at its normal size. It is taken off the
  game screen; the rain, the waves and the texts that share its background stay there.
- **SB-2** When a wave washes over the ship, the game draws no HUD for up to a second: the last one stays.
- **SB-3** Behind it: the stage where it starts, without anyone in it, darkened and still.
- **SB-4** Title, password, story and world map: the game's logo. The world map is only up between stages, when it is what you
  play with, and no button opens it in a stage.

## Memory

| Address | What it is | Values seen |
|---|---|---|
| Video memory, word `$7800` | The HUD's own tilemap (BG3). Row 2 holds the energy's picture: `$7840` on: `2001 203A 2430 2431` | the same in every stage |
| `$7E1F02` | Stage, read when one loads | `00` the first, `01`-`11`, `12` and on the shrines |
| `$7E1F38` | Place on the world map | |

## Findings

- BG3 is drawn from `$7800` only on the HUD's lines (15 to 30) and from another tilemap elsewhere: rain in the first stage,
  the old man's words, the waves. So the split keeps to that tilemap (`.mapOf`).
- Before a stage appears the HUD is there with the last screen's colours, behind a dark screen: `.hudWhole`.
- The lives say `??` in the first stage. That's the game's own: they don't count there.

## Tests

`python tools/check.py ROMDIR skyblazer` (`new_game.txt`: from power-on to the first stage; `second_screen.txt`: moving, paused,
random play; `stages.txt`: all other stages but 16, and the ship's waves; `logo.txt`).

Seen: the start of all 18 stages and a shrine, and 8,000 frames of random play in each, without the HUD once back on the
game's screen or half drawn. On a real RG DS: the ship with Ashura at its end, the old man's story, the forest and the
start of a third stage.

## To do

- The other bosses and the ending: random play doesn't get to them.
