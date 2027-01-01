/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
/* The system: BananaOS, or any Linux that lacks its files (platform.h). */
#include "platform.h"

#include <SDL.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

#include "esinteg.h"

static void read_line(const char* path, const char* key, char* out, size_t n) {
	out[0] = 0;
	FILE* f = fopen(path, "r");
	if (!f) return;
	char line[512];
	size_t kl = strlen(key);
	while (fgets(line, sizeof(line), f)) {
		if (!strncmp(line, key, kl)) {
			char* v = line + kl;
			v[strcspn(v, "\r\n")] = 0;
			if (*v == '"') {
				++v;
				v[strcspn(v, "\"")] = 0;
			}
			snprintf(out, n, "%s", v);
			break;
		}
	}
	fclose(f);
}

void platform_device(char* out, size_t n) {
	char model[128] = "", os[128] = "";
#if defined(__linux__)
	FILE* f = fopen("/proc/device-tree/model", "r");
	if (!f) f = fopen("/sys/devices/virtual/dmi/id/product_name", "r");
	if (f) {
		size_t k = fread(model, 1, sizeof(model) - 1, f);
		model[k] = 0;
		model[strcspn(model, "\r\n")] = 0;
		fclose(f);
	}
	read_line("/etc/os-release", "PRETTY_NAME=", os, sizeof(os));
#elif defined(__ANDROID__)
	char maker[PROP_VALUE_MAX] = "", name[PROP_VALUE_MAX] = "", rel[PROP_VALUE_MAX] = "", build[PROP_VALUE_MAX] = "";
	__system_property_get("ro.product.manufacturer", maker);
	__system_property_get("ro.product.model", name);
	__system_property_get("ro.build.version.release", rel);
	__system_property_get("ro.build.display.id", build);
	snprintf(model, sizeof(model), "%s%s%s", maker, maker[0] ? " " : "", name);
	snprintf(os, sizeof(os), "Android %s (%s)", rel, build);
#endif
	snprintf(out, n, "%s, %s", model[0] ? model : "unknown device", os[0] ? os : SDL_GetPlatform());
}

int platform_battery(void) {
	static int pct = -1;
	static Uint32 last;
	static bool read;
	Uint32 now = SDL_GetTicks();
	if (read && now - last < 5000) return pct;
	read = true;
	last = now;
	pct = -1;
#ifndef __ANDROID__
	DIR* d = opendir("/sys/class/power_supply");
	if (d) {
		struct dirent* de;
		while (pct < 0 && (de = readdir(d))) {
			if (de->d_name[0] == '.') continue;
			char path[512], type[32] = "";
			snprintf(path, sizeof(path), "/sys/class/power_supply/%s/type", de->d_name);
			FILE* f = fopen(path, "r");
			if (!f) continue;
			if (!fgets(type, sizeof(type), f)) type[0] = 0;
			fclose(f);
			if (strncmp(type, "Battery", 7)) continue;
			snprintf(path, sizeof(path), "/sys/class/power_supply/%s/capacity", de->d_name);
			f = fopen(path, "r");
			if (!f) continue;
			int v;
			if (fscanf(f, "%d", &v) == 1 && v >= 0 && v <= 100) pct = v;
			fclose(f);
		}
		closedir(d);
	}
#endif
	if (pct < 0) {
		int p = -1;
		SDL_PowerState st = SDL_GetPowerInfo(NULL, &p);
		if (st != SDL_POWERSTATE_UNKNOWN && st != SDL_POWERSTATE_NO_BATTERY && p >= 0) pct = p;
	}
	return pct;
}

/* (its banana-perf) */
bool platform_sets_clocks(void) {
	return access("/etc/banana", F_OK) == 0;
}

/* (no compositor there: Banana's SDL makes the display both panels, one above the other) */
bool platform_joins_panels(void) {
	return getenv("SDL_BANANA_PANELS") != NULL;
}

/* The account BananaOS is signed in with (Settings there), read straight from
 * its file: never on a command line, never logged, never written anywhere by
 * us. RetroAchievements' own token is kept in memory only. */
bool platform_account(char* user, size_t userSize, char* pass, size_t passSize) {
	const char* root = getenv("SNESDUAL_BANANA_ROOT"); /* (tests) */
	char path[600], line[600];
	snprintf(path, sizeof(path), "%s/data/banana/accounts.conf", root ? root : "");
	FILE* f = fopen(path, "r");
	if (!f) return false;
	while (fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\r\n")] = 0;
		if (!strncmp(line, "ra_user=", 8)) snprintf(user, userSize, "%s", line + 8);
		if (!strncmp(line, "ra_password=", 12)) snprintf(pass, passSize, "%s", line + 12);
	}
	fclose(f);
	memset(line, 0, sizeof(line));
	return user[0] && pass[0];
}

bool platform_list_present(void) { return banana_present(); }
bool platform_list_on(void) { return banana_integration_on(); }
bool platform_list_set(bool on, char* msg, size_t msgSize) { return banana_integration_set(on, msg, msgSize); }
void platform_list_refresh(void) { banana_integration_refresh(); }
int platform_list_pick(const char* rom) { return banana_pick(rom); }
