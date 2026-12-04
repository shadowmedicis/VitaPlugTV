// license:BSD-3-Clause
// copyright-holders:Ryan Holtz, David Haywood
/*****************************************************************************

    SunPlus SPG2xx-series SoC: memory map, interrupt routing, scheduler.
    Port of MAME src/devices/machine/spg2xx.cpp (spg2xx_device /
    spg24x_device) plus the screen timing of src/mame/tvgames/spg2xx.cpp
    spg2xx_base(): 60 Hz, 320x262, visible 320x240.

*****************************************************************************/
#include "spg2xx.h"

#include <limits.h>

#include <math.h>
#include <string.h>

#define FRAME_Q16   SPG_Q16(m->frame_cycles)

/* ---------------------------------------------------------------- time --- */

uint64_t spg_time(const Spg2xx *m)
{
	if (m->in_slice) {
		const int64_t ahead = (int64_t)m->slice_cycles - m->cpu.s.icount;
		return SPG_Q16((m->st.now >> 16) + (uint64_t)(ahead > 0 ? ahead : 0));
	}
	return m->st.now;
}

int spg_vpos(const Spg2xx *m)
{
	return (int)m->st.line;
}

uint64_t spg_hz_to_q16(double hz)
{
	if (hz <= 0.0)
		return 0;
	const double q = ((double)SPG_CLOCK * 65536.0) / hz;
	return q < 1.0 ? 1 : (uint64_t)llround(q);
}

void spg_timer_start(Spg2xx *m, int ev, uint64_t delay_q16, uint64_t period_q16)
{
	SpgTimer *t = &m->st.timers[ev];
	t->active = 1;
	m->ev_mask |= 1u << ev;
	t->next = spg_time(m) + (delay_q16 ? delay_q16 : 1);
	t->period = period_q16;
	/* MAME aborts the CPU timeslice when a timer lands inside it: end the slice at the timer */
	if (m->in_slice) {
		const uint64_t end_cycle = (m->st.now >> 16) + m->slice_cycles;
		const uint64_t ev_cycle = t->next >> 16;
		if (ev_cycle < end_cycle) {
			const uint32_t delta = (uint32_t)(end_cycle - ev_cycle);
			m->slice_cycles -= delta;
			m->cpu.s.icount -= (int32_t)delta;
			m->cpu.sync_icount -= (m->cpu.sync_icount > INT32_MIN + (int32_t)delta) ? (int32_t)delta : 0;
		}
	}
}

void spg_timer_stop(Spg2xx *m, int ev)
{
	m->st.timers[ev].active = 0;
	m->ev_mask &= ~(1u << ev);
}

/* (FRAME_Q16 * line) / SPG_LINES for every line, computed once per machine: the Cortex-A9 has no
 * divider and this ran 262 times per frame as a library 64-bit division (2.4 % of the emulation) */
static void build_line_table(Spg2xx *m)
{
	for (uint32_t l = 0; l <= SPG_LINES; l++)
		m->line_off[l] = (FRAME_Q16 * l) / SPG_LINES;
}

static uint64_t line_time(const Spg2xx *m, uint32_t line)
{
	return m->st.frame_start + (line <= SPG_LINES ? m->line_off[line] : (FRAME_Q16 * line) / SPG_LINES);
}

/* ---------------------------------------------------------- interrupts --- */

void spg_irq(Spg2xx *m, int line, int state)
{
	const uint32_t before = m->cpu.s.sirq;
	unsp_set_line(&m->cpu, line, state);
	if (state && !(before & (1u << line)))
		m->stats.irqs_raised++;
}

/* --------------------------------------------------------- memory map --- */
/* spg2xx_device::internal_map
 *   000000-0027ff RAM
 *   002800-0028ff video regs        002900-0029ff scroll RAM
 *   002a00-002aff hcomp RAM         002b00-002bff palette RAM
 *   002c00-002fff sprite RAM        003000-0031ff audio
 *   003200-0033ff audio phase       003400-0037ff audio ctrl
 *   003d00-003d2f io                003d30-003dff io extended
 *   003e00-003e03 system DMA
 * everything else in 0000-3fff is unmapped (reads 0); 4000-3fffff is the board's ROM decode. */

