# Secret of Evermore

| | |
|---|---|
| Module | `secret_of_evermore` ([profile.c](profile.c)) |
| ROM | USA, HiROM, 3 MB, 8 KB SRAM |
| CRC32 | `A5C0045E` |
| SHA-1 | `79E7738630FFF5699217EF58ECC421BC8FCBCD89` |
| Address sources | Found with the harness (RAM dumps compared between screens, pokes watched on the screen) |

## Rules: what the second screen shows

- **SOE-1** In play: the game's own "Player Status" page (health, level, experience, money, weapon, attack, defence) of
  the one being played, taken about once a second from the silent copy.
- **SOE-2** Switching to the dog (Select) switches the page.
- **SOE-3** The ring of icons in the game stays as the player left it: only the silent copy's cursor is moved.
- **SOE-4** While someone talks, in scenes and in the game's own menus: the last page stays.
- **SOE-6** No picture of a scene, and once a page has been shown it stays up while playing.
- **SOE-5** Title and name entry: the game's title.
- The health bars stay on the game screen: an attack's charge is read there while fighting.

## Memory (WRAM, checked with the harness)

| Address | What it is | Values seen |
|---|---|---|
| `$7E0377` | Screen | `00` play, `02` the ring, `01` between, `03` a whole-screen page (the name entry and some scenes too) |
| `$7E0812` / `$7E0836` | The boy's / the dog's place on the ring, kept | `00` Player Status |
| `$7E0343`, `$7E0347`, `$7E0349`, `$7E0435` | The menu's tables, filled once from the name entry on | `00` on the title |
| `$7E4EB3` | The boy's health | |

## Findings

- Y opens the ring 25 frames later; B before that is lost.
- Each of the two has a ring cursor of their own, so both are set in the silent copy (`poke`).

- `$7E0377` is `03` in the opening's scenes too, and their pictures hold still while someone talks: a capture counts
  only if its labels "HP:", "Level:", "Exp:", "Needed:" are where they belong (`sign` in the profile).
- `$7E08FA`, `$7E092E`, `$7E0934`, `$7E0936`, once taken for the title, are part of a table that changes as characters
  move: all four are 0 now and then while playing, which made the page go away and come back.

## Tests

`python tools/check.py ROMDIR secret_of_evermore` (`new_game.txt`: from power-on through the opening to the first room;
`second_screen.txt`: the first fight, the forest, the boy, the dog, the ring left on another icon; `steady.txt`:
running about, the page must stay; `opening.txt`: the opening with no button pressed, no scene may be shown).

## To do

- Only the opening and the first forest have been seen: towns, the other worlds, the map from the sky.
- Coming back to the title after losing or a reset: whether the page goes away.
- A second page (weapons, alchemy, items) to choose from.
