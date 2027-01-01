# Axelay

| | |
|---|---|
| Module | `axelay` ([profile.c](profile.c)) |
| ROM | TO DO: region, 1024 KB |
| CRC32 | `F812B533` |
| SHA-1 | `5EF7D869547A47CFB73402151330140A83FFED45` |
| Address sources | Found with `tools/newgame.py` (memory compared between play and the title and menus). TO DO: check each |

## Rules: what the second screen shows

- **1** In play: the HUD, over the game's logo. TO DO
- **2** Title and menus: the game's logo

## Memory (WRAM)

| Address | What it is | Values seen |
|---|---|---|
| `$7E00A9` | In play (TO DO: what it is) | `20` in play |
| `$7E0358` | In play (TO DO: what it is) | `02` in play |

## Tests

`python tools/check.py ROMDIR axelay` (`new_game.txt`: from power-on to play; `second_screen.txt`: moving, paused; `logo.txt`).

## To do

- Everything marked TO DO, and every place past the first minute of play.
