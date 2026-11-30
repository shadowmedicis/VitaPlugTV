/*  VitaPlugTV emulation API (emu-api).
 *
 *  Opaque C interface between a frontend and the emulated machine. Nothing in
 *  here depends on the PS Vita: the same core builds for the desktop test bench.
 *  The first eight calls are the contract of docs/ARCHITECTURE.md §4; the rest
 *  are additions documented there (errors, NVRAM, save states, diagnostics).
 *
 *  Threading: a VptvMachine is not thread safe; call every function from the
 *  thread that owns it. Memory: the machine owns the ROM copy, the framebuffer
 *  and the audio ring; returned pointers stay valid until the next call that
 *  changes them (run_frame, load, reset) or vptv_destroy.
 *
 *  This file is part of VitaPlugTV. GPL-3.0-or-later.
 */
#ifndef VPTV_API_H
#define VPTV_API_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VPTV_CORE_VERSION "0.1.0-dev"

typedef struct VptvMachine VptvMachine;

typedef struct {
	const char *machine_id;   /* a profile id from vptv_machine_list() */
	const char *rom_path;     /* optional: loaded by vptv_init (.bin or .zip) */
	unsigned sample_rate;     /* audio output rate, e.g. 48000 (0 = 48000) */
} VptvConfig;

/* error codes (negative) */
enum {
	VPTV_OK = 0,
	VPTV_ERR_ARG = -1,        /* bad argument / unknown machine id */
	VPTV_ERR_NOMEM = -2,
	VPTV_ERR_IO = -3,         /* file not found / unreadable */
	VPTV_ERR_FORMAT = -4,     /* not a usable dump (size, empty zip, ...) */
	VPTV_ERR_HALTED = -5,     /* the emulated CPU hit an unimplemented opcode */
	VPTV_ERR_STATE = -6,      /* save state from another machine / version */
	VPTV_ERR_NOROM = -7
};

/* logical buttons for vptv_set_input (each machine profile maps them to its port bits) */
enum {
	VPTV_BTN_UP    = 1u << 0,
	VPTV_BTN_DOWN  = 1u << 1,
	VPTV_BTN_LEFT  = 1u << 2,
	VPTV_BTN_RIGHT = 1u << 3,
	VPTV_BTN_A     = 1u << 4,   /* MAME IPT_BUTTON1 of the profile */
	VPTV_BTN_B     = 1u << 5,   /* IPT_BUTTON2 */
	VPTV_BTN_C     = 1u << 6,   /* IPT_BUTTON3 */
	VPTV_BTN_D     = 1u << 7,   /* IPT_BUTTON4 */
	VPTV_BTN_MENU  = 1u << 8,   /* "Menu / Pause" button of the console */
	VPTV_BTN_E     = 1u << 9,   /* IPT_BUTTON5 (e.g. Mortal Kombat: block) */
	VPTV_BTN_F     = 1u << 10   /* IPT_BUTTON6 */
};
enum { VPTV_AXIS_X = 0, VPTV_AXIS_Y = 1 };

/* ---- the minimal API (docs/ARCHITECTURE.md §4) ---- */
int vptv_init(VptvMachine **out, const VptvConfig *cfg);
int vptv_load(VptvMachine *m, const char *rom_path);
void vptv_reset(VptvMachine *m);
void vptv_set_input(VptvMachine *m, unsigned port, unsigned buttons);
int vptv_run_frame(VptvMachine *m);
const void *vptv_video_frame(const VptvMachine *m, int *w, int *h);   /* RGBA8888, R in the lowest byte */
size_t vptv_audio_read(VptvMachine *m, int16_t *dst, size_t frames);  /* interleaved stereo, returns frames copied */
void vptv_destroy(VptvMachine *m);

/* ---- additions ---- */
/* load a dump already in memory (bytes as in the file: 16-bit little-endian words) */
int vptv_load_memory(VptvMachine *m, const void *data, size_t size);
/* analog stick: value -32768..32767, 0 = center (profiles without an ADC stick ignore it) */
void vptv_set_analog(VptvMachine *m, unsigned port, int axis, int value);
const char *vptv_last_error(const VptvMachine *m);
/* frame skipping: with 0 the next frames are emulated but not drawn (the framebuffer keeps the last image) */
void vptv_set_render(VptvMachine *m, int enabled);

