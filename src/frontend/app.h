/*  VitaPlugTV frontend: application state and screens. GPL-3.0-or-later. */
#ifndef VPTV_APP_H
#define VPTV_APP_H

#include "../platform/platform.h"
#include "config.h"
#include "library.h"
#include "ui.h"
#include "vptv.h"

#define APP_VERSION "1.2.0"
#define APP_DEVELOPER "shadowmedicis"
#ifdef VPTV_RELEASE
#define APP_BUILD_KIND "version publique"
#define APP_BUILD_KIND_EN "release"
#else
#define APP_BUILD_KIND "build d\xc3\xa9veloppeur"
#define APP_BUILD_KIND_EN "developer build"
#endif

typedef enum {
	SCR_SPLASH = 0, SCR_HOME, SCR_LIBRARY, SCR_GAME, SCR_SETTINGS, SCR_GAME_SETTINGS,
	SCR_PLAY, SCR_DIAG, SCR_ABOUT, SCR_BROWSER, SCR_COUNT
} ScreenId;

/* logical UI keys (edge + auto-repeat for directions) */
enum {
	K_UP = 1u << 0, K_DOWN = 1u << 1, K_LEFT = 1u << 2, K_RIGHT = 1u << 3,
	K_OK = 1u << 4, K_BACK = 1u << 5, K_SQUARE = 1u << 6, K_TRIANGLE = 1u << 7,
	K_L = 1u << 8, K_R = 1u << 9, K_START = 1u << 10, K_SELECT = 1u << 11
};

#define FT_RING 240
typedef struct {
	uint32_t emu_us[FT_RING];     /* time spent in vptv_run_frame */
	uint32_t frame_us[FT_RING];   /* full loop period */
	int n, pos;
	float fps, avg_ms, p95_ms, p99_ms, emu_avg_ms;
	uint32_t frames_this_sec;
	uint64_t sec_start;
	uint32_t cycles;
	float allocs_per_frame;
	uint32_t alloc_base, alloc_frames;
	size_t heap;
	int has_data;
	uint64_t last_us;
} Metrics;

