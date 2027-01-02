# Supported games

These games show something of their own on the second screen. SNES DS recognizes the exact versions listed here by their
CRC32. **Any other version of these games plays on one screen.**

| Game | Version and CRC32 | Second screen | Checked | Notes |
|---|---|---|---|---|
| [Axelay](games/axelay/README.md) | USA<br>`F812B533` | In a stage: score, high score, lives and the three weapons | On a real RG DS: the start of the game. The rest on a PC | The game has no map to show |
| [Cybernator](games/cybernator/README.md) | USA<br>`4DFA05B3` | In a stage: the stage's map with where you are, twice its size, under the score, armor and weapon. The map updates while you play | On a real RG DS | Only the first stage was checked closely. Later stages should work the same way |
| [Illusion of Gaia](games/illusion_of_gaia/README.md) | USA<br>`1C3848C0` | The health bars and DP are always at the top. In dungeons: the radar with you, the enemies and what's left to find. In towns and houses: your items | On a PC only | While someone talks, the last picture stays |
| [Incantation](games/incantation/README.md) | USA<br>`D0FF7E9F` | In a stage: lives, energy, a boss's power, feathers, coins and potions | On a real RG DS | The game has no map to show. Only the first stage was checked closely |
| [The Legend of Zelda: A Link to the Past](games/zelda_alttp/README.md) | USA<br>`777AAC2F` | Outdoors: the whole world map with where you are. In dungeons: the dungeon map. The item menu opens here too, so the game stays in view | On a real RG DS | Hearts and items stay on the game's screen. In houses and caves the last map stays, dimmed |
| [Metal Warriors](games/metal_warriors/README.md) | USA<br>`F2AB92D4` | In a mission: the pause's map with where you are. The map updates while you play | On a real RG DS | During radio messages the last map stays. Missions 8 and 9 and Head to Head weren't checked |
| [Secret of Evermore](games/secret_of_evermore/README.md) | USA<br>`A5C0045E` | The status page of the one you're playing, the boy or the dog: health, level, experience, money, weapon, attack and defense | On a real RG DS | The health bars stay on the game's screen. While someone talks, the last page stays. Only the start of the game was checked closely |
| [Skyblazer](games/skyblazer/README.md) | USA<br>`F13B00B0` | In a stage: energy, magic, lives and gems | On a real RG DS: the start of the game. The rest on a PC | The world map is only up between stages, so it stays on the game's screen |
| [Sparkster](games/sparkster/README.md) | USA<br>`40D11C94` | In a level: score, lives, gems, rocket power and hearts | On a real RG DS: the start of the game. The rest on a PC | The game has no map to show |
| [Super Castlevania IV](games/super_castlevania_iv/README.md) | USA, v1.0<br>`B64FFB12` | In a stage: score, health, hearts, time, lives and subweapon | On a real RG DS | The game has no map to show |
| [Super Mario World](games/super_mario_world/README.md) | USA, v1.0<br>`B19ED489` | The world map, showing where you entered the level, under the lives, time, coins and score | Not tested here | Support comes from SNES-DS. The item in reserve stays on the game's screen |
| [Super Mario World 2: Yoshi's Island](games/super_mario_world_2_yoshis_island/README.md) | USA, Rev 1 (v1.1)<br>`CF98DDAA` | In a level: the pause screen, kept up to date, with stars, red coins, flowers, points, lives, coins and items | Not tested here | Support comes from SNES-DS. Uses the Super FX 2 chip, is heavy to emulate and may slow down |
| [Super Metroid](games/super_metroid/README.md) | Japan and USA (the same game), v1.0<br>`D63ED5F8` | The map of the area you're in, under the energy, ammo and minimap | On a PC only | Where the game can't be paused, such as in elevators, the last map stays, dimmed |
| [Super Star Wars](games/super_star_wars/README.md) | USA<br>`ACBCAE7C` | In a stage: the character, lives, health, score, time and weapon | On a real RG DS | The game has no map to show. The first two stages were checked closely. Later ones, such as the X-wing's, may differ |
| [Super Turrican](games/super_turrican/README.md) | USA<br>`3A7E8215` | In a stage: score, time, energy, special weapon, lives and power lines | On a real RG DS | The game has no map to show |

While the second screen has nothing else to show, or only the HUD, it shows the game's logo, taken from your own copy's
title screen. Super Mario World and Yoshi's Island show their name instead: their logos haven't been added yet. Your own
picture, `logos/<CRC32>.png` in SNES DS's folder, comes first.

Each game's own page (the links in the table) has its SHA-1 and the technical details. A `.sfc`, `.smc` or `.zip` works.
An extra 512-byte header at the start of the file, which some copies have, makes no difference.

## Other games

All your other SNES games are in the list too, and play on one screen, with everything else SNES DS offers: save states,
rewind, shaders and settings. To see only the games in the table, set **Settings > Games > Games shown** to
**With a second screen**.

**Other regions, translations and patched games** count as other games, even when the original is in the table: a changed
file has a different CRC32. Patch the file before you copy it to the device, as SNES DS doesn't apply patches itself.
Most play fine, on one screen.

**Games with an extra chip in the cartridge** mostly don't work: they may stay on a black screen, or start and then go
wrong. The Super FX is the only chip SNES DS emulates. These aren't:

| Chip | Used by, for example |
|---|---|
| SA-1 | Super Mario RPG, Kirby Super Star, Kirby's Dream Land 3 |
| DSP-1 to DSP-4 | Super Mario Kart, Pilotwings |
| Cx4 | Mega Man X2, Mega Man X3 |
| S-DD1 | Star Ocean, Street Fighter Alpha 2 |
| SPC7110 | Far East of Eden Zero |

The BS-X, the Super Game Boy and the Super Scope aren't supported either.

## Ask for a game

[Open an issue](https://github.com/LucasAlexandrou/snes-ds/issues) with the game's name, its region and version (its CRC32
if you can), and what you'd like to see on the second screen. The best candidates have a map, a status screen or a HUD
that the game itself draws, because SNES DS only shows the game's own graphics.

**Please don't attach games or link to them.** No games are included with SNES DS: use your own copies.
