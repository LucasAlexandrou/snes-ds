/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
/* SNES DS: a SNES emulator for dual-screen handhelds that keeps the game's
 * own map or HUD on the second screen. Built from GBA DS (kyannon, GPL-3).
 *
 *   library.c  the game list and its Settings
 *   game.c     a play session: input, drawing, pacing, sound, the pause menu
 *   emu.c      the game's core, its battery save, states and rewind
 *   screen2.c  the second screen's picture; mapcap.c its hidden copy of the
 *              game, which opens the map; games/ what to do for each game
 *   ui.c       windows, screens, touch and buttons, drawing; shade.c scaling
 */
#include "config.h"
#include "platform.h"
#include "game.h"
#include "library.h"
#include "logo.h"
#include "oldfolder.h"
#include "paths.h"
#include "look.h"
#include "ui.h"
#include "ra.h"
#include "trace.h"
#include "clocks.h"
#include "i18n.h"
#include "profiles.h"
#include "romfile.h"

#include <dirent.h>
#include <libgen.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void on_signal(int sig) {
	(void) sig;
	uiQuit = 1;
}

#if defined(__linux__) && defined(__GLIBC__)
#include <execinfo.h>
/* A crash: where it was, into the log (for reports from systems we can't
 * run ourselves); then the default action. */
static void on_crash(int sig) {
	char msg[64];
	int n = snprintf(msg, sizeof(msg), "crashed: signal %d; backtrace:\n", sig);
	if (write(2, msg, n) < 0) { /* (nothing to do) */ }
	void* frames[48];
	int k = backtrace(frames, 48);
	backtrace_symbols_fd(frames, k, 2);
	signal(sig, SIG_DFL);
	raise(sig);
}
#endif