uint16_t spg2xx_read(Spg2xx *m, uint32_t a)
{
	a &= 0x3fffff;
	if (a >= 0x4000) {   /* same board decode on the SPG110 (sound samples come this way: keep it first) */
		if (m->xram && a >= m->xram_base)
			return m->xram[a - m->xram_base];
		return m->rom[(a & m->map_mask) & m->rom_mask];
	}
	if (m->soc110)
		return spg110_read(m, a);
	if (a < 0x2800)
		return m->st.ram[a];
	if (a < 0x2900)
		return spg_video_r(m, a - 0x2800);
	if (a < 0x3000)
		return m->st.ram[a];
	if (a < 0x3200)
		return spg_audio_r(m, a - 0x3000);
	if (a < 0x3400)
		return spg_audio_phase_r(m, a - 0x3200);
	if (a < 0x3800)
		return spg_audio_ctrl_r(m, a - 0x3400);
	if (a >= 0x3d00 && a < 0x3e00)
		return spg_io_r(m, a - 0x3d00);
	if (a >= 0x3e00 && a < 0x3e04)
		return spg_dma_r(m, a - 0x3e00);
	m->stats.unmapped_reads++;
	return 0;
}

void spg2xx_write(Spg2xx *m, uint32_t a, uint16_t d)
{
	a &= 0x3fffff;
	if (m->soc110) {
		spg110_write(m, a, d);
		return;
	}
	if (a >= 0x4000) {
		if (m->xram && a >= m->xram_base) {
			if (m->xram[a - m->xram_base] != d) {
				m->xram_dirty = 1;
				m->xram_gen++;
			}
			m->xram[a - m->xram_base] = d;
			return;
		}
		m->stats.unmapped_writes++;   /* ROM */
		return;
	}
	if (a < 0x2800) { m->st.ram[a] = d; return; }
	if (a < 0x2900) { spg_video_w(m, a - 0x2800, d); return; }
	if (a < 0x3000) { m->st.ram[a] = d; return; }
	if (a < 0x3200) { spg_audio_w(m, a - 0x3000, d); return; }
	if (a < 0x3400) { spg_audio_phase_w(m, a - 0x3200, d); return; }
	if (a < 0x3800) { spg_audio_ctrl_w(m, a - 0x3400, d); return; }
	if (a >= 0x3d00 && a < 0x3e00) { spg_io_w(m, a - 0x3d00, d); return; }
	if (a >= 0x3e00 && a < 0x3e04) { spg_dma_w(m, a - 0x3e00, d); return; }
	m->stats.unmapped_writes++;
}

uint16_t spg2xx_peek(const Spg2xx *m, uint32_t a)
{
	if (m->soc110)
		return spg110_peek(m, a);
	a &= 0x3fffff;
	if (a >= 0x4000) {
		if (m->xram && a >= m->xram_base)
			return m->xram[a - m->xram_base];
		return m->rom[(a & m->map_mask) & m->rom_mask];
	}
	if (a < 0x2800 || (a >= 0x2900 && a < 0x3000))
		return m->st.ram[a];
	if (a < 0x2900)
		return m->st.video.regs[a - 0x2800];
	if (a >= 0x3d00 && a < 0x3e00)
		return m->st.io.regs[a - 0x3d00];
	return 0;
}

/* ------------------------------------------------------- lazy audio ---
 * The SPU ticks every 384 cycles (70312.5 Hz). Ending a CPU slice at every tick cost more than
 * the ticks themselves on the console, so ticks are generated on demand, in the same order
 * relative to everything that can observe them:
 *  - a CPU access through the bus callbacks (any write: samples may come from RAM; any read
 *    outside ROM / work RAM): before an instruction that started at cycle s, the ticks at cycles
 *    <= s are generated - exactly the ticks that slicing at every tick had run before it;
 *  - any other event (the channel IRQ timers a tick may stop): pending ticks are generated
 *    first, ties kept in timer index order, then the event is checked again;
 *  - the end of the frame;
 *  - the only tick that changes CPU-visible state by itself (a beat reload raising the beat
 *    IRQ) stays a real event; an audio register write that brings it closer ends the slice. */

