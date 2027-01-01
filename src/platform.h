/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
/* What SNES DS asks of the system it runs on: everything that BananaOS does its
 * own way is behind this file, so that another system (Android, say) is another
 * platform.c. What's the same on any Linux handheld (SDL's windows, the clock
 * governors, trace.c's figures) is not. */
#ifndef SNESDUAL_PLATFORM_H
#define SNESDUAL_PLATFORM_H

#include <stdbool.h>
#include <stddef.h>

/* the device and its system, for the bug report and a button mapping's comment */
void platform_device(char* out, size_t n);
/* the battery, in percent; -1: unknown */
int platform_battery(void);
/* the system holds the CPU's clocks itself: SNES DS leaves them */
bool platform_sets_clocks(void);
/* both panels are one display of the system's SDL */
bool platform_joins_panels(void);
/* the RetroAchievements account the system is signed in with. Never to be logged */
bool platform_account(char* user, size_t userSize, char* pass, size_t passSize);

/* the system's own game list: SNES DS in it (esinteg.h says how) */
bool platform_list_present(void);
bool platform_list_on(void);
bool platform_list_set(bool on, char* msg, size_t msgSize);
void platform_list_refresh(void);
int platform_list_pick(const char* rom);

#endif