int main(int argc, char** argv) {
	trace_init(); /* the clock for every "[+ms]" line (trace.h) */
	bool folderOnly = false;
	for (int i = 1; i < argc; ++i) {
		if (!strcmp(argv[i], "--version")) {
			printf("SNES DS %s\n", SNESDS_VERSION);
			return 0;
		}
		/* --supported ROM: exit 0 if there is second-screen support for the game (a
		 * profile for this very ROM), 1 if not, 2 if it can't be read (BananaOS's
		 * list: the others go to its own emulator) */
		if (!strcmp(argv[i], "--supported") && i + 1 < argc) {
			uint32_t crc;
			int r = romfile_profile_crc(argv[i + 1], &crc);
			if (r == 2 && !profile_find_crc(crc)) r = 1;
			puts(r == 2 ? "supported" : r == 1 ? "not supported" : "not a SNES ROM");
			return r == 2 ? 0 : r == 1 ? 1 : 2;
		}
		/* --pick ROM: for BananaOS's systems.conf (esinteg.c) */
		/* --folder: the old folder's files brought over (oldfolder.h), and the settings file printed (launch.sh) */
		if (!strcmp(argv[i], "--folder")) folderOnly = true;
		if (!strcmp(argv[i], "--pick") && i + 1 < argc) return platform_list_pick(argv[i + 1]);
	}
	if (!folderOnly) fprintf(stderr, "SNES DS %s\n", SNESDS_VERSION);
	trace_thread("snes-game"); /* (SDL's main thread: the game loop) */
	trace("main: native code started (the process is %.0f ms old)", trace_ms());
	trace_start();
	double tMain = trace_ms();
	Config cfg;
	config_defaults(&cfg);

	char exeDir[1024] = ".";
	char exe[1024];
	ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
	if (n > 0) {
		exe[n] = 0;
		snprintf(exeDir, sizeof(exeDir), "%s", dirname(exe));
	}
	/* SNESDS_HOME: the app's folder when the executable runs from a copy
	 * elsewhere (launch.sh, where the card won't run programs) */
	const char* homeOverride = getenv("SNESDS_HOME");
	if (homeOverride && homeOverride[0]) snprintf(exeDir, sizeof(exeDir), "%s", homeOverride);

	snprintf(cfg.appDir, sizeof(cfg.appDir), "%s", exeDir);

	/* home: this folder, or the one of 0.2.0 and before while its files can't be brought over */
	char home[1024];
	const char* configOverride = getenv("SNESDS_CONFIG"); /* (tests: this one file) */
	if (configOverride) snprintf(home, sizeof(home), "%s", exeDir);
	else old_folder_move(exeDir, home, sizeof(home));
	if (folderOnly) {
		printf("%s/%s\n", home, old_folder_cfg(exeDir, home));
		return 0;
	}

	/* defaults < snes-ds.cfg < states/prefs.cfg (choices made in the menu),
	 * library.cfg and hotkeys.cfg (the game list's Settings) < command line */
	char path[1100];
	if (configOverride) {
		config_load_file(&cfg, configOverride);
	} else {
		snprintf(path, sizeof(path), "%s/%s", home, old_folder_cfg(exeDir, home));
		config_load_file(&cfg, path);
		if (getenv("HOME")) {
			snprintf(path, sizeof(path), "%s/.config/snes-dual/snes-dual.cfg", getenv("HOME")); /* (up to 0.2.0) */
			config_load_file(&cfg, path);
			snprintf(path, sizeof(path), "%s/.config/snes-ds/snes-ds.cfg", getenv("HOME"));
			config_load_file(&cfg, path);
		}
		/* data-folder.cfg: data_dir, where SNES DS keeps its own files (in a
		 * file of its own, which neither the zip nor an update has) */
		snprintf(path, sizeof(path), "%s/data-folder.cfg", home);
		config_load_file(&cfg, path);
	}
	if (!config_parse_args(&cfg, argc, argv)) {
		config_usage(argv[0]);
		return 1;
	}
	/* SNES DS's data folder (states/, logos/, screenshots/): the
	 * app's folder, or data_dir, moved there when that changes (paths.c) */
	char dataDir[480];
	snprintf(dataDir, sizeof(dataDir), "%s", home);
	snprintf(path, sizeof(path), "%s/data-folder.cfg", home);
	data_dir_setup(home, configOverride ? NULL : path, cfg.dataDir, false, dataDir, sizeof(dataDir));
	if (strcmp(dataDir, home) || data_dir_note()[0])
		fprintf(stderr, "data folder: %s%s%s\n", dataDir, data_dir_note()[0] ? " - " : "", data_dir_note());
	if (!cfg.assetDir[0]) snprintf(cfg.assetDir, sizeof(cfg.assetDir), "%s", dataDir);
	if (!cfg.stateDir[0]) snprintf(cfg.stateDir, sizeof(cfg.stateDir), "%s/states", dataDir);
	/* a first install: no states folder yet, or an empty one (every run of SNES DS leaves its caches and
	 * settings there); the language question is asked, once */
	bool firstInstall = true;
	{
		DIR* d = opendir(cfg.stateDir);
		struct dirent* e;
		while (d && firstInstall && (e = readdir(d)) != NULL) firstInstall = e->d_name[0] == '.';
		if (d) closedir(d);
	}
	mkdirs(cfg.stateDir);
	snprintf(path, sizeof(path), "%s/prefs.cfg", cfg.stateDir);
	config_load_file(&cfg, path);
	/* the game list's Settings (how it's shown) */
	snprintf(path, sizeof(path), "%s/library.cfg", cfg.stateDir);
	config_load_file(&cfg, path);
	/* Settings > Hotkeys */
	snprintf(path, sizeof(path), "%s/hotkeys.cfg", cfg.stateDir);
	config_load_file(&cfg, path);
	config_parse_args(&cfg, argc, argv);
	/* Settings > Screens > Layout: One screen: one screen whatever
	 * else asks for two, launch.sh's --layout=dual on BananaOS included (the
	 * player's choice in the app, over a launcher's guess) */
	if (cfg.oneScreen && strcmp(cfg.layout, "single")) {
		fprintf(stderr, "screens: one screen (Settings > Screens > Layout), not layout %s\n", cfg.layout);
		strcpy(cfg.layout, "single");
	}
	if (firstInstall && library_language_ask_built()) {
		/* kept as pending in prefs.cfg, so a first run that never reaches the game list or the pause menu asks next time */
		cfg.languageAsked = false;
		snprintf(path, sizeof(path), "%s/prefs.cfg", cfg.stateDir);
		const char* kv[1][2] = { { "language_asked", "0" } };
		config_kv_update(path, "# written by snes-ds's menus; overrides snes-ds.cfg", 1, kv);
		fprintf(stderr, "first install: the language will be asked\n");
	} else if (!cfg.languageAsked && !library_language_ask_built()) {
		cfg.languageAsked = true; /* (pending from a build that asks, now run by one that doesn't) */
	}
	tMain = trace_since("main: settings loaded", tMain);
	/* keep BananaOS's list current, if SNES DS is in it */
	platform_list_refresh();
	tMain = trace_since("main: frontend integration checked", tMain);

#if defined(__linux__) && defined(__GLIBC__)
	void* warm[1];
	backtrace(warm, 1); /* (the first call loads libgcc and may allocate: not inside a crash) */
	signal(SIGSEGV, on_crash);
	signal(SIGBUS, on_crash);
	signal(SIGILL, on_crash);
	signal(SIGFPE, on_crash);
	signal(SIGABRT, on_crash);
#endif
	/* the Performance setting (clocks.c; the game list's Settings) */
	if (cfg.perfMax || clocks_available()) clocks_set(cfg.perfMax);
	signal(SIGTERM, on_signal);
	signal(SIGINT, on_signal);
	signal(SIGHUP, on_signal);

	/* the interface's language (Settings > System > Language): before anything is drawn */
	i18n_init(cfg.language);

	tMain = trace_since("main: language set up", tMain);
	if (!ui_init(&cfg, true)) return 1;
	tMain = trace_since("main: screens made (ui_init)", tMain);
	ui_language_changed(); /* (the fonts the language's script needs) */
	look_set(cfg.look);
	ui_brightness(cfg.brightTop, cfg.brightBottom);
	tMain = trace_since("main: language fonts, colours and brightness", tMain);
	ra_init(&cfg); /* signs in to RetroAchievements in the background */
	tMain = trace_since("main: RetroAchievements started", tMain);
	if (cfg.inputScript[0]) ui_load_script(cfg.inputScript);

	trace("main: ready (everything up to here took %.0f ms of the process's life)", trace_ms());
	if (cfg.rom[0]) {
		while (game_run(&cfg, cfg.rom, false) == GAME_RELOAD && !uiQuit) fprintf(stderr, "restarting %s\n", cfg.rom);
	} else {
		char rom[1024];
		while (!uiQuit && (trace_phase("library"), library_run(&cfg, rom, sizeof(rom)))) {
			fprintf(stderr, "starting %s\n", rom);
			enum GameExit x;
			while ((x = game_run(&cfg, rom, true)) == GAME_RELOAD && !uiQuit) fprintf(stderr, "restarting %s\n", rom);
			if (x == GAME_QUIT_APP) break;
			trace("main: back to the game list");
		}
	}
	trace_phase("exit");
	trace("main: shutting down (quit flag %d)", (int) uiQuit);
	tMain = trace_ms();
	logo_shutdown();
	ra_shutdown();
	tMain = trace_since("exit: RetroAchievements stopped", tMain);
	ui_shutdown();
	tMain = trace_since("exit: screens and SDL shut down", tMain);
	if (cfg.perfMax) clocks_set(false); /* (the governors as they were) */
	trace("main: returning to the system (%.0f ms into the process)", trace_ms());
	return 0;
}