/* the CPU calls back before a direct RAM write once the next tick is due (see wr16) */
static void audio_sync_point(Spg2xx *m)
{
	const SpgTimer *t = &m->st.timers[SPG_EV_AUDIO];
	if (!m->lazy_audio || !m->in_slice || !t->active || !t->period) {
		m->cpu.sync_icount = INT32_MIN;
		return;
	}
	/* due when the instruction start cycle (now + slice_cycles - insn_icount) >= tick cycle */
	const int64_t v = (int64_t)(m->st.now >> 16) + (int64_t)m->slice_cycles - (int64_t)(t->next >> 16);
	m->cpu.sync_icount = v > INT32_MAX ? INT32_MAX : v < INT32_MIN ? INT32_MIN : (int32_t)v;
}

static uint64_t audio_due(const Spg2xx *m)
{
	const SpgTimer *t = &m->st.timers[SPG_EV_AUDIO];
	const uint32_t k = spg_audio_ticks_to_beat_irq(m);
	if (!t->active || !k)
		return UINT64_MAX;
	return t->next + (uint64_t)(k - 1) * t->period;
}

/* ticks at Q16 time < limit (or <= limit when inclusive) */
static void audio_catch_up(Spg2xx *m, uint64_t limit, int inclusive)
{
	SpgTimer *t = &m->st.timers[SPG_EV_AUDIO];
	m->in_catchup = 1;
	while (t->active && t->period && (t->next < limit || (inclusive && t->next == limit))) {
		t->next += t->period;
		spg_audio_tick(m);
	}
	m->in_catchup = 0;
}

void spg_audio_catch_up_now(Spg2xx *m)
{
	if (!m->lazy_audio || m->in_catchup || !m->in_slice)
		return;
	/* start cycle of the running instruction */
	const int64_t ahead = (int64_t)m->slice_cycles - m->cpu.insn_icount;
	const uint64_t sc = (m->st.now >> 16) + (uint64_t)(ahead > 0 ? ahead : 0);
	SpgTimer *t = &m->st.timers[SPG_EV_AUDIO];
	m->in_catchup = 1;
	while (t->active && t->period && (t->next >> 16) <= sc) {
		t->next += t->period;
		spg_audio_tick(m);
	}
	m->in_catchup = 0;
	audio_sync_point(m);
}

static void cpu_sync(void *ctx) { spg_audio_catch_up_now((Spg2xx *)ctx); }

/* end the running slice at Q16 time t if it lands inside it (spg_timer_start does the same) */
static void slice_limit(Spg2xx *m, uint64_t t)
{
	if (!m->in_slice)
		return;
	const uint64_t end_cycle = (m->st.now >> 16) + m->slice_cycles;
	const uint64_t ev_cycle = t >> 16;
	if (ev_cycle < end_cycle) {
		const uint32_t delta = (uint32_t)(end_cycle - ev_cycle);
		m->slice_cycles -= delta;
		m->cpu.s.icount -= (int32_t)delta;
		audio_sync_point(m);
	}
}

static uint16_t cpu_read(void *ctx, uint32_t a)
{
	Spg2xx *m = (Spg2xx *)ctx;
	spg_audio_catch_up_now(m);
	return spg2xx_read(m, a);
}

static void cpu_write(void *ctx, uint32_t a, uint16_t d)
{
	Spg2xx *m = (Spg2xx *)ctx;
	spg_audio_catch_up_now(m);
	spg2xx_write(m, a, d);
	if (m->lazy_audio && (a & 0x3fffff) >= 0x3000 && (a & 0x3fffff) < 0x3800) {
		const uint64_t due = audio_due(m);
		if (due != UINT64_MAX)
			slice_limit(m, due);
	}
}

/* ------------------------------------------------------------- setup --- */

