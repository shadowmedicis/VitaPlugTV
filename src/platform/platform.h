/*  VitaPlugTV platform interface (platform-vita implements it).
 *
 *  The frontend only talks to the console through this header: drawing, text,
 *  pad, audio output, files, clock, language, CPU frequency, logs. No Sce* or
 *  vita2d type appears here (docs/ARCHITECTURE.md: "platform-vita is the only
 *  module allowed to call the Vita APIs").
 *
 *  This file is part of VitaPlugTV. GPL-3.0-or-later.
 */
#ifndef VPTV_PLATFORM_H
#define VPTV_PLATFORM_H

#include <stddef.h>
#include <stdint.h>

#define SCREEN_W 960
#define SCREEN_H 544

/* colors: 0xAABBGGRR (vita2d RGBA8 layout) */
#define RGBA(r, g, b, a) ((uint32_t)(((a) & 0xff) << 24 | ((b) & 0xff) << 16 | ((g) & 0xff) << 8 | ((r) & 0xff)))
#define HEX(h) RGBA(((h) >> 16) & 0xff, ((h) >> 8) & 0xff, (h) & 0xff, 0xff)
#define HEXA(h, a) RGBA(((h) >> 16) & 0xff, ((h) >> 8) & 0xff, (h) & 0xff, (a))

/* ------------------------------------------------------------ drawing --- */
int  gfx_init(void);
void gfx_term(void);
void gfx_frame_begin(uint32_t clear);
void gfx_frame_end(void);                 /* waits for vblank (unless gfx_set_vsync(0)) */
void gfx_set_vsync(int on);               /* in game the loop is paced by the audio clock instead */
uint32_t gfx_mix(uint32_t a, uint32_t b, float t);

void gfx_rect(float x, float y, float w, float h, uint32_t c);
void gfx_vgradient(float x, float y, float w, float h, uint32_t top, uint32_t bottom);
void gfx_rrect(float x, float y, float w, float h, float r, uint32_t c);
void gfx_rrect_outline(float x, float y, float w, float h, float r, float t, uint32_t c);
void gfx_rrect_dashed(float x, float y, float w, float h, float r, float t, float dash, uint32_t c);
void gfx_circle(float cx, float cy, float r, uint32_t c);
void gfx_ring(float cx, float cy, float r, float t, uint32_t c);
void gfx_arc(float cx, float cy, float r, float t, float a0, float a1, uint32_t c, int round_caps);
void gfx_line(float x0, float y0, float x1, float y1, float w, uint32_t c, int round_caps);
void gfx_triangle(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t c);
void gfx_quad_curve(float x0, float y0, float cx, float cy, float x1, float y1, float w, uint32_t c);
void gfx_clip(int x, int y, int w, int h);
void gfx_clip_off(void);

/* text: y is the top of a line box 1.25 * size high */
typedef enum {
	FONT_MEDIUM = 0,     /* Exo 2 Medium: body */
	FONT_SEMIBOLD,       /* Exo 2 SemiBold: list items */
	FONT_BOLD,           /* Exo 2 Bold: titles, buttons */
	FONT_BLACK_ITALIC,   /* Exo 2 ExtraBold Italic: logotype, cover monograms */
	FONT_ITALIC,         /* Exo 2 Medium Italic: tagline */
	FONT_MONO,           /* JetBrains Mono: paths, CRC */
	FONT_COUNT
} FontId;
int gfx_text(FontId f, int size, float x, float y, uint32_t c, const char *s);
int gfx_text_width(FontId f, int size, const char *s);
int gfx_text_center(FontId f, int size, float cx, float y, uint32_t c, const char *s);
int gfx_text_right(FontId f, int size, float rx, float y, uint32_t c, const char *s);
/* largest size <= size whose width fits max_w */
int gfx_fit_size(FontId f, int size, float max_w, const char *s);
/* word-wrapped paragraph, returns the height used (draw = 0 measures) */
int gfx_text_wrap(FontId f, int size, float x, float y, float max_w, float line_h, uint32_t c, const char *s, int draw);

/* images (PNG from a path) */
typedef struct GfxImage GfxImage;
GfxImage *gfx_image_load(const char *path);
void gfx_image_free(GfxImage *img);
int  gfx_image_size(const GfxImage *img, int *w, int *h);
void gfx_image_draw(const GfxImage *img, float x, float y, float w, float h, uint32_t tint);

/* the emulator framebuffer (RGBA8888, R in the lowest byte) */
void gfx_fb_upload(const void *rgba, int w, int h);
void gfx_fb_draw(float x, float y, float w, float h, int smooth, uint32_t tint);
/* zero-copy: texture i (0..3) of w x h that a drawing thread fills directly (RGBA8888);
 * returns its pixels and stride (pixels), NULL on failure. gfx_fb_show(i) makes gfx_fb_draw use it. */
void *gfx_fb_texture(int i, int w, int h, int *stride);
void gfx_fb_show(int i);

/* --------------------------------------------------------------- pad --- */
enum {
	PAD_UP = 1u << 0, PAD_DOWN = 1u << 1, PAD_LEFT = 1u << 2, PAD_RIGHT = 1u << 3,
	PAD_CROSS = 1u << 4, PAD_CIRCLE = 1u << 5, PAD_SQUARE = 1u << 6, PAD_TRIANGLE = 1u << 7,
	PAD_L = 1u << 8, PAD_R = 1u << 9, PAD_START = 1u << 10, PAD_SELECT = 1u << 11,
	/* left stick folded to directions (deadzone applied) */
	PAD_LS_UP = 1u << 12, PAD_LS_DOWN = 1u << 13, PAD_LS_LEFT = 1u << 14, PAD_LS_RIGHT = 1u << 15
};
typedef struct {
	uint32_t held;
	int lx, ly;          /* left stick -128..127, 0 = center */
	int touch;           /* front panel touched */
	int tx, ty;          /* touch point in screen pixels */
} PlatPad;
void plat_pad_read(PlatPad *p);

