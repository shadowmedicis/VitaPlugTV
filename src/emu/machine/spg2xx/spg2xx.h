// license:BSD-3-Clause
// copyright-holders:Ryan Holtz, David Haywood
/*****************************************************************************

    SunPlus SPG2xx-series SoC (SPG24x / SPG240 "PAC300", marked QL8041 on
    JAKKS Game-Key Ready units) - C port for VitaPlugTV.

    Ported from MAME src/devices/machine/{spg2xx,spg2xx_io,spg2xx_video,
    spg2xx_sysdma,spg2xx_audio,spg_renderer}.cpp and sound/imaadpcm.cpp
    (MAME commit d2cacf0864f4687298864d91eefa7eeb76ce477e).
    Original code: BSD-3-Clause, copyright Ryan Holtz, David Haywood
    (imaadpcm: Andrew Gardner, Aaron Giles). See LICENSES/.

    VitaPlugTV changes: MAME devices/devcb/emu_timer replaced by one plain
    state struct, explicit board hooks and a deterministic event scheduler
    counting 27 MHz CPU cycles (Q16 fixed point).

*****************************************************************************/
#ifndef VPTV_SPG2XX_H
#define VPTV_SPG2XX_H

#include <stdint.h>
#include <stddef.h>
#include "../../cpu/unsp/unsp.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SPG_CLOCK          27000000u      /* XTAL(27'000'000) in the MAME drivers */
#define SPG_FPS            60u            /* spg2xx_base(): set_refresh_hz(60) */
#define SPG_LINES          262u           /* set_size(320, 262) */
#define SPG_SCREEN_W       320
#define SPG_SCREEN_H       240            /* set_visarea(0, 319, 0, 239) */
#define SPG_FRAME_CYCLES   (SPG_CLOCK / SPG_FPS)           /* 450000 */
#define SPG_AUDIO_RATE_X2  140625u        /* SPU stream: 281250/4 Hz = 70312.5 Hz */
#define SPG_Q16(x)         ((uint64_t)(x) << 16)

/* ---- scheduled events (MAME emu_timers + screen callbacks) ---- */
enum {
	SPG_EV_SCANLINE = 0,  /* screen: vpos changes, vblank in/out */
	SPG_EV_SCREENPOS,     /* video: raster position IRQ (regs 0x36/0x37) */
	SPG_EV_SYS4K,         /* io: 4096 Hz system timer */
	SPG_EV_TMB1, SPG_EV_TMB2,
	SPG_EV_TIMER_AB, SPG_EV_TIMER_C,
	SPG_EV_RNG,           /* io: PRNG clock (MAME: arbitrary 1234 Hz) */
	SPG_EV_WATCHDOG,
	SPG_EV_UART_TX, SPG_EV_UART_RX,
	SPG_EV_ADC0, SPG_EV_ADC1, SPG_EV_ADC2, SPG_EV_ADC3,
	SPG_EV_AUDIO,         /* audio: one SPU sample + beat tick (70312.5 Hz) */
	SPG_EV_CHIRQ0,        /* audio: per-channel FIQ timers, 16 of them */
	SPG_EV_COUNT = SPG_EV_CHIRQ0 + 16
};

typedef struct {
	uint64_t next;        /* absolute time, Q16 cycles */
	uint64_t period;      /* 0 = one shot */
	uint32_t active;
	uint32_t pad;
} SpgTimer;

/* ---- I/O (spg2xx_io.cpp) ---- */
typedef struct {
	uint16_t regs[0x100];
	uint8_t uart_rx_fifo[8];
	uint8_t uart_rx_fifo_start, uart_rx_fifo_end, uart_rx_fifo_count;
	uint8_t uart_rx_available, uart_rx_irq, uart_tx_irq;
	uint8_t extint[2];
	uint8_t sio_writing;
	uint8_t pad0;
	uint16_t sio_bits_remaining;
	uint16_t timer_a_preload, timer_b_preload, timer_b_divisor, timer_b_tick_rate;
	uint16_t div2k, div1k, div4hz;
	uint32_t uart_baud_rate;
} SpgIo;

/* ---- Video registers + renderer (spg2xx_video.cpp, spg_renderer.cpp) ---- */
typedef struct {
	uint16_t regs[0x100];
	uint16_t r1c, r1d, r1e, r2a, r30, r3c, r42;
	uint16_t lut_dirty;
	uint32_t ycmp_table[480];
} SpgVideo;

