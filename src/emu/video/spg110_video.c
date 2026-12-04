// license:BSD-3-Clause
// copyright-holders:David Haywood
/*****************************************************************************

    SunPlus SPG110-series SoC: memory map, video registers, video DMA,
    IRQs and scanline renderer.
    Port of MAME src/devices/machine/spg110.cpp (spg110_device::internal_map,
    IRQ routing) and src/devices/machine/spg110_video.cpp
    (spg110_video_device), MAME commit a914b3e2.

    MAME lists every SPG110 game as MACHINE_NOT_WORKING / imperfect graphics
    and sound: this port follows it, imperfections included.

    Storage: see the S110_* layout in spg2xx.h (video memory and registers
    live in parts of SpgState the SPG110 map does not use).

*****************************************************************************/
#include "../machine/spg2xx/spg2xx.h"

#include <stdlib.h>
#include <string.h>

#include "spg110_hsl.h"

#define R          (m->st.video.regs)
/* registers at their offset from 0x2000 */
#define TMAP0      0x10    /* 0x2010-0x2015: x scroll, y scroll, attributes, control, tile map, attribute map */
#define TMAP1      0x16
#define TILEBASE   0x20    /* 0x2020-0x2027 P_Segment0-7 */
#define TM_V       0x36
#define TM_H       0x37
#define DMA_DST    0x60
#define DMA_DSTSEG 0x61
#define DMA_DSTSTP 0x64
#define DMA_SRC    0x66
#define DMA_SRCSEG 0x67
#define DMA_SRCSTP 0x68
/* device state (no register there) */
#define BLK_EN     0xf0
#define BLK_FLAG   0xf1
#define DMA_EN     0xf2
#define DMA_FLAG   0xf3
#define VDO_EN     0xf4
#define VDO_FLAG   0xf5
#define DMA_BUSY   0xf6

/* ------------------------------------------------------ video memory --- */
/* spg110_video_device::map_video, word addresses (MAME's byte address / 2):
 *   0000-17ff RAM, 2000-20ff sprite tile, 2100-21ff sprite attr 1, 2200-22ff sprite attr 2,
 *   4000-40ff palette; anything else unmapped */

static inline uint16_t vram_r(const uint16_t *ram, uint32_t w)
{
	if (w < 0x1000) return ram[S110_VRAM_LO + w];
	if (w < 0x1800) return ram[S110_VRAM_HI + (w - 0x1000)];
	if (w >= 0x2000 && w < 0x2300) return ram[S110_SPRTILE + (w - 0x2000)];
	if (w >= 0x4000 && w < 0x4100) return ram[S110_PAL + (w - 0x4000)];
	return 0;
}

static inline void vram_w(Spg2xx *m, uint32_t w, uint16_t d)
{
	uint16_t *ram = m->st.ram;
	if (w < 0x1000) ram[S110_VRAM_LO + w] = d;
	else if (w < 0x1800) ram[S110_VRAM_HI + (w - 0x1000)] = d;
	else if (w >= 0x2000 && w < 0x2300) ram[S110_SPRTILE + (w - 0x2000)] = d;
	else if (w >= 0x4000 && w < 0x4100) ram[S110_PAL + (w - 0x4000)] = d;   /* palette_w: pens follow */
}

/* ---------------------------------------------------------- IRQs --- */

static void update_video_irqs(Spg2xx *m)
{
	const int on = (R[BLK_EN] && R[BLK_FLAG]) || (R[DMA_EN] && R[DMA_FLAG]) || (R[VDO_EN] && R[VDO_FLAG]);
	spg_irq(m, UNSP_IRQ0_LINE, on);   /* spg110_device::videoirq_w */
}