/* ------------------------------------------------------------- audio --- */
int  plat_audio_open(unsigned rate);                    /* output thread + ring */
void plat_audio_push(const int16_t *stereo, size_t frames);
void plat_audio_clear(void);                            /* drop what is queued (pause, reset) */
int  plat_audio_fill(void);                             /* stereo frames queued, not played yet */
void plat_audio_set_volume(int percent);                /* 0..100 */
typedef struct { uint32_t underruns, overflows; int fill_frames, ring_frames; float latency_ms; } PlatAudioStats;
void plat_audio_stats(PlatAudioStats *s);
void plat_audio_close(void);

/* ------------------------------------------------------------ system --- */
uint64_t plat_time_us(void);
void plat_local_time(int *y, int *mo, int *d, int *h, int *mi, int *s);
int  plat_language_is_french(void);
int  plat_cpu_mhz(void);
void plat_set_cpu_mhz(int mhz);                         /* no-op: the app keeps the stock clocks */
void plat_clock_info(char *out, size_t n);              /* "ARM 444 / bus 222 / GPU 222 MHz" */
void plat_sleep_us(unsigned us);
int  plat_battery_percent(void);
size_t plat_heap_used(void);
uint32_t plat_alloc_count(void);                        /* malloc/calloc/realloc calls since start */
void plat_exit(void);
int  plat_screenshot(const char *bmp_path);             /* displayed frame as BMP (autotest) */

/* -------------------------------------------------------------- worker --- */
/* A thread on another CPU core that runs fn(arg) each time it is kicked (one job at a time). */
typedef struct PlatWorker PlatWorker;
PlatWorker *plat_worker_start(const char *name, int core, void (*fn)(void *arg), void *arg);   /* core 0, 1 or 2 */
PlatWorker *plat_worker_start_stack(const char *name, int core, int stack, void (*fn)(void *arg), void *arg);   /* stack bytes (default 64 KiB) */
void plat_worker_kick(PlatWorker *w);     /* the worker must be idle */
int  plat_worker_busy(const PlatWorker *w);
void plat_worker_wait(PlatWorker *w);     /* until idle */
void plat_worker_stop(PlatWorker *w);

/* --------------------------------------------------------------- files --- */
#ifndef VPTV_DATA
#define VPTV_DATA "ux0:data/vitaplugtv"   /* the self-test build uses its own folder (scripts/autotest.sh) */
#endif
int  plat_mkdir(const char *path);
int  plat_file_exists(const char *path);
long plat_file_size(const char *path);
long long plat_file_mtime(const char *path);            /* modification time (any monotonic unit), -1 if absent */
/* lists a directory: cb gets the entry name and whether it is a directory; returns entries or -1 */
int  plat_list_dir(const char *path, int (*cb)(void *user, const char *name, int is_dir), void *user);
void *plat_read_file(const char *path, size_t *size);   /* malloc'ed */
int  plat_write_file(const char *path, const void *data, size_t size);
/* RGBA8888 (R in the lowest byte) to a PNG file */
int  plat_write_png(const char *path, const void *rgba, int w, int h);

/* --------------------------------------------------------------- logs --- */
enum { LOG_ERROR = 0, LOG_INFO = 1, LOG_DEBUG = 2 };
void plat_log_open(const char *path);
void plat_log_level(int level);
void plat_log(int level, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

/* ---------------------------------------------------- network, update --- */
/* A long operation run by a worker thread: progress for the UI, cancel from the UI, error text. */
typedef struct {
	volatile uint64_t done, total;   /* bytes (download, unpacking) */
	volatile int cancel;             /* set by the UI: the operation stops and fails */
	char error[160];                 /* filled when it fails */
} PlatJob;
int  plat_net_connected(void);       /* Wi-Fi up (no request is made) */
/* HTTPS GET with redirects (GitHub). path: saved to that file; else *out = malloc'ed body,
 * NUL-terminated, *size its length. user_agent: product name only (no personal data).
 * 0 = ok, -1 = failed (job->error), -2 = HTTP status not 200 (job->error). */
int  plat_net_get(const char *url, const char *user_agent, const char *path, void **out, size_t *size, PlatJob *job);
/* app update through the console's package installer:
 *   prepare  checks the SHA-256 of the downloaded VPK (64 hex digits), unpacks it for the installer,
 *            checks it is this app (title id) and installs the small updater app;
 *   finish   quits and hands over to the updater app, which installs the package and starts the
 *            app again (does not return when it succeeds);
 *   cleanup  at start: removes the updater app and what a previous update left. Returns 1 when the
 *            app was just updated (*error filled when the last update failed instead). */
int  plat_update_supported(void);
int  plat_update_prepare(const char *vpk_path, const char *sha256_hex, PlatJob *job);
int  plat_update_finish(PlatJob *job);
int  plat_update_cleanup(char *error, size_t error_size);

/* ------------------------------------------------------- text input --- */
/* System keyboard (IME dialog). begin() opens it; poll() returns 0 while open, 1 when
 * confirmed (out filled), -1 when cancelled. Draw the screen normally meanwhile. */
int plat_ime_begin(const char *title, const char *initial);
int plat_ime_poll(char *out, size_t out_size);

#endif