/* ---- System DMA (spg2xx_sysdma.cpp) ---- */
typedef struct { uint16_t regs[4]; } SpgDma;

/* ---- SPU (spg2xx_audio.cpp) ---- */
typedef struct { int32_t signal, step, loop_signal, loop_step; uint32_t saved; } SpgImaAdpcm;
typedef struct { uint16_t remaining, header; int16_t prevsamp[2]; } SpgAdpcm36;

typedef struct {
	uint16_t regs[0x200];
	uint16_t phase_regs[0x200];
	uint16_t ctrl_regs[0x400];
	uint8_t  sample_shift[16];
	uint32_t sample_count[16];
	double   channel_rate[16];
	double   channel_rate_accum[16];
	uint32_t rampdown_frame[16];
	uint32_t envclk_frame[16];
	uint32_t envelope_addr[16];
	uint16_t curr_beat_base_count;
	uint16_t pad;
	SpgImaAdpcm adpcm[16];
	SpgAdpcm36 adpcm36[16];
} SpgAudio;

/* Everything that defines the emulated machine at an instant (save states copy it as is). */
typedef struct {
	uint16_t ram[0x4000];      /* 0x0000-0x3fff: work RAM + scroll/hcomp/palette/sprite RAM (regs live elsewhere) */
	SpgIo io;
	SpgVideo video;
	SpgDma dma;
	SpgAudio audio;
	SpgTimer timers[SPG_EV_COUNT];
	UnspState cpu;
	uint64_t now;              /* Q16 cycles, start of the current CPU slice */
	uint64_t frame_start;      /* Q16 cycles of line 0 of the current frame */
	uint32_t frame;
	uint32_t line;             /* current scanline 0..261 */
	uint32_t next_line;        /* first visible line not rendered yet this frame */
	uint16_t fiq_vector;       /* spg2xx_device::m_fiq_vector */
	uint16_t pal_flag;
	uint16_t sprite_limit;     /* 256 on the SPG24x */
	uint16_t pad;
} SpgState;

/* Board side of the MAME devcb callbacks (set by the machine profile). */
typedef struct {
	void *user;
	uint16_t (*port_in)(void *user, int port, uint16_t mask);                  /* port 0=A 1=B 2=C */
	void     (*port_out)(void *user, int port, uint16_t data, uint16_t mask);
	uint16_t (*adc_in)(void *user, int channel);                               /* default 0x0fff */
	uint8_t  (*i2c_r)(void *user, uint16_t addr);
	void     (*i2c_w)(void *user, uint16_t addr, uint8_t data);
} SpgBoardHooks;

typedef struct {
	uint32_t cycles;           /* CPU cycles of the last frame */
	uint32_t irqs_raised;
	uint32_t audio_samples;    /* SPU samples generated last frame */
	uint32_t unmapped_reads, unmapped_writes;
} SpgStats;

#define SPG_AUDIO_RAW_MAX 2048    /* SPU samples per frame (1172 expected) */

/* Asynchronous drawing (VitaPlugTV): instead of drawing lines from..to when MAME would
 * (screen partial updates: raster IRQ, vblank), the emulation queues a copy of everything the
 * renderer reads; another thread then draws them with the same code (spg_renderer_run_job). */
#define SPG_RQ_MAX 16
/* copy of the board RAM (MAME mem_map_2m_mkram: Mortal Kombat draws from it), shared by the jobs that
 * saw the same contents; reference counts only change on the emulation thread */
typedef struct SpgXramSnap {
	int refs;
	uint32_t gen;
	uint16_t data[];
} SpgXramSnap;
void spg_xram_release(SpgXramSnap *s);

typedef struct {
	int from, to;
	SpgXramSnap *xram;         /* NULL when the board has no RAM above the ROM */
	uint16_t sprite_limit;
	uint16_t ram[0x4000];
	SpgVideo video;
	uint16_t io_regs[0x100];
} SpgRenderJob;
typedef struct SpgRenderQueue {
	int count, overflow;
	SpgXramSnap *xram_cur;     /* latest board RAM copy */
	SpgRenderJob job[SPG_RQ_MAX];
} SpgRenderQueue;

