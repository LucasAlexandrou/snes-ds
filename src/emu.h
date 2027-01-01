/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
/* The game being played: the core (core.h) with its ROM, its battery save, its
 * save states and the rewind buffer. The hidden copy that opens the map is
 * screen2.c's own. */
#ifndef EMU_H
#define EMU_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core.h"

#define SNES_W CORE_W
#define SNES_H CORE_H
#define SNES_FPS 60.0988 /* an NTSC console's; the core makes 800 samples at 48 kHz a frame */
#define EMU_RATE 48000

#define NO_CODE "--------"

typedef struct {
	Core* core;
	uint8_t* rom;
	size_t romSize;
	uint32_t crc;  /* of the ROM without a copier header: what profiles go by */
	char code[9];  /* the same in hex */
	bool pal;
	/* the battery save */
	char sav[1024], backup[1024];
	uint8_t *sram, *sramNow; /* as last read or written; scratch */
	size_t sramSize;
	int sramQuiet; /* checks since it last changed; -1: nothing to write */
	unsigned saves; /* times it was written */
	bool savFound; /* there was one as the game started */
	bool saveBroken; /* a file is there that can't be the game's: never written over */
} Emu;

/* sav: the battery save's file; backup: where the one found there is copied
 * before it is first written over (once, never replaced) */
bool emu_open(Emu* e, const char* rom, const char* sav, const char* backup);
void emu_close(Emu* e); /* writes the battery save if it's due */
void emu_reset(Emu* e);
/* each frame: the battery save is written a second after the game stops writing to it */
void emu_save_tick(Emu* e);
bool emu_save_flush(Emu* e);
/* right after the resume point is loaded: does it hold another battery save than the file? They're the same
 * when the last to write it was this app, so the file is a newer one (another emulator's, or this one's before a
 * power cut); emu_save_keep starts the game from it instead */
bool emu_save_differs(Emu* e);
void emu_save_keep(Emu* e);

/* save states, written whole or not at all */
bool emu_state_save(Emu* e, const char* path);
enum { STATE_OK, STATE_NONE, STATE_OTHER_GAME, STATE_OLD, STATE_BAD };
int emu_state_load(Emu* e, const char* path);

/* rewind: a state every few frames, each kept as what changed since the last */
bool emu_rewind_init(Emu* e, int entries, size_t maxBytes);
void emu_rewind_free(void);
void emu_rewind_clear(void);
void emu_rewind_append(Emu* e);
bool emu_rewind_step(Emu* e); /* back to the entry before; false at the buffer's start */

/* a ROM file's profile code: its CRC32 in hex, or NO_CODE when its title is no
 * profile's (told without reading the whole ROM); false: not a SNES ROM */
bool emu_rom_file_code(const char* path, char code[9]);

#endif
