# Metal Warriors

| | |
|---|---|
| Module | `metal_warriors` ([profile.c](profile.c)) |
| ROM | USA, LoROM, 2 MB, no SRAM |
| CRC32 | `F2AB92D4` |
| SHA-1 | `BCF0A4D5370547C9D6E5317210E12BDEA3994F15` |
| Address sources | Found with the harness (RAM dumps compared between screens, pokes watched on the screen) |

## Rules: what the second screen shows

- **MW-1** In a mission: the pause's own map window (the ground around, your marker, the arrows), taken about once a
  second from the silent copy, without pausing the game.
- **MW-2** Only the window: not the darkened mission behind it, nor its robots.
- **MW-3** Paused, or during a radio message (the game won't pause then): the last map stays.
- **MW-4** Title, menus and between missions: the game's title.
- The game has no HUD: nothing is taken off its screen.

## Memory (WRAM, checked with the harness)

| Address | What it is | Values seen |
|---|---|---|
| `$7E0036` | In a mission (part of a pointer) | `7E`, paused too; `00` elsewhere |
| `$7E002A` | The pause map is up | `01` |
| `$7E0D58` / `$7E0D5A` | While it is up: how far its layer has scrolled | `00`-`0F` / `00`-`07` |
| `$7E1FB3` | `1` completes the mission | used to go through the missions |

## Findings

- A capture counts only if the label "MAP" is where it belongs (`sign` in the profile).
- The window is on BG3 and scrolls with the mission: its left edge is at 101 minus `$0D58`, its top at 32 minus
  `$0D5A`. The cut follows it (`cutLessX`, `cutLessY`).
- The marker's tile number changes with what is loaded, but it and the arrows are always the sprites of palette 6 at
  priority 3 (`spriteMask`, `spriteAttr`).
- In mission 5 BG3 has mountains until the window is drawn, some frames after `$002A` says it is up: the capture waits.

## Tests

`python tools/check.py ROMDIR metal_warriors` (`new_game.txt`: from power-on to mission 1; `second_screen.txt`: two
places in mission 1, paused, then the start of missions 2 to 7).

## To do

- Missions 8 and 9, Continue and the ending; on foot, out of the robot.
- Head to Head has not been looked at.