typedef struct Spg2xx {
	SpgState st;
	UnspCpu cpu;
	const uint16_t *rom;       /* external ROM, 16-bit words in host order */
	uint32_t rom_mask;         /* words - 1 (power of two) */
	uint32_t map_mask;         /* board address decode: 0x0fffff (1M), 0x1fffff (2M), 0x3fffff (4M) */
	uint16_t *xram;            /* board RAM at xram_base..0x3fffff (MAME mem_map_2m_mkram), NULL = none */
	uint32_t xram_base;
	int xram_dirty;
	uint32_t xram_gen;         /* +1 at every write that changes the board RAM */
	SpgBoardHooks hooks;
	SpgStats stats;
	/* derived / output data (not part of save states) */
	uint32_t lut_base[0x8000];       /* rgb555 -> RGBA8888 */
	uint32_t lut[0x8000];            /* with saturation / fade */
	uint16_t linebuf[SPG_SCREEN_W];
	uint32_t fb[SPG_SCREEN_W * SPG_SCREEN_H];   /* RGBA8888, R in the low byte */
	int16_t audio_raw[SPG_AUDIO_RAW_MAX * 2];   /* stereo SPU output of the current frame */
	uint32_t audio_raw_count;
	int in_slice;                    /* CPU is executing (time = now + elapsed) */
	uint32_t slice_cycles;           /* cycles granted to the running CPU slice (shortened by timers) */
	int render_disabled;             /* frame skip: scanlines are not drawn */
	uint32_t ev_mask;                /* bit i = timers[i].active (rebuilt each frame, kept by start/stop/fire) */
	int lazy_audio;                  /* audio ticks generated on demand (default 1, bit-identical) */
	int in_catchup;
	SpgRenderQueue *rq;              /* != NULL: asynchronous drawing (lines are queued, not drawn) */
	/* render contexts only: lines go to fb_target (stride in pixels) instead of fb when set */
	uint32_t *fb_target;
	int fb_stride;
	/* render contexts only: palette lookup built for these r3c / r30 */
	int lut_valid;
	uint16_t lut_r3c, lut_r30;
	/* SunPlus SPG110 instead of SPG24x (spg2xx_set_soc110): other memory map, IRQ routing, video */
	int soc110;
	/* frame length: 450000 cycles at 60 Hz, 540000 for PAL units (MAME spg2xx_pal: 50 Hz, same
	 * 262 lines); line_off[l] = (frame << 16) * l / 262 */
	int pal;
	uint16_t sprite_max;             /* 256 on the SPG24x, 64 on the SPG28x (MAME spg28x_device) */
	uint32_t frame_cycles;
	uint64_t line_off[SPG_LINES + 1];
	/* render contexts only (SPG110): pens built from this palette */
	int pens110_valid;
	uint16_t pens110_pal[256];
	uint32_t pens110[256];
	struct Spg110Scratch *r110;      /* SPG110 renderer work area (spg110_free_scratch) */
} Spg2xx;

void spg2xx_init(Spg2xx *m, const uint16_t *rom, uint32_t rom_words, uint32_t map_mask, const SpgBoardHooks *hooks);
void spg2xx_reset(Spg2xx *m);           /* power-on reset of the SoC and all its devices */
void spg2xx_run_frame(Spg2xx *m);       /* one video frame: lines 0..261 */
uint16_t spg2xx_read(Spg2xx *m, uint32_t addr);
void spg2xx_write(Spg2xx *m, uint32_t addr, uint16_t data);
uint16_t spg2xx_peek(const Spg2xx *m, uint32_t addr);   /* no side effects (renderer, debug) */
void spg2xx_post_load(Spg2xx *m);       /* rebuild derived data after a state load */
void spg2xx_set_xram(Spg2xx *m, uint16_t *xram, uint32_t base);   /* board RAM above the ROM (battery backed) */
void spg2xx_set_soc110(Spg2xx *m);      /* after init, before reset: the machine is an SPG110 */
void spg2xx_set_pal(Spg2xx *m, int pal); /* after init, before reset: 50 Hz unit, PAL flag set */
void spg2xx_set_sprite_max(Spg2xx *m, uint16_t n);   /* after init, before reset (SPG28x: 64) */