void spg2xx_init(Spg2xx *m, const uint16_t *rom, uint32_t rom_words, uint32_t map_mask, const SpgBoardHooks *hooks)
{
	spg110_free_scratch(m);   /* a previous dump's (the struct is zeroed or initialised before) */
	memset(m, 0, sizeof(*m));
	m->rom = rom;
	uint32_t p2 = 1;
	while (p2 < rom_words)
		p2 <<= 1;
	m->rom_mask = p2 - 1;
	m->map_mask = map_mask;
	if (hooks)
		m->hooks = *hooks;
	/* SPG24X derives from unsp_device: u'nSP ISA 1.0 in MAME */
	unsp_init(&m->cpu, 10, m, cpu_read, cpu_write);
	m->lazy_audio = 1;
	/* ROM and work RAM reads have no side effect (spg2xx_read): the CPU reads them directly */
	unsp_set_fast_memory(&m->cpu, m->rom, m->map_mask & m->rom_mask, m->st.ram);
	m->cpu.fast_ram_w = m->st.ram;   /* spg2xx_write below 0x2800: a plain store */
	m->cpu.fast_rom_end = 0x400000;
	m->cpu.sync = cpu_sync;
	spg_renderer_init_tables(m);
	spg2xx_set_pal(m, 0);
	m->sprite_max = 256;
}

void spg2xx_reset(Spg2xx *m)
{
	memset(&m->st, 0, sizeof(m->st));
	memset(&m->stats, 0, sizeof(m->stats));
	m->st.sprite_limit = m->sprite_max;   /* spg24x_device: 256 sprites, spg28x_device: 64 */
	m->st.fiq_vector = 0xff;   /* spg2xx_device::device_reset */
	m->st.pal_flag = (uint16_t)(m->pal ? 1 : 0);   /* spg2xx_device::set_pal */
	m->in_slice = 0;
	spg_io_reset(m);
	if (m->soc110)
		spg110_video_reset(m);
	else
		spg_video_reset(m);
	spg_dma_reset(m);
	spg_audio_reset(m);
	unsp_reset(&m->cpu);
	/* first scanline event: line 0 at t=0 */
	m->st.timers[SPG_EV_SCANLINE].active = 1;
	m->ev_mask |= 1u << SPG_EV_SCANLINE;
	m->st.timers[SPG_EV_SCANLINE].next = 0;
	m->st.timers[SPG_EV_SCANLINE].period = 0;
	m->st.timers[SPG_EV_SCANLINE].pad = 0;
	memset(m->fb, 0, sizeof(m->fb));
	m->audio_raw_count = 0;
}

void spg2xx_set_xram(Spg2xx *m, uint16_t *xram, uint32_t base)
{
	m->xram = xram;
	m->xram_base = base;
	/* the CPU reads ROM directly only below the board RAM */
	m->cpu.fast_rom_end = xram ? base : 0x400000;
}

void spg2xx_set_sprite_max(Spg2xx *m, uint16_t n) { m->sprite_max = n; }

void spg2xx_set_pal(Spg2xx *m, int pal)
{
	m->pal = pal != 0;
	m->frame_cycles = pal ? SPG_CLOCK / 50u : SPG_FRAME_CYCLES;
	build_line_table(m);
}

void spg2xx_set_soc110(Spg2xx *m)
{
	m->soc110 = 1;
	/* work RAM is 0x0000-0x0fff only: the CPU accesses the rest through the bus (unsp_execute_ram1000) */
}

void spg2xx_post_load(Spg2xx *m)
{
	m->cpu.s = m->st.cpu;
	unsp_idle_forget(&m->cpu);
	m->st.video.lut_dirty = 1;
	m->in_slice = 0;
}

/* ------------------------------------------------------------ events --- */