/* screen_device::time_until_pos(vpos, hpos) for a 320x262 screen */
static void update_raster_interrupt_timer(Spg2xx *m)
{
	if (R[TM_H] < 320 && R[TM_V] < 240) {
		const uint64_t frame_q = SPG_Q16(m->frame_cycles);
		const uint64_t now = spg_time(m);
		uint64_t target = m->st.frame_start + (frame_q * R[TM_V]) / SPG_LINES
			+ (frame_q * R[TM_H]) / ((uint64_t)SPG_LINES * SPG_SCREEN_W);
		while (target <= now)
			target += frame_q;
		spg_timer_start(m, SPG_EV_SCREENPOS, target - now, 0);
	} else {
		spg_timer_stop(m, SPG_EV_SCREENPOS);
	}
}

void spg110_video_screenpos(Spg2xx *m)
{
	R[VDO_FLAG] = 1;
	update_video_irqs(m);
	spg_video_render_upto(m, spg_vpos(m));
	update_raster_interrupt_timer(m);
}

void spg110_dma_done(Spg2xx *m)
{
	R[DMA_FLAG] = 1;
	R[DMA_BUSY] = 0;
	update_video_irqs(m);
}

void spg110_video_vblank(Spg2xx *m, int state)
{
	R[BLK_FLAG] = (uint16_t)(state != 0);
	update_video_irqs(m);
}

void spg110_video_reset(Spg2xx *m)
{
	memset(R, 0, sizeof(m->st.video.regs));
	R[TM_V] = 0xffff;
	R[TM_H] = 0xffff;
	spg_timer_stop(m, SPG_EV_SCREENPOS);
	spg_timer_stop(m, SPG110_EV_DMA);
}

/* screen hpos(): pixel of the current line */
static uint16_t screen_hpos(const Spg2xx *m)
{
	const uint64_t t = (spg_time(m) - m->st.frame_start) >> 16;   /* cycles into the frame */
	return (uint16_t)((t * SPG_LINES * SPG_SCREEN_W / m->frame_cycles) % SPG_SCREEN_W);
}

/* ---------------------------------------------------- video DMA --- */

static void dma_len_trigger(Spg2xx *m, uint16_t data)
{
	const int length = data & 0x1fff;
	R[DMA_FLAG] = 0;
	R[DMA_BUSY] = 1;
	update_video_irqs(m);

	uint32_t source = (uint32_t)R[DMA_SRC] | ((uint32_t)R[DMA_SRCSEG] << 16);
	uint32_t dest = R[DMA_DST];
	/* bits 0xc000 are 'DMABANK': palette transfers only use the bottom 8 bits of dest */
	if ((R[DMA_DST] & 0xc000) == 0x4000)
		dest &= 0x40ff;
	for (int i = 0; i < length; i++) {
		const uint16_t val = spg110_read(m, source & 0x3fffff);
		vram_w(m, dest, val);
		source += R[DMA_SRCSTP];
		dest += R[DMA_DSTSTP];
	}
	R[DMA_DSTSEG] = 0;
	R[DMA_SRCSEG] = 0;
	R[DMA_DST] = (uint16_t)dest;
	R[DMA_SRC] = (uint16_t)source;
	spg_timer_start(m, SPG110_EV_DMA, SPG_Q16(SPG_CLOCK / 50000u), 0);   /* attotime::from_usec(20) */
}

/* 0x2063 P_DMA_control: IRQ enables / flags, DMA busy */
static uint16_t ctrl_2063_r(Spg2xx *m)
{
	uint16_t ret = 0x0200 | 0x0400;   /* readS, wrtS */
	if (R[DMA_EN]) ret |= 0x0001;
	if (R[DMA_FLAG]) ret |= 0x0002;
	if (R[BLK_EN]) ret |= 0x0004;
	if (R[BLK_FLAG]) ret |= 0x0008;
	if (R[VDO_EN]) ret |= 0x0010;
	if (R[VDO_FLAG]) ret |= 0x0020;
	if (R[DMA_BUSY]) ret |= 0x0800;
	return ret;
}