/* Asynchronous drawing, to draw on another CPU core while the next frame is emulated.
 * With async on, vptv_run_frame queues the frame's drawing work (copies of RAM and registers
 * at the moments MAME draws) instead of drawing; vptv_video_frame is then not updated.
 * Between two frames, vptv_render_take moves that work into a render context, and
 * vptv_render_run (any thread, one at a time per context) draws it: the picture is
 * bit-identical to synchronous drawing. */
typedef struct VptvRender VptvRender;
int  vptv_set_render_async(VptvMachine *m, int on);       /* VPTV_OK, or VPTV_ERR_NOMEM */
VptvRender *vptv_render_create(const VptvMachine *m);    /* NULL on failure; valid while m lives */
void vptv_render_destroy(VptvRender *r);
int  vptv_render_take(VptvMachine *m, VptvRender *r);    /* number of batches taken (0: nothing to draw) */
void vptv_render_run(VptvRender *r);
const void *vptv_render_frame(const VptvRender *r, int *w, int *h);
/* draw straight into a caller's buffer (e.g. a GPU texture), stride in pixels; NULL: own buffer.
 * vptv_render_frame then returns that buffer. */
void vptv_render_set_target(VptvRender *r, void *pixels, int stride);
size_t vptv_audio_available(const VptvMachine *m);

/* serial EEPROM contents (Game-Key Ready boards: 24C16, 2 KiB) */
uint8_t *vptv_nvram(VptvMachine *m, size_t *size);
int vptv_nvram_dirty(VptvMachine *m, int clear);

/* save states (deterministic: save, run N frames, load, run N frames gives the same output) */
size_t vptv_state_size(const VptvMachine *m);
int vptv_state_save(const VptvMachine *m, void *buf, size_t size);
int vptv_state_load(VptvMachine *m, const void *buf, size_t size);

typedef struct {
	const char *machine_id;
	uint32_t frame;               /* frames since reset */
	uint32_t cycles_last_frame;   /* u'nSP cycles of the last frame (450000 nominal) */
	uint64_t instructions;        /* since init */
	uint32_t irqs_last_frame;
	uint32_t spu_samples_last_frame;
	int halted;                   /* CPU stopped on an unimplemented opcode */
	uint32_t halt_pc;
	uint16_t halt_op;
	uint32_t rom_bytes;
	uint32_t rom_crc32;
} VptvInfo;
void vptv_get_info(const VptvMachine *m, VptvInfo *info);

/* CPU trace (test bench): called before every instruction; NULL to stop */
typedef void (*vptv_trace_fn)(void *user, uint32_t pc, uint16_t op, const uint16_t regs[8]);
void vptv_set_trace(VptvMachine *m, vptv_trace_fn fn, void *user);
/* raw memory read without side effects (tests, debugger) */
uint16_t vptv_peek(const VptvMachine *m, uint32_t addr);

/* ---- machine profiles ---- */
typedef struct {
	char id[24];              /* e.g. "jakks_gkr_mv_i2c" ("gkr-driver" for a driver spec) */
	char short_name[24];      /* e.g. "spg243" (shown in the UI) */
	char soc[48];             /* e.g. "SunPlus SPG24x (SPG243 / QL8041)" */
	char source[96];          /* MAME machine configuration it follows */
	uint32_t map_words;       /* ROM window in 16-bit words */
	int has_eeprom;
	int has_analog;
} VptvMachineDesc;
const VptvMachineDesc *vptv_machine_list(int *count);
const VptvMachineDesc *vptv_machine_find(const char *id);   /* built-in profiles only */
/* Built-in id, or an installed driver's "gkr:..." spec (docs/DRIVERS.md). 0 = ok, -1 = unknown / invalid */
int vptv_machine_describe(const char *machine, VptvMachineDesc *out);

uint32_t vptv_crc32(uint32_t crc, const void *data, size_t size);

#ifdef __cplusplus
}
#endif
#endif
