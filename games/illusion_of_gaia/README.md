# Illusion of Gaia

| | |
|---|---|
| Module | `illusion_of_gaia` ([profile.c](profile.c)) |
| ROM | USA, HiROM, 2 MB, 8 KB SRAM |
| CRC32 | `1C3848C0` |
| SHA-1 | `38DE0C84DD2BC3BDFC0A3D7AB0220C79B70887C3` |
| Address sources | Found with the harness (RAM dumps compared between screens, pokes, the tilemap copy) |

## Rules: what the second screen shows

- **IOG-1** The HUD (the player's and the enemy's health, DP) is at the top of the second screen and not on the game's.
- **IOG-2** Where the game has a radar (dungeons): the radar under it (enemies left, items, force, where Will and the
  enemies are), taken again about every second and when an enemy falls. The game isn't paused for it.
- **IOG-3** Elsewhere (towns, houses): the stone with your items, from the item screen, without its menu.
- **IOG-4** Will is shown steadily on the radar: there he fades between blue and white.
- **IOG-5** While someone talks, neither opens: the last picture stays. Text boxes stay on the game screen.
- **IOG-6** The player opens the radar or the item screen: it comes up on the game screen as always.
- **IOG-7** Title and diaries: the game's title.

## Memory (WRAM, checked with the harness)

| Address | What it is | Values seen |
|---|---|---|
| `$7F0200`- | BG3's tilemap before it goes to video memory, 64 bytes a row | |
| `$7F0248` | Its row 1, column 4: the P of PLAYER | `01 34` with the HUD, `00` on the item screen, title and diaries |
| `$7F03D4` | Row 7, column 10: the radar's frame | `E1 2E` with the radar up |
| `$7F0786` | Row 22, column 3: "Items" on the item screen | `49 20 74 20` |
| `$7E0642` / `$7E0644` | Room to go to (a poke takes you there) / room | `01` South Cape, `0D` Underground Tunnel, `08` the school |
| `$7E0AEE` | Enemies left in the room (decimal digits) | `15` in the Underground Tunnel |
| `$7E0F28` | The radar's blink (`01` half of the time with it up) | |

## Findings

- The HUD is BG3, lines 4-38, over the room; text boxes are BG3 from line 41, the radar BG3, lines 46-213.
- Start opens the radar in about 8 frames where there are enemies to find; in a town it only writes PAUSE.
- Select opens the item screen in about 15 frames; the stone is BG1, the sea behind it BG2, the items sprites.
- The game hung at "Start Journey" until the sound ports were fixed (`third_party/lakesnes/PATCHES.md`).

## Tests

`python tools/check.py ROMDIR illusion_of_gaia` (`new_game.txt`: from power-on to walking in the school;
`second_screen.txt`: the stone, a conversation, the item screen; `warps.txt`: the Underground Tunnel's radar, a town).

## To do

- Played only to the school; the tunnel, South Cape and a few other rooms by poking the room. To check on the way:
  the world map, bosses, Freedan and Shadow, the Dark Space.
- Other versions (Europe's *Illusion of Time*, Japan's *Gaia Gensōki*): their CRC32s and addresses.