static void ctrl_2063_w(Spg2xx *m, uint16_t data)
{
	R[DMA_EN] = data & 0x01;
	R[BLK_EN] = (data & 0x04) != 0;
	R[VDO_EN] = (data & 0x10) != 0;
	if (data & 0x02) R[DMA_FLAG] = 0;
	if (data & 0x08) R[BLK_FLAG] = 0;
	if (data & 0x20) R[VDO_FLAG] = 0;
	update_video_irqs(m);
}

/* ---------------------------------------------------- registers --- */
/* reads of write-only registers give 0 (MAME's unmap value) */

uint16_t spg110_video_r(Spg2xx *m, uint32_t o)
{
	if (o >= 0x10 && o < 0x1c) return R[o];
	switch (o) {
	case 0x37: return screen_hpos(m);              /* irq_tm_h_2037_r */
	case 0x62: return 0x1fff;                      /* dma_len_status_2062_r */
	case 0x63: return ctrl_2063_r(m);
	case 0x65: return vram_r(m->st.ram, R[DMA_DST]);   /* dma_manual_2065_r */
	case 0x68: return R[DMA_SRCSTP];
	default: return 0;                             /* 2028, 2029, 2042 return 0; write-only ones unmapped */
	}
}

static void tilemap_write_regs(Spg2xx *m, int base, int regno, uint16_t data)
{
	switch (regno) {
	case 0: R[base] = data & 0x01ff; break;        /* X scroll */
	case 1: R[base + 1] = data & 0x00ff; break;    /* Y scroll */
	default: R[base + regno] = data; break;        /* attributes, control, tile map, attribute map */
	}
}

void spg110_video_w(Spg2xx *m, uint32_t o, uint16_t data)
{
	if (o >= TMAP0 && o < TMAP1) { tilemap_write_regs(m, TMAP0, (int)(o - TMAP0), data); return; }
	if (o >= TMAP1 && o < TMAP1 + 6) { tilemap_write_regs(m, TMAP1, (int)(o - TMAP1), data); return; }
	if (o >= TILEBASE && o < TILEBASE + 8) { R[o] = data; return; }
	switch (o) {
	case 0x36: R[TM_V] = data & 0x1ff; update_raster_interrupt_timer(m); break;
	case 0x37: R[TM_H] = data & 0x1ff; update_raster_interrupt_timer(m); break;
	case 0x60: R[DMA_DST] = data; break;
	case 0x61: R[DMA_DSTSEG] = data; break;
	case 0x62: dma_len_trigger(m, data); break;
	case 0x63: ctrl_2063_w(m, data); break;
	case 0x64: R[DMA_DSTSTP] = data; break;
	case 0x65: vram_w(m, R[DMA_DST], data); break;   /* dma_manual_2065_w */
	case 0x66: R[DMA_SRC] = data; break;
	case 0x67: R[DMA_SRCSEG] = data; break;
	case 0x68: R[DMA_SRCSTP] = data; break;
	default: break;   /* 201c, 2028, 2029, 2031-2035, 2039, 203c, 203d, 2042, 2045: logged only by MAME */
	}
}

/* ------------------------------------------------------ memory map --- */
/* spg110_device::internal_map + spg110_game_state::mem_map (ROM from 0x4000) */

static int video_mapped(uint32_t o)
{
	return (o >= 0x10 && o < 0x1d) || (o >= 0x20 && o < 0x2a) || (o >= 0x31 && o < 0x38) || o == 0x39
		|| o == 0x3c || o == 0x3d || o == 0x42 || o == 0x45 || (o >= 0x60 && o < 0x69);
}

