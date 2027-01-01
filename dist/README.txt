SNES DS for the Anbernic RG DS and RG DS Plus on BananaOS

Install: unzip this into the ports folder of the SD card (roms/ports, /data/roms/ports on the device), so that
"SNES DS Dual.sh" and the folder "snes-dual" are both in it. Put your games in roms/snes. Start "SNES DS Dual" from
Ports.

Start games from BananaOS's own Super Nintendo list: in SNES DS, Settings > System > "Start from BananaOS's list", then restart
BananaOS. Games with a second screen then open in SNES DS; the rest stay in BananaOS's emulator. The same row
switches it off again.

Update: unzip over the old folder. Your settings and states (snes-dual/states) stay.
Remove: switch that row off first, then delete "SNES DS Dual.sh" and the folder snes-dual.

Battery saves are BananaOS's own (/data/saves/snes). Before SNES DS first writes one, it copies it to
snes-dual/states/save-backups.

In a game: HOME opens the menu, or swipe up on the bottom screen. Problems: snes-dual/snes-dual.log says what happened
the last time SNES DS was started, snes-dual.old.log the time before, then old2.log to old9.log.
Test versions (with "test" in their number) also keep the buttons you press and the game's memory and battery save in
snes-dual/recordings, so that what happened can be played again on a PC. Nothing is sent. Settings > System > Record play
switches it off; the oldest go when the folder is over 256 MB.
Colors: Settings > Display > Look (Purple or Four colors). In a game, the menu's Display, Controls and Speed tabs change
this game or all games: "Applies to" at the top says which.
Overlays: Display > Overlay, with Picture size on Square pixels or Whole number. Your own go in snes-dual/overlays: the
README.txt there says how.