typedef struct {
	ScreenId screen;
	ScreenId stack[8];
	int depth;
	uint32_t frame;

	/* input */
	PlatPad pad;
	uint32_t keys_held, keys, repeat_mask;
	uint32_t inject;              /* keys pressed by touch widgets, delivered on the next frame */
	uint64_t repeat_at;
	int ime_target;               /* 1 = library search */

	GlobalCfg cfg;
	int french;
	Library lib;

	/* splash */
	uint64_t splash_start;
	int splash_step;

	/* home */
	int home_focus;               /* 0..5 menu, 6 = "Relancer" */

	/* library */
	int lib_filter;               /* 0 all, 1 favorites, 2 playable, 3 untested */
	int lib_cursor, lib_scroll_row;
	int lib_row_focus;            /* 0 grid, 1 chips */
	char search[48];
	int view[LIB_MAX];
	int view_n;

	/* game sheet */
	int sel;                      /* index in lib.games */
	int game_focus;               /* 0 launch, 1 settings, 2 favorite */
	int game_tab;                 /* 0 specs, 1 overview, 2 images */

	/* settings */
	int set_focus;
	GlobalCfg set_backup;
	int gset_focus, gset_panel, gset_map_focus;
	GameCfg gcfg;
	int gset_from_pause;

	/* file explorer (import into the app's folders) */
	char br_path[256];            /* "" = list of devices */
	char br_names[256][96];
	uint8_t br_isdir[256];
	int br_count, br_cursor, br_scroll, br_show_all;
	char br_pending[384];         /* file to import on the next frame (after "Importation..." is drawn) */
	ScreenId br_return;

	/* play */
	VptvMachine *machine;
	int play_game;
	GameCfg play_cfg;
	int paused, pause_focus;
	int frameskip_count;
	char machine_id[256];
	uint32_t combo_latch;
	uint32_t home_latch;          /* START+SELECT held: wait for release */
	int skip_run;                 /* consecutive frames not drawn (auto frame skip) */
	/* drawing on cores 1 and 2 (vptv async render): two workers take alternate frames, so a
	 * picture may take up to two frame periods to draw while the game still shows 60 per second */
	struct RenderSlot {
		VptvRender *r;
		PlatWorker *w;
		int has_frame;            /* drew a frame not uploaded yet */
		uint32_t us_last;         /* drawing time of that frame */
		uint32_t seq;             /* emulated frame number it holds */
		int tex, flip;            /* zero-copy: GPU texture it draws into (-1: own buffer + upload) */
	} slot[2];
	int render_slots;             /* 0: drawing in place */
	/* save files written in the background (the SD card can take 30+ ms) */
	PlatWorker *io_worker;
	struct { char path[300]; void *buf; size_t size; int result; int png_w, png_h; } io_job;   /* png_w != 0: a PNG picture */
	/* main loop breakdown for the performance log */
	uint64_t perf_wait_sum, perf_gfx_sum, perf_upload_sum;
	int render_next;
	uint32_t shown_seq;           /* emulated frame number of the picture on screen */
	/* audio stretch when the console runs below full speed (no gaps: slightly lower pitch) */
	double st_pos;
	int16_t st_prev[2];
	float frame_us_avg;
	float stretch;
	/* performance window for the log (every 10 s in game) */
	uint64_t perf_t0;
	uint32_t perf_frames, perf_skipped, perf_underruns0, perf_emu_max;
	uint64_t perf_emu_sum, perf_render_sum;
	uint32_t perf_drawn;
	uint32_t autosave_frames;
	uint32_t play_frames;
	char error[200];
	uint64_t error_until;

	/* toast */
	char toast[160];
	int toast_warning;
	uint64_t toast_until;

	Metrics m;
	int quit;
} App;

static inline const char *Tr(const App *a, const char *fr, const char *en) { return a->french ? fr : en; }
#define T(fr, en) Tr(a, fr, en)

void app_push(App *a, ScreenId s);
void app_pop(App *a);
void app_toast(App *a, int warning, const char *fmt, ...);
void app_apply_language(App *a);
void app_inject(App *a, uint32_t keys);     /* touch: act as if these keys were pressed next frame */
int  app_log_level(const GlobalCfg *c);     /* settings value -> plat_log_level */
void app_go_home(App *a);                    /* leave everything (game included) and show the home screen */

/* emulation session */
int  play_start(App *a, int game_index, int resume);   /* resume: continue from the automatic save */
int  play_has_state(const App *a, int game_index, int manual);
int  play_save_state(App *a, int manual);
int  play_save_state_bg(App *a);   /* resume point, file written by a background thread */
int  play_load_state(App *a);                           /* manual slot */
void play_stop(App *a);
void play_frame(App *a);          /* emulate + present one frame */
int  play_effective(const App *a, int game_value, int global_value);

/* screens */
void scr_splash(App *a);
void scr_home(App *a);
void scr_library(App *a);
void scr_game(App *a);
void scr_settings(App *a);
void scr_game_settings(App *a);
void scr_play(App *a);
void scr_diag(App *a);
void scr_about(App *a);
void scr_browser(App *a);
void browser_open(App *a, const char *path);
void app_rescan(App *a);
void lib_rebuild_view(App *a);

/* shared labels */
const char *label_ratio(const App *a, int v);
const char *label_filter(const App *a, int v);
const char *label_frameskip(const App *a, int v);
const char *label_combo(const App *a, int v);
const char *label_cpu(const App *a, int v);
const char *label_map(const App *a, int v);
const char *label_vb(const App *a, int vb);

#ifdef VPTV_AUTOTEST
void autotest_start(App *a);
void autotest_before_frame(App *a);
void autotest_after_frame(App *a);
#endif

#endif