uint16_t spg110_read(Spg2xx *m, uint32_t a)
{
	a &= 0x3fffff;
	if (a >= 0x4000) {
		if (m->xram && a >= m->xram_base)
			return m->xram[a - m->xram_base];
		return m->rom[(a & m->map_mask) & m->rom_mask];
	}
	if (a < 0x1000)
		return m->st.ram[a];
	if (a >= 0x2000 && a < 0x2100) {
		const uint32_t o = a - 0x2000;
		if (o >= 0x50 && o < 0x60)
			return m->st.ram[a];               /* P_Trptcolor0-15 (palctrlram) */
		if (video_mapped(o))
			return spg110_video_r(m, o);
	} else if (a >= 0x2100 && a < 0x2300) {
		return m->st.ram[a];                   /* row scroll / horizontal compression tables */
	} else if (a >= 0x3000 && a < 0x3080) {
		return spg_audio_r(m, a - 0x3000);
	} else if (a >= 0x3080 && a < 0x3100) {
		return m->st.ram[a];
	} else if (a >= 0x3100 && a < 0x3110) {
		return spg_audio_ctrl_r(m, a - 0x3100);
	} else if (a >= 0x3200 && a < 0x3230) {
		return spg_io_r(m, a - 0x3200);
	}
	m->stats.unmapped_reads++;
	return 0;
}

void spg110_write(Spg2xx *m, uint32_t a, uint16_t d)
{
	a &= 0x3fffff;
	if (a >= 0x4000) {
		if (m->xram && a >= m->xram_base) {
			if (m->xram[a - m->xram_base] != d) {
				m->xram_dirty = 1;
				m->xram_gen++;
			}
			m->xram[a - m->xram_base] = d;
			return;
		}
		m->stats.unmapped_writes++;
		return;
	}
	if (a < 0x1000) { m->st.ram[a] = d; return; }
	if (a >= 0x2000 && a < 0x2100) {
		const uint32_t o = a - 0x2000;
		if (o >= 0x50 && o < 0x60) { m->st.ram[a] = d; return; }   /* transparent_color_205x_w */
		if (video_mapped(o)) { spg110_video_w(m, o, d); return; }
	} else if (a >= 0x2100 && a < 0x2300) {
		m->st.ram[a] = d; return;
	} else if (a >= 0x3000 && a < 0x3080) {
		spg_audio_w(m, a - 0x3000, d); return;
	} else if (a >= 0x3080 && a < 0x3100) {
		m->st.ram[a] = d; return;
	} else if (a >= 0x3100 && a < 0x3110) {
		spg_audio_ctrl_w(m, a - 0x3100, d); return;
	} else if (a >= 0x3200 && a < 0x3230) {
		spg_io_w(m, a - 0x3200, d); return;
	}
	m->stats.unmapped_writes++;
}

uint16_t spg110_peek(const Spg2xx *m, uint32_t a)
{
	a &= 0x3fffff;
	if (a >= 0x4000) {
		if (m->xram && a >= m->xram_base)
			return m->xram[a - m->xram_base];
		return m->rom[(a & m->map_mask) & m->rom_mask];
	}
	if (a < 0x1000 || (a >= 0x2050 && a < 0x2060) || (a >= 0x2100 && a < 0x2300) || (a >= 0x3080 && a < 0x3100))
		return m->st.ram[a];
	if (a >= 0x2010 && a < 0x201c)
		return m->st.video.regs[a - 0x2000];
	if (a >= 0x3200 && a < 0x3230)
		return m->st.io.regs[a - 0x3200];
	return 0;
}

/* -------------------------------------------------------- renderer --- */
/* spg110_video_device::screen_update / draw_page / draw_sprite / draw, drawing whole lines.
 * The tile data is read from the CPU space without side effects (spg110_peek). */

