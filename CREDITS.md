# Credits and licenses

SNES DS as a whole is under the GNU General Public License, version 3 ([LICENSE](LICENSE)). It is made of these parts.
Each source file in `src/`, `games/` and `tools/harness.c` says at its top where it came from and that it was changed.

## Code this project is built on

| Part | By | License | Where |
|---|---|---|---|
| [GBA DS](https://github.com/kyannon/gba-ds) | kyannon and contributors | GPL-3.0 | Most of `src/`: settings, game list, pause menu, input, RetroAchievements, BananaOS support, translations, and the way games' logos are made from their title screens (`logo.*`). Save states with pictures and the bug report follow ideas from its version 2.0. Changed since December 2026 |
| [SNES-DS](https://github.com/lunasvalle02-design/SNES-DS) | lunasvalle02-design | GPL-3.0 or later | `src/core.*`, `mapcap.*`, `screen2.*`, `profiles.*`, `romfile.*`, `fileutil.*`, five of the games in `games/`, `tools/harness.c`, the changes to LakeSnes. Changed since December 2026 |
| [LakeSnes](https://github.com/angelo-wf/LakeSnes) | © 2021-2023 angelo_wf and contributors | MIT | `third_party/lakesnes`, changed: [PATCHES.md](third_party/lakesnes/PATCHES.md) |
| [ares](https://github.com/ares-emulator/ares) | © 2004-2025 ares team, Near et al | ISC | `third_party/lakesnes/gsu.c` (Super FX) is modelled on it: [license](third_party/ares/LICENSE) |

## Libraries included

| Part | By | License | Where |
|---|---|---|---|
| [rcheevos](https://github.com/RetroAchievements/rcheevos) 12.5.0 | RetroAchievements.org | MIT; its `md5.c` © Aladdin Enterprises (zlib-style) | `third_party/rcheevos` |
| [libwebp](https://github.com/webmproject/libwebp) 1.6.0 | © Google | BSD, 3-clause | `third_party/libwebp` |
| [zip](https://github.com/kuba--/zip) and miniz 1.15 | Kuba Podgórski and others; Rich Geldreich | Unlicense | `third_party/zip` |
| [stb_image, stb_image_write, stb_truetype](https://github.com/nothings/stb) | Sean Barrett and contributors | Public domain or MIT | `src/stb_*.h` |

## Fonts included

All under the SIL Open Font License 1.1; the texts are beside the fonts in `assets/fonts`.

| Font | By |
|---|---|
| [Barlow Semi Condensed](https://github.com/jpt/barlow) | © 2017 The Barlow Project Authors |
| [Jost](https://github.com/indestructible-type/Jost) | © 2020 The Jost Project Authors |
| [Noto Sans JP, KR, SC, TC](https://github.com/notofonts/noto-cjk), cut down to the characters used | © Adobe (Reserved Font Name "Source") |

## Used, but not included

- [SDL 2](https://www.libsdl.org) (zlib license): the device's own copy is used. The same goes for libcurl.
- RetroAchievements' badges and texts are loaded from its server while playing.
- Games: none are included.

## Ideas and data

- [Sharp-Shimmerless](https://github.com/Woohyun-Kang/Sharp-Shimmerless-Shader) by Woohyun Kang (CC0): the method of
  the Sharp shaders in `src/shade.c`.
- [snesrev/zelda3](https://github.com/snesrev/zelda3): where A Link to the Past keeps its data. No code from it is used.
- The SNES community's memory maps, for Super Metroid and Super Mario World.
- [ROCKNIX](https://github.com/ROCKNIX/distribution): two of the button mappings in `dist/gamecontrollerdb.txt`.
- [BananaOS](https://github.com/JorreFog/BananaLinux) by JorreFog and contributors: the system this runs on. The scripts
  in `dist/` work with it; nothing of BananaOS is included.

## AI

The code that is new or changed here, the documentation, the translations and the tests were made with Claude,
Anthropic's AI, directed by LucasAlexandrou. See [AI disclosure](README.md#ai-disclosure).

## Names

Nintendo, Super Nintendo, the games' names and their graphics belong to their owners. This project has no connection to
them, nor to Anbernic, BananaOS or RetroAchievements.
