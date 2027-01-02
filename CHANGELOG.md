# Changelog

## 0.4.0 (2027-01-02)

- New games: Skyblazer, Axelay and Sparkster (USA). Their HUD is on the second screen, over a darkened still picture of the
  stage, with the game's logo in the menus. The start of each was played on a real RG DS, the other stages on a PC.
- RetroAchievements: the badge of an achievement that is under way (a stage without being hit, say) stayed in the corner of
  the second screen for as long as that lasted. It shows for four seconds when it begins, and again only if it hasn't been
  under way for a minute. The same four seconds for an achievement's counter, and one that never stands still doesn't
  keep coming back: a sign each tenth of the way, ten seconds apart at least. Not right after a state, a rewind or a start. The
  pause menu's Achievements page lists the ones under way. Tried on a real RG DS with Cybernator and Skyblazer.
- For games whose HUD shares a background with rain, water or stars: only the HUD moves to the second screen.
- `tools/newgame.py` takes the rule for "in play" from the HUD's own tiles, and the harness can freeze bytes, play at random and
  watch the second screen meanwhile (docs/TESTING.md).

## 0.3.1 (2027-01-01)

- "Fast forwarding..." and "Rewinding..." could stay on the second screen after the button was let go, in games whose
  second screen doesn't change by itself. The same for the "Swipe up for quick menu" hint.
- RetroAchievements: after a jump (a state loaded, a rewind, Restart, a set that arrives late) achievements go on only
  with progress that was saved with exactly that state; otherwise they start clean, with nothing counted and every
  watched address as it is then. Before, what was remembered from before the jump could count as something the player did.
  Progress saved by older versions doesn't say which state it belongs to: what an achievement had counted so far starts
  again once, the first time such a state is loaded. Unlocked achievements aren't touched.
- A state saved with the frame buffer on has the achievements' progress of the same frame, not the one before.
- The log says how achievements go on after each jump, and what an unlocked one looked at.
- Known: Cybernator's "Axis Lunar Mining Colony" can unlock before the first mission is done. That comes from what the
  achievement looks at, not from SNES DS (games/cybernator/README.md).

## 0.3.0 (2027-01-01)

- The folder in roms/ports is called `snes-ds` now, not `snes-dual`, and the entry "SNES DS". The first start copies the
  player's files from the old folder, compares every copy with the original, and leaves the old folder as a backup. With
  a full card, or if anything fails, it goes on using the old one. Starting from BananaOS's list is taken over too.
- Files of the other program called SNES-DS, which has the same folder name, are moved into `snes-ds/other-snes-ds`.
- Super Castlevania IV, Super Star Wars, Incantation and Super Turrican: behind the HUD and the logo, a darkened still
  picture of the stage instead of a plain colour, taken again when the stage changes. Display > Stage behind the HUD.
  Round Cybernator's small map and in Super Metroid's space station (no map there yet) too.
- The second screen fades to black and white with the game.
- The second screen is made, copied and drawn only when something on it changes; with RetroAchievements too.
- Save and Load in the pause menu are pages now: every save state with its picture (both screens) and when it was made.
  States from 0.1.0 and 0.2.0 work as before and get their picture when they're loaded.
- Starting a game over (Restart, or with Load on start off) keeps the place from before: Load > Before starting over.
- The button that starts a game isn't a press in it until it's let go.
- Bug report, in the pause menu (and Settings > System): one file with the last logs, the settings, a picture of both
  screens, the version and the device, in `snes-ds/reports`. Your saved game and the session's recording only if you
  add them; never the game or your RetroAchievements account. Nothing is sent.
- Test versions record play sessions (`snes-ds/recordings`): the buttons, now and then the game's state, and what the
  second screen did, to play them again on a PC. Never in a release. See [docs/TESTING.md](docs/TESTING.md).
- Every map and menu is known by its picture before it's shown, so another screen can't get through: new for A Link to
  the Past, Super Metroid, Cybernator and Illusion of Gaia. Not checked for Super Mario World and Yoshi's Island (no ROM
  to take it from); they work as before.
- Super Star Wars: in the landspeeder's stage the HUD jumped back to the game screen all the time, and the second screen
  lost it. It's known by what it's drawn from now, in every stage, and stays below from one stage to the next. The same for
  Super Castlevania IV, where it could be on the game screen while a new stage faded in.
- Incantation's HUD rule looks at a second place in memory too.
- Japanese, Korean and Chinese menus: letters that were missing or came from another font are there now.
- For developers: `tools/newgame.py` drafts a new game's support, the game lists are made from `games/<id>/game.json`,
  and the biggest source files are in smaller ones, with what BananaOS does its own way behind `src/platform.h`.
- For developers: profiles' rules can say any of, not, from-to and or; the tests run side by side, take recorded
  sessions, and can run only what a change touches.
- The log says what the second screen costs: making its picture, copying and drawing it, and the copies for map captures.

## 0.2.0 (2026-12-31)

- Five more games with a second screen: Metal Warriors (the mission's map), Secret of Evermore (the status page),
  Incantation, Super Star Wars and Super Turrican (their HUDs). All five were tried on a real RG DS.
- Overlays around the picture where it leaves room (Square pixels, Whole number): four of SNES DS's own, light and
  dark, or your PNG files, several sets if you like, for every game or one. Display > Overlay and Overlay on. See [docs/OVERLAYS.md](docs/OVERLAYS.md).
- The game's logo instead of its name on the second screen while there's nothing else, or only the HUD, and in the game
  list's logo view. SNES DS makes it from your own copy's title screen, once per game, in the background; none are
  included. For ten games; Super Mario World and Yoshi's Island still show their names.
- Fixed: Secret of Evermore showed pictures of cutscenes on the second screen, and its status page went away now and
  then. Super Star Wars' HUD jumped back to the game screen when it got busy, Super Metroid's while pausing.
- The log says when and why the second screen changes.
- The logs of the last 10 starts are kept, not 2: `snes-dual.log`, `snes-dual.old.log`, then `old2.log` to `old9.log`.

## 0.1.0 (2026-12-31)

The first public release. Test versions before it were numbered up to 0.3.1-dev; this is newer than all of them, and
keeps their settings and saves.

- The game on one screen and its own map, HUD or items on the other, for A Link to the Past, Super Metroid, Super
  Castlevania IV, Cybernator, Illusion of Gaia, Super Mario World and Yoshi's Island. Other games play on one screen.
- Two looks for the menus: Purple and Four colors.
- Settings for this game or for all games, changed while playing.
- Four picture sizes and eight shaders.
- Save states, rewind, fast forward, touch, button mapping and hotkeys.
- RetroAchievements (casual) with BananaOS's account.
- Starting supported games from BananaOS's own Super Nintendo list.