/* hsl_to_rgb (float maths as in MAME) */
static uint32_t hsl_to_rgba(uint16_t hsl)
{
	int h = hsl & 127;
	const int s = (hsl >> 7) & 7;
	const int l = hsl >> 10;
	if (h >= 88)
		h -= 88;
	const float *ci = s_spg110_hsl[h][s];
	uint32_t c[3];
	for (int k = 0; k < 3; k++) {
		/* MAME: int(i + l*s + 0.5) with float i, s and a double 0.5 */
		const int v = (int)((double)(ci[k * 2] + (float)l * ci[k * 2 + 1]) + 0.5);
		c[k] = v < 0 ? 0u : v > 255 ? 255u : (uint32_t)v;
	}
	return 0xff000000u | (c[2] << 16) | (c[1] << 8) | c[0];
}

static void update_pens(Spg2xx *m)
{
	const uint16_t *pal = &m->st.ram[S110_PAL];
	if (m->pens110_valid && !memcmp(m->pens110_pal, pal, sizeof(m->pens110_pal)))
		return;
	for (int i = 0; i < 256; i++)
		if (!m->pens110_valid || m->pens110_pal[i] != pal[i])
			m->pens110[i] = hsl_to_rgba(pal[i]);
	memcpy(m->pens110_pal, pal, sizeof(m->pens110_pal));
	m->pens110_valid = 1;
}

/* Drawing state of one batch of lines (RAM and registers are constant inside it) */
typedef struct {
	Spg2xx *m;
	uint32_t *row;            /* the scanline's pixels */
	const uint16_t *rom;
	uint32_t rom_mask;        /* board decode and ROM size masks combined */
	uint32_t rom_end;         /* direct ROM reads for 0x4000 <= address < rom_end (board RAM above) */
	uint32_t px[256];         /* pen colour, 0 = transparent (P_Trptcolor0-15); pens are never 0 */
} Ctx110;

/* program space word without side effects (MAME reads it with space.read_word) */
static inline uint16_t gfx_word(const Ctx110 *X, uint32_t a)
{
	a &= 0x3fffff;
	if (a >= 0x4000 && a < X->rom_end)
		return X->rom[a & X->rom_mask];
	return spg110_peek(X->m, a);
}

/* fast path of draw: the whole span on screen and its words in ROM. MAME's bit reader takes the
 * pixels most significant bits first, so with nc dividing 16 each word holds 16 / nc whole pixels */
static inline __attribute__((always_inline)) void draw_span(uint32_t *dst, const uint16_t *src, const uint32_t *px,
	uint32_t palette_offset, int32_t w, int flip_x, const uint32_t nc)
{
	const uint32_t per = 16 / nc, mask = (1u << nc) - 1;
	int32_t i = 0;
	while (i < w) {
		const uint32_t word = *src++;
		for (uint32_t k = 0; k < per; k++, i++) {
			const uint8_t pennum = (uint8_t)(palette_offset + ((word >> (16 - nc * (k + 1))) & mask));
			const uint32_t v = px[pennum];
			if (v)
				dst[flip_x ? (w - 1 - i) : i] = v;
		}
	}
}

/* 6 bits per pixel: 3 words hold 8 pixels (spans are 8, 16, 32 or 64 pixels wide) */
static inline void draw_span6(uint32_t *dst, const uint16_t *src, const uint32_t *px, uint32_t palette_offset,
	int32_t w, int flip_x)
{
	for (int32_t i = 0; i < w; i += 8, src += 3) {
		const uint64_t g = ((uint64_t)src[0] << 32) | ((uint32_t)src[1] << 16) | src[2];
		for (int k = 0; k < 8; k++) {
			const uint8_t pennum = (uint8_t)(palette_offset + (uint32_t)((g >> (42 - 6 * k)) & 0x3f));
			const uint32_t v = px[pennum];
			if (v)
				dst[flip_x ? (w - 1 - (i + k)) : (i + k)] = v;
		}
	}
}

