# Skyblazer

| | |
|---|---|
| Module | `skyblazer` ([profile.c](profile.c)) |
| ROM | TO DO: region, 1024 KB |
| CRC32 | `F13B00B0` |
| SHA-1 | `8426A16F7D8656C8D2CE4AC3151EC96B433F938D` |
| Address sources | Found with `tools/newgame.py` (memory compared between play and the title and menus). TO DO: check each |

## Rules: what the second screen shows

- **1** In play: the HUD, over the game's logo. TO DO
- **2** Title and menus: the game's logo

## Memory (WRAM)

| Address | What it is | Values seen |
|---|---|---|
| `$7E000C` | In play (TO DO: what it is) | `90` in play |
| `$7E0019` | In play (TO DO: what it is) | `90` in play |

## Tests

`python tools/check.py ROMDIR skyblazer` (`new_game.txt`: from power-on to play; `second_screen.txt`: moving, paused; `logo.txt`).

## To do

- Everything marked TO DO, and every place past the first minute of play.
