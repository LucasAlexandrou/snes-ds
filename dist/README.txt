SNES DS for the Anbernic RG DS and RG DS Plus on BananaOS

Install: unzip this into the ports folder of the SD card (roms/ports, /data/roms/ports on the device), so that
"SNES DS.sh" and the folder "snes-ds" are both in it. Then start "SNES DS" from Ports.
Your games stay in roms/snes, BananaOS's usual SNES folder: "snes-ds" is the emulator itself, so don't put games in it.

Start games from BananaOS's own Super Nintendo list: in SNES DS, Settings > System > "Start from BananaOS's list", then restart
BananaOS. Games with a second screen then open in SNES DS; the rest stay in BananaOS's emulator. The same row
switches it off again.

Update from 0.1.0 or 0.2.0: unzip this into the ports folder too, and keep the old folder "snes-dual" until you've started
SNES DS once: it copies your save states, settings and pictures from there, checks them, and tells you. Then you can
delete "snes-dual".
Update from 0.3.0 on: unzip over the old folder. Your settings and states (snes-ds/states) stay.
Files of the other SNES-DS (by lunasvalle02), which uses the same folder name, are moved into snes-ds/other-snes-ds.
Remove: switch that row off first, then delete "SNES DS.sh" and the folder snes-ds.

Battery saves are BananaOS's own (/data/saves/snes). Before SNES DS first writes one, it copies it to
snes-ds/states/save-backups.

In a game: HOME opens the menu, or swipe up on the bottom screen.

Problems: in the menu, Bug report makes one file with the logs and a picture of both screens, in snes-ds/reports. Please
attach it at https://github.com/LucasAlexandrou/snes-ds/issues. Without it: snes-ds/snes-ds.log says what happened
the last time SNES DS was started, snes-ds.old.log the time before, then old2.log to old9.log.
Test versions (with "test" in their number) also keep the buttons you press and the game's memory and battery save in
snes-ds/recordings, so that what happened can be played again on a PC. Nothing is sent. Settings > System > Record play
switches it off; the oldest go when the folder is over 256 MB.
Colors: Settings > Display > Look (Purple or Four colors). In a game, the menu's Display, Controls and Speed tabs change
this game or all games: "Applies to" at the top says which.
Overlays: Display > Overlay, with Picture size on Square pixels or Whole number. Your own go in snes-ds/overlays: the
README.txt there says how.