/* spg110_video_device::draw */
static void draw(const Ctx110 *X, int flip_x, uint32_t line, uint32_t xoff, uint32_t yoff, uint32_t bitmap_addr,
	uint16_t tile, uint32_t yflipmask, uint8_t pal, int32_t h, int32_t w, uint8_t bpp)
{
	const uint32_t nc = ((uint32_t)bpp + 1) << 1;
	uint32_t palette_offset = bpp == 3 ? 0 : pal;
	palette_offset <<= 4;
	const uint32_t bits_per_row = nc * (uint32_t)w / 16;
	const uint32_t words_per_tile = bits_per_row * (uint32_t)h;
	uint32_t a = bitmap_addr + words_per_tile * tile + bits_per_row * (line ^ yflipmask);
	uint32_t bits = 0, nbits = 0;

	int yy = (int)((yoff + line) & 0x1ff);
	if (yy >= 0x01c0)
		yy -= 0x0200;
	if (yy >= SPG_SCREEN_H || yy < 0)   /* MAME: yy > 240 (row 240 is outside its 320x240 buffer) */
		return;

	uint32_t *row = X->row;
	const uint32_t *px = X->px;

	int xs = (int)(xoff & 0x01ff);
	if (xs >= 0x01c0)
		xs -= 0x0200;
	const uint32_t a0 = a & 0x3fffff;
	if (xs >= 0 && xs + w <= SPG_SCREEN_W && a0 >= 0x4000 && a0 + bits_per_row <= X->rom_end
		&& (a0 & X->rom_mask) + bits_per_row - 1 == ((a0 + bits_per_row - 1) & X->rom_mask)) {
		const uint16_t *src = &X->rom[a0 & X->rom_mask];
		uint32_t *dst = row + xs;
		switch (nc) {
		case 2: draw_span(dst, src, px, palette_offset, w, flip_x, 2); break;
		case 4: draw_span(dst, src, px, palette_offset, w, flip_x, 4); break;
		case 6: draw_span6(dst, src, px, palette_offset, w, flip_x); break;
		default: draw_span(dst, src, px, palette_offset, w, flip_x, 8); break;
		}
		return;
	}

	for (int32_t i = 0; i < w; i++) {
		bits <<= nc;
		if (nbits < nc) {
			bits |= (uint32_t)gfx_word(X, a++) << (nc - nbits);
			nbits += 16;
		}
		nbits -= nc;
		const uint8_t pennum = (uint8_t)(palette_offset + (bits >> 16));
		bits &= 0xffff;
		int xx = (int)((xoff + (uint32_t)(flip_x ? (w - 1 - i) : i)) & 0x01ff);
		if (xx >= 0x01c0)
			xx -= 0x0200;
		if (xx >= 0 && xx < SPG_SCREEN_W) {
			const uint32_t v = px[pennum];
			if (v)
				row[xx] = v;
		}
	}
}

/* draw_page, split in two: the tiles of the line are decoded once, then drawn in each priority pass */
typedef struct {
	uint16_t tile;
	uint8_t pal, pri, flip_x, bpp;
	uint16_t xx;
	uint32_t yflipmask;
} TileRef;

typedef struct {
	int count;
	uint8_t primask;          /* priorities present */
	uint8_t bpp;
	uint32_t tile_w, tile_h, tile_scanline, yy;
	TileRef t[64];
} PageLine;