/* ---- SPG110 (MAME spg110.cpp, spg110_video.cpp) ----
 * Same u'nSP CPU, I/O block (at 0x3200), DMA-less SPU subset; a different video chip with its own
 * memory (tile RAM, sprite tables, HSL palette) filled by a video DMA. That memory and the video
 * registers are kept in parts of SpgState the SPG110 map never uses, so save states and the
 * asynchronous drawing copy them with no format change:
 *   st.ram[0x1000-0x1fff]  video RAM 0x0000-0x0fff      st.ram[0x3100-0x38ff] video RAM 0x1000-0x17ff
 *   st.ram[0x2300-0x25ff]  sprite tile / attr1 / attr2  st.ram[0x2600-0x26ff] palette (HSL)
 *   st.video.regs[]        registers at their 0x20xx offset, IRQ / DMA flags at 0xf0-0xf6
 * (main RAM 0x0000-0x0fff, 0x2050-0x205f, 0x2100-0x22ff and 0x3080-0x30ff stay at their address). */
#define S110_VRAM_LO   0x1000
#define S110_VRAM_HI   0x3100
#define S110_SPRTILE   0x2300
#define S110_SPRATTR1  0x2400
#define S110_SPRATTR2  0x2500
#define S110_PAL       0x2600
uint16_t spg110_read(Spg2xx *m, uint32_t addr);
void spg110_write(Spg2xx *m, uint32_t addr, uint16_t data);
uint16_t spg110_peek(const Spg2xx *m, uint32_t addr);
void spg110_video_reset(Spg2xx *m);
uint16_t spg110_video_r(Spg2xx *m, uint32_t offset);
void spg110_video_w(Spg2xx *m, uint32_t offset, uint16_t data);
void spg110_video_vblank(Spg2xx *m, int state);
void spg110_video_screenpos(Spg2xx *m);
void spg110_dma_done(Spg2xx *m);
void spg110_draw_range(Spg2xx *m, int from, int to);
void spg110_free_scratch(Spg2xx *m);   /* before freeing or re-initialising a Spg2xx that drew SPG110 lines */
#define SPG110_EV_DMA  (SPG_EV_CHIRQ0 + 15)   /* channel 15 has no registers on the SPG110: its FIQ timer never runs */

/* ---- internal API shared by the device files ---- */
uint64_t spg_time(const Spg2xx *m);     /* current time (Q16 cycles), exact during CPU execution */
int spg_vpos(const Spg2xx *m);
void spg_timer_start(Spg2xx *m, int ev, uint64_t delay_q16, uint64_t period_q16);
void spg_timer_stop(Spg2xx *m, int ev);
uint64_t spg_hz_to_q16(double hz);
void spg_irq(Spg2xx *m, int line, int state);

/* device entry points */
void spg_io_reset(Spg2xx *m);
uint16_t spg_io_r(Spg2xx *m, uint32_t offset);
void spg_io_w(Spg2xx *m, uint32_t offset, uint16_t data);
void spg_io_event(Spg2xx *m, int ev);

void spg_video_reset(Spg2xx *m);
uint16_t spg_video_r(Spg2xx *m, uint32_t offset);
void spg_video_w(Spg2xx *m, uint32_t offset, uint16_t data);
void spg_video_vblank(Spg2xx *m, int state);
void spg_video_screenpos(Spg2xx *m);
void spg_video_render_upto(Spg2xx *m, int line);   /* MAME screen update_partial */
void spg_renderer_init_tables(Spg2xx *m);
/* draws a queued job into ctx (a Spg2xx used only for drawing, same ROM): bit-identical to drawing in place */
void spg_renderer_run_job(Spg2xx *ctx, const SpgRenderJob *job);

void spg_dma_reset(Spg2xx *m);
uint16_t spg_dma_r(Spg2xx *m, uint32_t offset);
void spg_dma_w(Spg2xx *m, uint32_t offset, uint16_t data);

void spg_audio_reset(Spg2xx *m);
uint16_t spg_audio_r(Spg2xx *m, uint32_t offset);
void spg_audio_w(Spg2xx *m, uint32_t offset, uint16_t data);
uint16_t spg_audio_phase_r(Spg2xx *m, uint32_t offset);
void spg_audio_phase_w(Spg2xx *m, uint32_t offset, uint16_t data);
uint16_t spg_audio_ctrl_r(Spg2xx *m, uint32_t offset);
void spg_audio_ctrl_w(Spg2xx *m, uint32_t offset, uint16_t data);
void spg_audio_tick(Spg2xx *m);          /* SPG_EV_AUDIO */
uint32_t spg_audio_ticks_to_beat_irq(const Spg2xx *m);
void spg_audio_catch_up_now(Spg2xx *m);  /* lazy audio: generate the ticks a CPU access at this instant must see */
void spg_audio_chirq(Spg2xx *m, int channel);

#ifdef __cplusplus
}
#endif
#endif
