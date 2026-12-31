# Overlays

An overlay is a picture around the game, in the part of the screen the game leaves empty. SNES DS draws four simple ones of its own, and you can use PNG pictures you made.

## Settings

On the pause menu's **Display** tab, for this game or all games, and in **Settings > Display**:

| Setting | Choices |
| --- | --- |
| **Overlay** | **Purple light**, **Purple dark**, **Four colors light**, **Four colors dark**, then your own, then **Off**. Any of them goes with either menu look. Until you choose, it is the light one of the look you use. |
| **Overlay on** | **Both screens**, **Top screen**, **Bottom screen**. Swapping the screens doesn't move it. |

An overlay needs room. **Fill, 4:3** (the size you start with) and **Stretch** leave none, so choose **Square pixels** or **Whole number**: **Picture size** is for the game's screen, **Map size** for the other.

## How much room there is

In pixels. The game's screen and the second screen have the same room at the same size.

| Screen | Size | Picture | Left | Right | Top | Bottom |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| RG DS, 640x480 | Square pixels | 549x480 | 45 | 46 | 0 | 0 |
| | Whole number | 512x448 | 64 | 64 | 16 | 16 |
| | Fill, Stretch | 640x480 | 0 | 0 | 0 | 0 |
| RG DS Plus, 1024x768 | Square pixels | 878x768 | 73 | 73 | 0 | 0 |
| | Whole number | 768x672 | 128 | 128 | 48 | 48 |
| | Fill, Stretch | 1024x768 | 0 | 0 | 0 | 0 |

**Super Metroid** is the exception. While its HUD is on the second screen, the game shows 192 lines instead of 224. Its picture then fills the game's screen with Square pixels. With Whole number it is 512x384 on the RG DS (64 left and right, 48 top and bottom) and fills the RG DS Plus.

## Your own

Pictures go in the `overlays` folder, inside `snes-dual` where SNES DS is installed. Each is drawn over the whole screen, so make it the screen's size (another size is stretched to fit) and see-through where the game's picture shows. The `templates` folder there has one ready for each screen and size.

Files right in `overlays` are one overlay, called **My own** in the menu. For more, make a folder for each: `overlays/My bezel/top-square.png` is part of the one the menu calls **My bezel**. The names inside a folder are the same as outside it. A folder without PNG files isn't listed, and a folder's name can have up to 63 letters.

SNES DS uses the first of these it finds for the top screen. For the bottom one, write `bottom` instead of `top`.

| File | Used for |
| --- | --- |
| `<game>-top-square.png` | one game, one picture size |
| `<game>-top.png` | one game, any size |
| `top-square.png` | every game, one picture size |
| `top.png` | every game, any size |

- `<game>` is the ROM's file name without its ending: `Game Name (USA)` for `Game Name (USA).sfc`. Capitals count.
- The sizes are `fill`, `square`, `whole` and `stretch`.
- What you draw over the picture's area is drawn over the game, too: rounded corners, say. A file without a size in its name is also used with Fill, where its sides would cover the game.
- While Super Metroid's picture is the larger one, pictures for every game stay off it.
- With no file that works, the screen gets the light SNES DS overlay of the look you use. The log, `snes-dual.log`, says which file was used and why one wasn't.
- Files are read when a game starts and whenever **Overlay** is changed.

**Example:** the RG DS, a frame around every game with Square pixels.

1. Copy `templates/square-640x480.png` and draw on the gray sides.
2. Save it as `overlays/top-square.png`, and a second one as `overlays/bottom-square.png`.
3. In the pause menu, **Display**: **Applies to** All games, **Picture size** and **Map size** Square pixels, **Overlay** My own.

To keep it beside others, put both files in a folder of their own, such as `overlays/My bezel`, and choose that name instead.

The file names and the way they are chosen follow [GBA DS's overlays](https://github.com/kyannon/gba-ds/wiki/Overlays).