static void page_decode(const Ctx110 *X, uint32_t scanline, const uint16_t *regs, PageLine *P)
{
	const uint32_t xscroll = regs[0], yscroll = regs[1], attr = regs[2], ctrl = regs[3];
	const uint32_t tilemap = regs[4], palette_map = regs[5];
	const uint16_t *ram = X->m->st.ram;
	P->count = 0;
	P->primask = 0;
	if (!(ctrl & 0x0008))   /* PAGE_ENABLE_MASK */
		return;
	const uint8_t bpp = attr & 0x0003;
	const uint32_t tile_w = 8u << ((attr & 0x0030) >> 4);
	const uint32_t tile_h = 8u << ((attr & 0x00c0) >> 6);
	uint8_t pal = (attr & 0x0f00) >> 8;
	uint8_t pri = (attr & 0x3000) >> 12;
	const uint32_t tile_count_x = 512 / tile_w;
	const uint32_t bitmap_y = (scanline + yscroll) & 0xff;
	const uint32_t y0 = bitmap_y / tile_h;
	uint32_t tile_address = tile_count_x * y0;
	P->bpp = bpp;
	P->tile_w = tile_w;
	P->tile_h = tile_h;
	P->tile_scanline = bitmap_y % tile_h;
	P->yy = ((tile_h * y0 - yscroll + 0x10) & 0xff) - 0x10;

	for (uint32_t x0 = 0; x0 < tile_count_x; x0++, tile_address++) {
		const uint16_t tile = (ctrl & 0x0004) ? vram_r(ram, tilemap) : vram_r(ram, tilemap + tile_address);   /* wallpaper */
		if (!tile)
			continue;
		int flip_x = 0, flip_y = 0;
		if (!(ctrl & 0x0002)) {   /* 'regset': per-tile attribute bytes */
			/* read_word(palette_map * 2 + tile_address) on a 16-bit space: the aligned word */
			uint16_t extra = vram_r(ram, (palette_map * 2 + tile_address) >> 1);
			extra = (x0 & 1) ? (extra & 0x00ff) : ((extra & 0xff00) >> 8);
			pal = extra & 0x0f;
			pri = (extra & 0x30) >> 4;
			flip_x = (extra & 0x40) != 0;
			flip_y = (extra & 0x80) != 0;
		}
		TileRef *t = &P->t[P->count++];
		t->tile = tile;
		t->pal = pal;
		t->pri = pri;
		t->flip_x = (uint8_t)flip_x;
		t->xx = (uint16_t)((tile_w * x0 - xscroll) & 0x1ff);
		t->yflipmask = flip_y ? tile_h - 1 : 0;
		P->primask |= (uint8_t)(1u << pri);
	}
}

static void page_draw(const Ctx110 *X, const PageLine *P, int priority, uint32_t bitmap_addr)
{
	if (!(P->primask & (1u << priority)))
		return;
	for (int k = 0; k < P->count; k++) {
		const TileRef *t = &P->t[k];
		if (t->pri == priority)
			draw(X, t->flip_x, P->tile_scanline, t->xx, P->yy, bitmap_addr, t->tile, t->yflipmask, t->pal,
				(int32_t)P->tile_h, (int32_t)P->tile_w, P->bpp);
	}
}

/* draw_sprite: attributes decoded once per batch, sprites listed per priority in index order */
typedef struct {
	uint16_t tile;
	uint8_t flip_x, bpp, pal, pad;
	uint16_t x, y;
	uint32_t h, w, yflipmask;
} Sprite110;

typedef struct {
	int count[4];
	Sprite110 s[4][256];
} SpriteLists;

static void sprites_decode(const Ctx110 *X, SpriteLists *L)
{
	const uint16_t *ram = X->m->st.ram;
	L->count[0] = L->count[1] = L->count[2] = L->count[3] = 0;
	for (uint32_t n = 0; n < 256; n++) {
		const uint16_t tile = ram[S110_SPRTILE + n];
		if (!tile)
			continue;
		const uint16_t attr1 = ram[S110_SPRATTR1 + n];
		const uint16_t attr2 = ram[S110_SPRATTR2 + n];
		int x = (attr1 >> 8) & 0xff;
		int y = attr1 & 0xff;
		const uint8_t pri = (attr2 & 0x3000) >> 12;
		if (!(attr2 & 0x4000)) x += 0x100;
		if (!(attr2 & 0x8000)) y += 0x100;
		const uint32_t h = 8u << ((attr2 & 0x00c0) >> 6);
		const uint32_t w = 8u << ((attr2 & 0x0030) >> 4);
		y = 0x1ff - y - 128 + 1;
		x = x - 128 + 32;
		x -= (int)(w / 2);
		y -= (int)(h / 2);
		Sprite110 *s = &L->s[pri][L->count[pri]++];
		s->tile = tile;
		s->x = (uint16_t)(x & 0x01ff);
		s->y = (uint16_t)(y & 0x01ff);
		s->h = h;
		s->w = w;
		s->flip_x = (attr2 & 0x0004) != 0;
		s->yflipmask = (attr2 & 0x0008) ? h - 1 : 0;
		s->bpp = attr2 & 0x0003;
		s->pal = (attr2 & 0x0f00) >> 8;
	}
}

