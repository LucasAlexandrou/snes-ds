/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * The idea and the queue are from GBA DS's logo.c (github.com/kyannon/gba-ds, by kyannon and contributors). */
/* The game's logo, for the second screen while it has nothing else and for
 * the game list: taken from the player's own ROM. A silent copy of the game
 * runs to its title screen, and the layers the logo is on are drawn alone
 * (the profile's `logo`); kept as a PNG, so it's made once per game. */
#ifndef SNESDS_LOGO_H
#define SNESDS_LOGO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "profiles.h"

/* the logo (R, G, B, A bytes, malloc'd), or NULL. *stop: called off;
 * napMs: rest after each frame, for a game being played meanwhile */
uint8_t* logo_make(const uint8_t* rom, size_t romSize, const Profile* p, int* w, int* h, const volatile bool* stop, const volatile int* napMs);

/* src (sw x sh) at w x h, each pixel what it covers of the source's square
 * ones: sharp, with edges at most one pixel soft (malloc'd) */
uint8_t* logo_scale(const uint8_t* src, int sw, int sh, int w, int h);

/* the background queue: make outPng (its folder exists) from this ROM, of
 * CRC32 `crc`, unless it's there, was asked for before, or has no recipe */
void logo_request(const char* romPath, uint32_t crc, const char* outPng);
/* a game is being played (0: none): only its own logo is made meanwhile,
 * with rests; another one under way is called off and made later */
void logo_playing(uint32_t crc);
/* changes whenever a logo has been made */
uint32_t logo_generation(void);
void logo_shutdown(void);

#endif
