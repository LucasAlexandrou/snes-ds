<p align="center">
  <img src="docs/images/banner.png" alt="SNES DS: the game on one screen, its map on the other" width="820">
</p>

<p align="center">
  <b>A SNES emulator for the Anbernic RG DS that puts each game's own map, HUD or items on the second screen.</b>
</p>

<p align="center">
  <a href="https://github.com/LucasAlexandrou/snes-ds/releases/latest">Download</a> ·
  <a href="#install">Install</a> ·
  <a href="SUPPORTED-GAMES.md">Supported games</a> ·
  <a href="#credits">Credits</a> ·
  <a href="#ai-disclosure">AI disclosure</a>
</p>

> [!NOTE]
> This is a separate project from [lunasvalle02-design/SNES-DS](https://github.com/lunasvalle02-design/SNES-DS), which
> has almost the same name. It builds on that project's work and on [GBA DS](https://github.com/kyannon/gba-ds), with
> thanks to both. Please report problems with this app here, not to them.

## Games

| Secret of Evermore | Super Metroid | Super Turrican |
|:---:|:---:|:---:|
| <img src="docs/images/secret-of-evermore.png" alt="Secret of Evermore: the boy in the forest above, his status page below" width="260"> | <img src="docs/images/super-metroid.png" alt="Super Metroid: Samus on her ship above, the area map and the HUD below" width="260"> | <img src="docs/images/super-turrican.png" alt="Super Turrican: a stage above; below, the HUD and the game's logo over a darkened picture of the stage" width="260"> |
| **Cybernator** | **Illusion of Gaia** | **A Link to the Past** |
| <img src="docs/images/cybernator.png" alt="Cybernator: the first stage above, its map and the HUD below" width="260"> | <img src="docs/images/illusion-of-gaia.png" alt="Illusion of Gaia: a dungeon above, its radar and the HUD below" width="260"> | <img src="docs/images/zelda-dungeon.png" alt="A Link to the Past: the Sanctuary above, the dungeon map below" width="260"> |
| **Axelay** | **Skyblazer** | **Sparkster** |
| <img src="docs/images/axelay.png" alt="Axelay: a giant made of lava above; below, the HUD and the game's logo over a darkened picture of the stage" width="260"> | <img src="docs/images/skyblazer.png" alt="Skyblazer: a stage by the water above; below, the HUD and the game's logo over a darkened picture of the stage" width="260"> | <img src="docs/images/sparkster.png" alt="Sparkster: a desert level above; below, the HUD and the game's logo over a darkened picture of it" width="260"> |

## Menus

Two looks, after the two SNES color schemes. Switch between them in **Settings > Display > Look**.

| | Game list | Pause menu | Display settings |
|:---:|:---:|:---:|:---:|
| **Purple** | <img src="docs/images/menu-list-purple.png" alt="The game list in the Purple look" width="220"> | <img src="docs/images/menu-pause-purple.png" alt="The pause menu in the Purple look" width="220"> | <img src="docs/images/menu-display-purple.png" alt="The display settings in the Purple look" width="220"> |
| **Four colors** | <img src="docs/images/menu-list-four-colors.png" alt="The game list in the Four colors look" width="220"> | <img src="docs/images/menu-pause-four-colors.png" alt="The pause menu in the Four colors look" width="220"> | <img src="docs/images/menu-display-four-colors.png" alt="The display settings in the Four colors look" width="220"> |

## What it does

A second, silent copy of the game runs in the background. It opens the map (or the item screen) there, and you see it on
the second screen while you keep playing. Everything on that screen is the game's own graphics, drawn from your own copy
of the game.

- **The game's logo** where there's no map yet, or only the HUD to show. SNES DS makes it on your device from your own
  copy's title screen, once per game. No logos are included.
- **The stage behind the HUD:** in games that only have a HUD to show, a darkened still picture of the stage is behind it.
  Switch it off in **Display > Stage behind the HUD**.
- **Picture:** fills the 4:3 screen with every pixel the same size, or square pixels, whole-number or stretched.
- **Shaders:** Sharp, Sharp + grid, Sharp + scanlines, LCD, LCD subpixels, CRT, Soft and Plain.
- **Settings for this game or for all games,** changed while you play, with the picture showing each change.
- **Save states with pictures.** The Save and Load pages show both screens of each one and when you made it.
- **Rewind and fast forward.** Hold L2 to rewind and R2 to fast forward.
- **RetroAchievements** with the account you're already signed in to on BananaOS.
- **Starts from BananaOS's own Super Nintendo list,** if you switch that on.
- Touch, button mapping, hotkeys, favorites, and menus in ten languages. The translations are by machine, and many of
  the longer explanations are still in English.

<p align="center">
  <img src="docs/images/menu-load.png" alt="The Load page: a save state's picture of both screens above, the list of save states below" width="260">
</p>

### Overlays

The usual picture size, **Fill, 4:3**, leaves no room around the game. **Square pixels** and **Whole number** do, and an
overlay fills that space instead of black bars.

| Purple light, with Square pixels | Four colors dark, with Whole number |
|:---:|:---:|
| <img src="docs/images/overlay-purple-light.png" alt="Secret of Evermore with the Purple light overlay on both sides of each screen" width="260"> | <img src="docs/images/overlay-four-colors-dark.png" alt="Super Castlevania IV with the Four colors dark overlay all around each screen" width="260"> |

- **Four are built in:** one for each menu look, light and dark. They fit the RG DS and the RG DS Plus.
- **Switch while you play:** press HOME, then **Display > Overlay**. **Overlay on** picks the top screen, the bottom
  screen or both. In the game list, both are in **Settings > Display**.
- **Use your own:** put PNG files in the `overlays` folder, for every game or just one, and as several sets if you like.
  [docs/OVERLAYS.md](docs/OVERLAYS.md) has the sizes, the file names and templates.

## Supported games

| Game | Second screen | Checked |
|---|---|---|
| The Legend of Zelda: A Link to the Past | World map, dungeon map, item menu | On a real RG DS |
| Axelay | Score, lives and weapons | On a real RG DS (only the start was checked closely) |
| Cybernator | Stage map, score, armor and weapon | On a real RG DS (only the first stage's map was checked closely) |
| Super Castlevania IV | Score, health, hearts, time and subweapon | On a real RG DS |
| Super Metroid | Area map, energy, ammo and minimap | On a PC only |
| Illusion of Gaia | Dungeon radar, items, health | On a PC only |
| Metal Warriors | The mission's map | On a real RG DS |
| Secret of Evermore | Status page of the boy or the dog | On a real RG DS (only the start of the game was checked closely) |
| Incantation | Lives, energy, coins and items | On a real RG DS (only the first stage was checked closely) |
| Super Star Wars | Character, health, score, time and weapon | On a real RG DS (the first two stages were checked closely) |
| Skyblazer | Energy, magic and lives | On a real RG DS (only the start was checked closely) |
| Sparkster | Score, lives, rocket power and hearts | On a real RG DS (only the start was checked closely) |
| Super Turrican | Score, time, energy, weapon and lives | On a real RG DS |
| Super Mario World | World map, status bar | Not tested here. Its support comes from SNES-DS |
| Super Mario World 2: Yoshi's Island | The pause screen's stars, coins and flowers | Not tested here. Its support comes from SNES-DS |

These are the USA versions. **[SUPPORTED-GAMES.md](SUPPORTED-GAMES.md)** has the exact versions, what each game shows and
when, and how to ask for another. Other SNES games are listed in the app too and play on one screen. Games that need an
extra chip in the cartridge mostly don't work, except the Super FX.

## Devices

| Device | System | Status |
|---|---|---|
| Anbernic RG DS | BananaOS | Tested with eleven games. The seven whose speed was measured run at 60 frames a second: Zelda, Cybernator, Super Castlevania IV, Metal Warriors, Secret of Evermore, Incantation and Super Star Wars |
| Anbernic RG DS Plus | BananaOS | Should work, but nobody has tested it yet |

## Install

SNES DS is an emulator of its own, started from **Ports** on BananaOS. Your games stay in the SNES folder you already have.

1. Download `snes-ds-v0.4.0-bananaos-aarch64.zip` from the
   [releases page](https://github.com/LucasAlexandrou/snes-ds/releases/latest).
2. Unzip it into the `roms/ports` folder of your SD card. That adds `SNES DS.sh` and the folder `snes-ds`, which is the
   emulator itself. **Don't put games in `snes-ds`.**
3. Your games (`.sfc`, `.smc` or `.zip`) go in `roms/snes`, BananaOS's usual SNES folder. If they're already there, you
   don't need to move anything.
4. On the device, open **Ports** and start **SNES DS**. It lists the games from `roms/snes`.

Your SD card then looks like this:

```
roms/
├── ports/
│   ├── SNES DS.sh     starts the emulator
│   └── snes-ds/       the emulator's own files, no games
└── snes/              your games
```

To start games with second screen support from BananaOS's normal Super Nintendo list instead, see
[below](#start-games-from-bananaoss-super-nintendo-list).

In a game, press **HOME** for the menu, or swipe up on the bottom screen.

**Update from 0.1.0 or 0.2.0:** unzip the new version into `roms/ports` in the same way, and **keep the old folder
`snes-dual` until you've started SNES DS once.** The folder is called `snes-ds` now. The first start copies your save
states, settings, screenshots, overlays and logos there, checks every copy, and tells you when it's done. After that you
can delete `snes-dual`, or keep it as a backup. If the card is too full, SNES DS says so and goes on using the old folder.

**Update from 0.3.0 on:** unzip the new version over the old one. Your settings and save states are in `snes-ds/states`
and stay.

**If you've used the other SNES-DS** (by lunasvalle02): it uses the same folder name. SNES DS doesn't use its files or delete
them; it moves them into `snes-ds/other-snes-ds`. Only one of the two can be installed at a time.

**Your saves:** the app uses BananaOS's own battery saves in `/data/saves/snes`, so you can carry on in either emulator.
Before it writes to one for the first time, it keeps a copy in `snes-ds/states/save-backups`.

**Remove:** if you switched on starting from BananaOS's list, switch that off first. Then delete `SNES DS.sh` and the
folder `snes-ds`.

### Start games from BananaOS's Super Nintendo list

In SNES DS, switch on **Settings > System > Start from BananaOS's list**, then restart BananaOS. Games with second screen
support now open in SNES DS. All others keep opening in BananaOS's usual emulator. The same switch turns it off again.

### RetroAchievements

Sign in on BananaOS and SNES DS uses that account. Achievements are **casual (softcore) only**: RetroAchievements hasn't
approved this app for hardcore.

## Known issues

- Some of the menus' newer texts are in English in every language.
- Cybernator: the RetroAchievements achievement "Axis Lunar Mining Colony" can unlock before the first mission is done.
  As far as we can tell, that comes from the achievement itself, not from SNES DS.
- The RG DS Plus hasn't been tested, and Super Metroid and Illusion of Gaia haven't been tested on a real device.
- In Cybernator, Incantation, Super Star Wars and Secret of Evermore, later parts of the game may not show everything
  correctly.
- Super Mario World and Yoshi's Island show their name instead of their logo.
- Yoshi's Island is heavy to emulate and may slow down.
- The first start of a shader can take a moment.

### Report a problem

1. When it happens, press HOME and choose **Bug report**, then **Make the report**. Outside a game it's in
   **Settings > System**.
2. Take the file from `roms/ports/snes-ds/reports` on your SD card.
3. [Open an issue](https://github.com/LucasAlexandrou/snes-ds/issues), say which game and what happened, and attach the
   file.

The report has the last logs, your settings, a picture of both screens, the version and the device. It never has the game
or your RetroAchievements account, and your saved game only if you add it. Nothing is sent by itself.

If SNES DS doesn't start at all, attach `snes-ds/snes-ds.log` instead. Please don't attach games.

## Build it yourself

You need Python 3, [Zig](https://ziglang.org/download/) 0.17 (used as the C compiler) and SDL2 built for the target.

```sh
python build.py arm --sdl PATH_TO_ARM64_SDL2     # the RG DS program
python tools/package.py                          # the release zip
python build.py linux --sdl PATH_TO_X86_64_SDL2  # for a Linux PC
```

The SDL2 folder needs `include/SDL2` and `lib`. On Linux, `bash tools/ci.sh` does all of it: it downloads Zig and SDL2, runs the tests that need
no game, and makes the zip. The releases here are made that way, by GitHub. To run the games' tests with your own copies:

```sh
python build.py harness
python tools/check.py PATH_TO_YOUR_GAMES
```

## Credits

SNES DS is mostly built on other people's work:

- **[GBA DS](https://github.com/kyannon/gba-ds)** by kyannon and contributors: the idea, and the base of the settings,
  game list, pause menu, RetroAchievements and BananaOS support, and the way overlays and game logos work. Ideas from its
  version 2.0 too, such as save states with pictures and the bug report. The menus here have a new design on top of its code.
- **[SNES-DS](https://github.com/lunasvalle02-design/SNES-DS)** by lunasvalle02-design: the second screen for SNES games,
  five of the twelve supported games, the Super FX and a much faster core.
- **[LakeSnes](https://github.com/angelo-wf/LakeSnes)** by angelo_wf and contributors: the SNES emulator itself.
- **[ares](https://github.com/ares-emulator/ares)**, which the Super FX emulation is modelled on.
- **[rcheevos](https://github.com/RetroAchievements/rcheevos)** and the RetroAchievements team.
- **[Sharp-Shimmerless](https://github.com/Woohyun-Kang/Sharp-Shimmerless-Shader)** by Woohyun Kang: the scaling method.
- **[SDL](https://www.libsdl.org)**, [libwebp](https://github.com/webmproject/libwebp),
  [stb](https://github.com/nothings/stb) by Sean Barrett, [zip](https://github.com/kuba--/zip) and miniz.
- **[Barlow](https://github.com/jpt/barlow)** by Jeremy Tribby, [Jost](https://github.com/indestructible-type/Jost) and
  [Noto Sans CJK](https://github.com/notofonts/noto-cjk): the lettering.
- **[snesrev/zelda3](https://github.com/snesrev/zelda3)** and the SNES community's memory maps.
- **[BananaOS](https://github.com/JorreFog/BananaLinux)**, the system it runs on, and
  **[ROCKNIX](https://rocknix.org)** for the RG DS button numbers.

Every part's license is in [CREDITS.md](CREDITS.md).

## AI disclosure

This project was made with AI, almost entirely.

- **Claude, Anthropic's AI, wrote** the code that is new or changed here, the menus, the documentation (this page too),
  the translations and the tests, and did the testing on a PC. The screenshots are real pictures from the app.
- **LucasAlexandrou directed it:** decided what to build, chose the design, and tests it on a real RG DS.
- **No human programmer has fully reviewed the code.** Expect bugs, and keep copies of saves you care about.
- **What it builds on:** GBA DS says in its own README that it is written almost entirely by Claude. Most of SNES-DS's
  commits list Claude as co-author. LakeSnes, rcheevos, SDL and the other libraries are projects of their own; the
  changes made to LakeSnes are listed in [PATCHES.md](third_party/lakesnes/PATCHES.md).

## License and legal

SNES DS is free software under the [GNU General Public License, version 3](LICENSE), without any warranty. Parts by others
keep their own licenses, listed in [CREDITS.md](CREDITS.md).

**No games are included.** Use your own legally obtained copies. The screenshots show games running in the app; the games,
their names and their graphics belong to their owners.

This project is not affiliated with or endorsed by Nintendo, Anbernic, BananaOS, RetroAchievements or the games'
publishers.