static void sprites_draw(const Ctx110 *X, const SpriteLists *L, uint32_t scanline, int priority, uint32_t bitmap_addr)
{
	for (int k = 0; k < L->count[priority]; k++) {
		const Sprite110 *s = &L->s[priority][k];
		/* tile_line = (scanline - y) % h with h a power of two; the line must be the sprite's own */
		const uint32_t tile_line = (scanline - s->y) & (s->h - 1);
		const uint32_t test_y = (s->y + tile_line) & 0x1ff;
		if (test_y != scanline)   /* also when test_y >= 0x1c0 (negative in MAME): scanline < 240 */
			continue;
		draw(X, s->flip_x, tile_line, s->x, s->y, bitmap_addr, s->tile, s->yflipmask, s->pal,
			(int32_t)s->h, (int32_t)s->w, s->bpp);
	}
}

struct Spg110Scratch {     /* per drawing context (Spg2xx::r110), allocated at its first batch */
	Ctx110 X;
	SpriteLists S;
	PageLine P0, P1;
};

void spg110_free_scratch(Spg2xx *m)
{
	free(m->r110);
	m->r110 = NULL;
}

void spg110_draw_range(Spg2xx *m, int from, int to)
{
	if (!m->r110 && !(m->r110 = (struct Spg110Scratch *)calloc(1, sizeof(struct Spg110Scratch))))
		return;
	update_pens(m);
	Ctx110 *const pX = &m->r110->X;
	SpriteLists *const pS = &m->r110->S;
	PageLine *const pP0 = &m->r110->P0, *const pP1 = &m->r110->P1;
#define X (*pX)
#define S (*pS)
#define P0 (*pP0)
#define P1 (*pP1)
	X.m = m;
	X.rom = m->rom;
	X.rom_mask = m->map_mask & m->rom_mask;
	X.rom_end = m->xram ? m->xram_base : 0x400000u;
	const uint16_t *palctrl = &m->st.ram[0x2050];
	for (int p = 0; p < 256; p++) {
		const uint16_t transmap = palctrl[(p & 0xf0) >> 4];
		const int trans = (transmap & 0x10) && (p & 0x0f) == (transmap & 0x0f);
		X.px[p] = trans ? 0 : m->pens110[p];
	}
	sprites_decode(&X, &S);
	/* m_tilebase[0] for both layers and the sprites */
	const uint32_t bitmap_addr = 0x40u * m->st.video.regs[TILEBASE];
	const uint32_t bg = m->pens110[0];
	for (int scanline = from; scanline <= to; scanline++) {
		X.row = m->fb_target ? m->fb_target + (size_t)scanline * m->fb_stride : &m->fb[scanline * SPG_SCREEN_W];
		for (int x = 0; x < SPG_SCREEN_W; x++)
			X.row[x] = bg;
		page_decode(&X, (uint32_t)scanline, &m->st.video.regs[TMAP0], &P0);
		page_decode(&X, (uint32_t)scanline, &m->st.video.regs[TMAP1], &P1);
		for (int i = 0; i < 4; i++) {
			page_draw(&X, &P0, i, bitmap_addr);
			page_draw(&X, &P1, i, bitmap_addr);
			sprites_draw(&X, &S, (uint32_t)scanline, i, bitmap_addr);
		}
	}
#undef X
#undef S
#undef P0
#undef P1
}