static void scanline_event(Spg2xx *m, uint32_t line)
{
	m->st.line = line;
	if (line == 0) {
		/* end of vblank: screen_vblank(0) */
		m->st.next_line = 0;
		if (m->soc110)
			spg110_video_vblank(m, 0);
		else
			spg_video_vblank(m, 0);
	} else if (line == SPG_SCREEN_H) {
		/* start of vblank: the frame is complete, then screen_vblank(1) */
		spg_video_render_upto(m, SPG_SCREEN_H - 1);
		if (m->soc110)
			spg110_video_vblank(m, 1);
		else
			spg_video_vblank(m, 1);
	}
	SpgTimer *t = &m->st.timers[SPG_EV_SCANLINE];
	t->active = 1;
	m->ev_mask |= 1u << SPG_EV_SCANLINE;
	t->period = 0;
	t->pad = line + 1;
	if (line + 1 >= SPG_LINES) {
		t->pad = 0;
		t->next = m->st.frame_start + FRAME_Q16;
	} else {
		t->next = line_time(m, line + 1);
	}
}

static void fire(Spg2xx *m, int ev)
{
	SpgTimer *t = &m->st.timers[ev];
	const uint32_t param = t->pad;
	if (t->period)
		t->next += t->period;
	else {
		t->active = 0;
		m->ev_mask &= ~(1u << ev);
	}

	switch (ev) {
	case SPG_EV_SCANLINE: scanline_event(m, param); break;
	case SPG_EV_SCREENPOS:
		if (m->soc110)
			spg110_video_screenpos(m);
		else
			spg_video_screenpos(m);
		break;
	case SPG_EV_AUDIO: spg_audio_tick(m); break;
	default:
		if (ev == SPG110_EV_DMA && m->soc110)
			spg110_dma_done(m);
		else if (ev >= SPG_EV_CHIRQ0)
			spg_audio_chirq(m, ev - SPG_EV_CHIRQ0);
		else
			spg_io_event(m, ev);
		break;
	}
}

void spg2xx_run_frame(Spg2xx *m)
{
	const uint64_t frame_end = m->st.frame_start + FRAME_Q16;
	uint32_t cycles = 0;
	m->audio_raw_count = 0;
	m->stats.irqs_raised = 0;

	/* active timers as a bit mask (state loads and resets write the timers directly) */
	m->ev_mask = 0;
	for (int i = 0; i < SPG_EV_COUNT; i++)
		if (m->st.timers[i].active)
			m->ev_mask |= 1u << i;
	const int lazy = m->lazy_audio;
	for (;;) {
		uint64_t t = frame_end;
		int ev = -1;
		for (uint32_t bits = m->ev_mask; bits; bits &= bits - 1) {   /* ascending index: same choice as a full scan */
			const int i = __builtin_ctz(bits);
			const uint64_t next = (lazy && i == SPG_EV_AUDIO) ? audio_due(m) : m->st.timers[i].next;
			if (next < t) {
				t = next;
				ev = i;
			}
		}
		if (t > m->st.now) {
			const uint32_t run = (uint32_t)((t >> 16) - (m->st.now >> 16));
			if (run) {
				m->slice_cycles = run;
				m->in_slice = 1;
				audio_sync_point(m);
				if (m->soc110)
					unsp_execute_ram1000(&m->cpu, (int)run);
				else
					unsp_execute(&m->cpu, (int)run);
				m->in_slice = 0;
				m->cpu.sync_icount = INT32_MIN;
				cycles += m->slice_cycles;
				if (m->slice_cycles != run) {
					/* a timer armed during the slice ended it early: pick the next event again */
					m->st.now = SPG_Q16((m->st.now >> 16) + m->slice_cycles);
					continue;
				}
			}
			m->st.now = t;
		}
		if (lazy) {
			/* ticks before this event (or before the end of the frame) happen first */
			audio_catch_up(m, t, ev > SPG_EV_AUDIO);
			if (ev >= 0 && ev != SPG_EV_AUDIO && !(m->st.timers[ev].active && m->st.timers[ev].next == t))
				continue;   /* a tick stopped or moved it: pick again */
		}
		if (ev < 0)
			break;
		fire(m, ev);
	}
	m->st.frame_start = frame_end;
	m->st.frame++;
	m->stats.cycles = cycles;
	m->stats.audio_samples = m->audio_raw_count;
}
