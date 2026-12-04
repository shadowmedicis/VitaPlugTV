// license:BSD-3-Clause
// copyright-holders:David Haywood, Ryan Holtz
/*****************************************************************************

    SunPlus SPG2xx video rendering (tile pages, linemap/bitmap mode, sprites,
    blending, vertical compression, saturation and fade).
    Port of MAME src/devices/machine/spg_renderer.cpp (spg_renderer_device)
    and the per-scanline loop of spg2xx_video_device::screen_update().

    Output: 320x240 RGBA8888 (R in the lowest byte, alpha 0xff).

*****************************************************************************/
#include "../machine/spg2xx/spg2xx.h"

#include <math.h>
#include <string.h>

#define V (m->st.video)

/* spg2xx_peek with the ROM / work RAM cases inlined (the renderer reads every pixel through it) */
static inline uint16_t rdw(const Spg2xx *m, uint32_t a)
{
	a &= 0x3fffff;
	if (a >= 0x4000 && !(m->xram && a >= m->xram_base))
		return m->rom[(a & m->map_mask) & m->rom_mask];
	if (a < 0x2800)
		return m->st.ram[a];
	return spg2xx_peek(m, a);
}

static inline uint32_t pack(uint32_t r, uint32_t g, uint32_t b) { return 0xff000000u | (b << 16) | (g << 8) | r; }

void spg_renderer_init_tables(Spg2xx *m)
{
	uint8_t rgb5_to_rgb8[32];
	for (uint8_t i = 0; i < 32; i++)
		rgb5_to_rgb8[i] = (uint8_t)((i << 3) | (i >> 2));
	for (uint32_t i = 0; i < 0x8000; i++)
		m->lut_base[i] = pack(rgb5_to_rgb8[(i >> 10) & 0x1f], rgb5_to_rgb8[(i >> 5) & 0x1f], rgb5_to_rgb8[i & 0x1f]);
}

void spg_renderer_reset(Spg2xx *m)
{
	V.r1c = 0x0000;
	V.r1d = 0x0000;
	V.r1e = 0x0000;
	V.r2a = 0x0000;
	V.r30 = 0x0000;
	V.r3c = 0x0020;
	V.r42 = 0x0001;
	for (int i = 0; i < 480; i++)
		V.ycmp_table[i] = 0xffffffffu;
	V.lut_dirty = 1;
}

/* "this builds up a line table for the vcmp effect, this is not correct when step is used" */
void spg_renderer_update_vcmp(Spg2xx *m)
{
	int currentline = 0;
	int step = V.r1e & 0xff;
	if (step & 0x80)
		step = step - 0x100;
	int current_inc_value = (V.r1c << 4);
	int counter = 0;
	for (int i = 0; i < 480; i++) {
		if (i < V.r1d) {
			V.ycmp_table[i] = 0xffffffffu;
		} else {
			if ((currentline >= 0) && (currentline < 256))
				V.ycmp_table[i] = (uint32_t)currentline;
			counter += current_inc_value;
			while (counter >= (0x20 << 4)) {
				currentline++;
				current_inc_value += step;
				counter -= (0x20 << 4);
			}
		}
	}
}

static void update_palette_lookup(Spg2xx *m)
{
	if (!V.lut_dirty)
		return;
	const float s_u8_to_float = 1.0f / 255.0f;
	const float s_gray_r = 0.299f, s_gray_g = 0.587f, s_gray_b = 0.114f;
	const float sat_adjust = (0xff - (V.r3c & 0x00ff)) / (float)(0xff - 0x20);
	const uint16_t fade_offset = V.r30;
	for (uint32_t i = 0; i < 0x8000; i++) {
		uint32_t src = m->lut_base[i];
		uint32_t r = src & 0xff, g = (src >> 8) & 0xff, b = (src >> 16) & 0xff;
		if ((V.r3c & 0x00ff) != 0x0020) { /* apply saturation */
			const float src_r = r * s_u8_to_float, src_g = g * s_u8_to_float, src_b = b * s_u8_to_float;
			const float luma = src_r * s_gray_r + src_g * s_gray_g + src_b * s_gray_b;
			const int ir = (int)floorf((luma + (src_r - luma) * sat_adjust) * 255.0f);
			const int ig = (int)floorf((luma + (src_g - luma) * sat_adjust) * 255.0f);
			const int ib = (int)floorf((luma + (src_b - luma) * sat_adjust) * 255.0f);
			r = ir > 255 ? 255 : (ir < 0 ? 0 : (uint32_t)ir);
			g = ig > 255 ? 255 : (ig < 0 ? 0 : (uint32_t)ig);
			b = ib > 255 ? 255 : (ib < 0 ? 0 : (uint32_t)ib);
		}
		if (fade_offset != 0) { /* apply fade */
			const uint8_t nr = (uint8_t)(r - fade_offset), ng = (uint8_t)(g - fade_offset), nb = (uint8_t)(b - fade_offset);
			r = nr > r ? 0 : nr;
			g = ng > g ? 0 : ng;
			b = nb > b ? 0 : nb;
		}
		m->lut[i] = pack(r, g, b);
	}
	V.lut_dirty = 0;
}

static inline uint8_t mix_channel(uint8_t bottom, uint8_t top, uint8_t alpha)
{
	return (uint8_t)(((0x20 - alpha) * bottom + alpha * top) >> 5);
}

static void draw_tilestrip(Spg2xx *m, uint32_t screenwidth, uint32_t drawwidthmask, int blend, int flip_x,
	uint32_t tile_h, uint32_t tile_w, uint32_t tilegfxdata_addr, uint32_t tile, uint32_t tile_scanline, int drawx,
	int flip_y, uint32_t palette_offset, uint32_t nc_bpp, uint32_t bits_per_row, uint32_t words_per_tile, uint8_t blendlevel)
{
	const uint16_t *paletteram = &m->st.ram[0x2b00];
	uint16_t *linebuf = m->linebuf;
	const uint32_t yflipmask = flip_y ? tile_h - 1 : 0;
	uint32_t a = tilegfxdata_addr + words_per_tile * tile + bits_per_row * (tile_scanline ^ yflipmask);
	uint32_t bits = 0;
	uint32_t nbits = 0;
	if (!flip_x && !blend && drawx >= 0 && drawx + (int)tile_w <= (int)screenwidth && screenwidth <= drawwidthmask + 1) {
		/* common case: whole strip on screen, no wrap, no flip, no blend (same pixels, fewer tests) */
		uint16_t *out = linebuf + drawx;
		for (uint32_t i = 0; i < tile_w; i++) {
			bits <<= nc_bpp;
			if (nbits < nc_bpp) {
				uint16_t b = rdw(m, a++);
				b = (uint16_t)((b << 8) | (b >> 8));
				bits |= (uint32_t)b << (nc_bpp - nbits);
				nbits += 16;
			}
			nbits -= nc_bpp;
			const uint16_t rgb = paletteram[(palette_offset + (bits >> 16)) & 0xff];
			bits &= 0xffff;
			if (!(rgb & 0x8000))
				out[i] = rgb;
		}
		return;
	}
	for (int32_t i = 0; i < (int32_t)tile_w; i++) {
		const int32_t x = flip_x ? (int32_t)(tile_w - 1) - i : i;
		const int realdrawpos = (drawx + x) & (int)drawwidthmask;
		bits <<= nc_bpp;
		if (nbits < nc_bpp) {
			uint16_t b = rdw(m, a++);
			b = (uint16_t)((b << 8) | (b >> 8));
			bits |= (uint32_t)b << (nc_bpp - nbits);
			nbits += 16;
		}
		nbits -= nc_bpp;
		const uint32_t pal = palette_offset + (bits >> 16);
		bits &= 0xffff;
		if (realdrawpos >= 0 && realdrawpos < (int)screenwidth) {
			const uint16_t rgb = paletteram[pal & 0xff];
			if (!(rgb & 0x8000)) {
				if (blend && !(linebuf[realdrawpos] & 0x8000)) {
					const uint16_t lb = linebuf[realdrawpos];
					linebuf[realdrawpos] = (uint16_t)((mix_channel((lb >> 10) & 0x1f, (rgb >> 10) & 0x1f, blendlevel) << 10) |
						(mix_channel((lb >> 5) & 0x1f, (rgb >> 5) & 0x1f, blendlevel) << 5) |
						(mix_channel(lb & 0x1f, rgb & 0x1f, blendlevel) << 0));
				} else {
					linebuf[realdrawpos] = rgb;
				}
			}
		}
	}
}

static void draw_linemap(Spg2xx *m, uint32_t scanline, uint32_t tilegfxdata_addr, const uint16_t *scrollregs, const uint16_t *tilemapregs)
{
	(void)tilegfxdata_addr;
	if (scanline >= 240)
		return;
	const uint16_t *paletteram = &m->st.ram[0x2b00];
	const uint32_t tilemap = tilemapregs[2];
	const uint32_t palette_map = tilemapregs[3];
	const uint32_t yscroll = scrollregs[1];
	const int realline = (int)((scanline + yscroll) & 0xff);
	const uint32_t tile = rdw(m, tilemap + realline);
	uint16_t palette = rdw(m, palette_map + realline / 2);
	if (scanline & 1)
		palette >>= 8;
	else
		palette &= 0x00ff;
	uint32_t sourcebase = tile | ((uint32_t)palette << 16);
	const uint32_t ctrl = tilemapregs[1];
	if (ctrl & 0x80) { /* HiColor mode */
		for (int i = 0; i < 320; i++) {
			const uint16_t data = rdw(m, sourcebase + i);
			if (!(data & 0x8000))
				m->linebuf[i] = data & 0x7fff;
		}
	} else {
		const uint32_t attr = tilemapregs[0];
		const uint32_t nc_bpp = ((attr & 3) + 1) << 1;
		uint32_t palette_offset = (attr & 0x0f00) >> 4;
		palette_offset >>= nc_bpp;
		palette_offset <<= nc_bpp;
		uint32_t bits = 0, nbits = 0;
		for (int i = 0; i < 320; i++) {
			bits <<= nc_bpp;
			if (nbits < nc_bpp) {
				uint16_t b = rdw(m, sourcebase++);
				b = (uint16_t)((b << 8) | (b >> 8));
				bits |= (uint32_t)b << (nc_bpp - nbits);
				nbits += 16;
			}
			nbits -= nc_bpp;
			const uint32_t pal = palette_offset + (bits >> 16);
			bits &= 0xffff;
			const uint16_t rgb = paletteram[pal & 0xff];
			if (!(rgb & 0x8000))
				m->linebuf[i] = rgb;
		}
	}
}

static const uint8_t s_blend_levels[4] = { 0x08, 0x10, 0x18, 0x20 };

static void draw_page(Spg2xx *m, uint32_t scanline, int priority, uint16_t tilegfxdata_addr,
	const uint16_t *scrollregs, const uint16_t *tilemapregs)
{
	const uint32_t attr = tilemapregs[0];
	const uint32_t ctrl = tilemapregs[1];
	if (!(ctrl & 0x0008))
		return;
	if ((int)((attr & 0x3000) >> 12) != priority)
		return;

	const uint32_t tilegfxdata_addr_full = (uint32_t)tilegfxdata_addr * 0x40;
	if (ctrl & 0x0001) { /* Bitmap / Linemap mode */
		draw_linemap(m, scanline, tilegfxdata_addr_full, scrollregs, tilemapregs);
		return;
	}

	uint32_t logical_scanline = scanline;
	if (ctrl & 0x0040) { /* vertical compression */
		logical_scanline = V.ycmp_table[scanline];
		if (logical_scanline == 0xffffffffu)
			return;
	}

	const uint32_t total_width = 512;
	const uint32_t y_mask = 0x100 - 1;
	const uint32_t screenwidth = 320;
	const uint32_t drawwidthmask = total_width - 1;

	const uint32_t xscroll = scrollregs[0];
	const uint32_t yscroll = scrollregs[1];
	const uint32_t tilemap_rambase = tilemapregs[2];
	const uint32_t exattributemap_rambase = tilemapregs[3];
	const int tile_width = (attr & 0x0030) >> 4;
	const uint32_t tile_h = 8u << ((attr & 0x00c0) >> 6);
	const uint32_t tile_w = 8u << tile_width;
	const uint32_t tile_count_x = total_width / tile_w;
	const uint32_t bitmap_y = (logical_scanline + yscroll) & y_mask;
	const uint32_t y0 = bitmap_y / tile_h;
	const uint32_t tile_scanline = bitmap_y % tile_h;
	const uint32_t nc_bpp = ((attr & 3) + 1) << 1;
	const uint32_t bits_per_row = nc_bpp * tile_w / 16;
	const int row_scroll = (ctrl & 0x0010) != 0;
	const uint8_t blendlevel = s_blend_levels[V.r2a & 3];
	const uint32_t words_per_tile = bits_per_row * tile_h;

	int realxscroll = (int)xscroll;
	if (row_scroll)
		realxscroll += (int16_t)m->st.ram[0x2900 + ((logical_scanline + yscroll) & 0xff)];

	const int upperscrollbits = (realxscroll >> (tile_width + 3));
	const int endpos = (int)((screenwidth + tile_w) / tile_w);
	for (int x0 = 0; x0 < endpos; x0++) {
		const int realx0 = (x0 + upperscrollbits) & (int)(tile_count_x - 1);
		const uint32_t tile_address = (uint32_t)realx0 + (tile_count_x * y0);
		const uint32_t tile = (ctrl & 0x0004) ? rdw(m, tilemap_rambase) : rdw(m, tilemap_rambase + tile_address);
		if (!tile)
			continue;
		uint32_t tileattr = attr;
		uint32_t tilectrl = ctrl;
		if ((tilectrl & 2) == 0) {
			/* -(1) bld(1) flip(2) pal(4) */
			uint16_t exattribute = (tilectrl & 0x0004) ? rdw(m, exattributemap_rambase) : rdw(m, exattributemap_rambase + tile_address / 2);
			if (realx0 & 1)
				exattribute >>= 8;
			else
				exattribute &= 0x00ff;
			tileattr &= ~0x000cu;
			tileattr |= (exattribute >> 2) & 0x000c;    /* flip */
			tileattr &= ~0x0f00u;
			tileattr |= (exattribute << 8) & 0x0f00;    /* palette */
			tilectrl &= ~0x0100u;
			tilectrl |= (exattribute << 2) & 0x0100;    /* blend */
		}
		const int blend = (tilectrl & 0x0100) != 0;
		const int flip_x = (tileattr & 0x0004) != 0;
		const int flip_y = (tileattr & 0x0008) != 0;
		uint32_t palette_offset = (tileattr & 0x0f00) >> 4;
		palette_offset >>= nc_bpp;
		palette_offset <<= nc_bpp;
		const int drawx = (int)(x0 * tile_w) - (realxscroll & (int)(tile_w - 1));
		draw_tilestrip(m, screenwidth, drawwidthmask, blend, flip_x, tile_h, tile_w, tilegfxdata_addr_full, tile,
			tile_scanline, drawx, flip_y, palette_offset, nc_bpp, bits_per_row, words_per_tile, blendlevel);
	}
}

static void draw_sprite(Spg2xx *m, uint32_t scanline, int priority, uint32_t spritegfxdata_addr, uint32_t base_addr)
{
	const uint16_t *spriteram = &m->st.ram[0x2c00];
	const uint32_t tile = spriteram[base_addr + 0];
	int16_t x = (int16_t)spriteram[base_addr + 1];
	int16_t y = (int16_t)spriteram[base_addr + 2];
	const uint16_t attr = spriteram[base_addr + 3];
	if (!tile)
		return;
	if ((int)((attr & 0x3000) >> 12) != priority)
		return;

	const uint32_t screenwidth = 320;
	const uint32_t screenheight = 256;
	const uint32_t xmask = 0x1ff;
	const uint32_t ymask = 0x1ff;
	const uint32_t tile_h = 8u << ((attr & 0x00c0) >> 6);
	const uint32_t tile_w = 8u << ((attr & 0x0030) >> 4);

	if (!(V.r42 & 0x0002)) {
		x = (int16_t)(((int)(screenwidth / 2) + x) - (int)(tile_w / 2));
		y = (int16_t)(((int)(screenheight / 2) - y) - (int)(tile_h / 2));
	}
	x &= xmask;
	y &= ymask;

	const int firstline = y;
	int lastline = y + (int)(tile_h - 1);
	lastline &= (int)ymask;

	const int blend = (attr & 0x4000) != 0;
	const int flip_x = (attr & 0x0004) != 0;
	const int flip_y = (attr & 0x0008) != 0;
	const uint32_t nc_bpp = ((attr & 3) + 1) << 1;
	const uint32_t bits_per_row = nc_bpp * tile_w / 16;
	const uint8_t blendlevel = s_blend_levels[V.r2a & 3];
	const uint32_t words_per_tile = bits_per_row * tile_h;
	uint32_t palette_offset = (attr & 0x0f00) >> 4;
	palette_offset >>= nc_bpp;
	palette_offset <<= nc_bpp;

	if (firstline < lastline) {
		const int scanx = (int)scanline - firstline;
		if ((scanx >= 0) && ((int)scanline <= lastline))
			draw_tilestrip(m, screenwidth, xmask, blend, flip_x, tile_h, tile_w, spritegfxdata_addr, tile, (uint32_t)scanx, x,
				flip_y, palette_offset, nc_bpp, bits_per_row, words_per_tile, blendlevel);
	} else {
		/* clipped from top */
		int tempfirstline = firstline - (int)(screenheight << 1);
		int templastline = lastline;
		int scanx = (int)scanline - tempfirstline;
		if ((scanx >= 0) && ((int)scanline <= templastline))
			draw_tilestrip(m, screenwidth, xmask, blend, flip_x, tile_h, tile_w, spritegfxdata_addr, tile, (uint32_t)scanx, x,
				flip_y, palette_offset, nc_bpp, bits_per_row, words_per_tile, blendlevel);
		/* clipped against the bottom */
		tempfirstline = firstline;
		templastline = lastline + (int)(screenheight << 1);
		scanx = (int)scanline - tempfirstline;
		if ((scanx >= 0) && ((int)scanline <= templastline))
			draw_tilestrip(m, screenwidth, xmask, blend, flip_x, tile_h, tile_w, spritegfxdata_addr, tile, (uint32_t)scanx, x,
				flip_y, palette_offset, nc_bpp, bits_per_row, words_per_tile, blendlevel);
	}
}

/* Sprites of a batch of lines (RAM and registers do not change inside a batch): listed once, by
 * priority in index order, with the lines they cover - the same test as draw_sprite (wrapping
 * included), so each line only visits the sprites that cross it. */
typedef struct { uint16_t n; int16_t first, last; } SpriteSpan;

static int sprite_span(const Spg2xx *m, uint32_t n, SpriteSpan *sp)
{
	const uint16_t *spriteram = &m->st.ram[0x2c00];
	const uint32_t base = 4 * n;
	int16_t y = (int16_t)spriteram[base + 2];
	const uint16_t attr = spriteram[base + 3];
	const uint32_t tile_h = 8u << ((attr & 0x00c0) >> 6);
	const uint32_t tile_w = 8u << ((attr & 0x0030) >> 4);
	if (!(V.r42 & 0x0002))
		y = (int16_t)(((int)(256 / 2) - y) - (int)(tile_h / 2));
	(void)tile_w;
	y &= 0x1ff;
	sp->n = (uint16_t)n;
	sp->first = y;
	sp->last = (int16_t)((y + (int)(tile_h - 1)) & 0x1ff);
	return (attr & 0x3000) >> 12;
}

static inline int span_covers(const SpriteSpan *sp, int line)
{
	if (sp->first < sp->last)
		return line >= sp->first && line <= sp->last;
	return line <= sp->last || line >= sp->first;   /* wraps: the two draw_sprite cases */
}

static void draw_lines(Spg2xx *m, int from, int to)
{
	const uint16_t *regs = V.regs;
	const uint16_t page1_addr = regs[0x20];
	const uint16_t page2_addr = regs[0x21];
	const uint32_t sprite_addr = 0x40u * regs[0x22];

	static SpriteSpan bucket[4][256];
	int count[4] = { 0, 0, 0, 0 };
	if (V.r42 & 0x0001) {
		const uint16_t *spriteram = &m->st.ram[0x2c00];
		const uint32_t limit = m->st.sprite_limit < 256 ? m->st.sprite_limit : 256;
		for (uint32_t n = 0; n < limit; n++) {
			if (!spriteram[4 * n])
				continue;   /* draw_sprite ignores tile 0 */
			SpriteSpan sp;
			const int p = sprite_span(m, n, &sp);
			bucket[p][count[p]++] = sp;
		}
	}
	update_palette_lookup(m);
	for (int scanline = from; scanline <= to; scanline++) {
		for (int x = 0; x < SPG_SCREEN_W; x++)
			m->linebuf[x] = 0x8000; /* transparent */
		for (int i = 0; i < 4; i++) {
			draw_page(m, (uint32_t)scanline, i, page1_addr, regs + 0x10, regs + 0x12);
			draw_page(m, (uint32_t)scanline, i, page2_addr, regs + 0x16, regs + 0x18);
			for (int k = 0; k < count[i]; k++)
				if (span_covers(&bucket[i][k], scanline))
					draw_sprite(m, (uint32_t)scanline, i, sprite_addr, 4u * bucket[i][k].n);
		}
		uint32_t *dst = m->fb_target ? m->fb_target + (size_t)scanline * m->fb_stride : &m->fb[scanline * SPG_SCREEN_W];
		for (int x = 0; x < SPG_SCREEN_W; x++) {
			const uint16_t px = (m->linebuf[x] & 0x8000) ? 0x0 : m->linebuf[x];
			dst[x] = m->lut[px];
		}
	}
}

void spg_renderer_draw_line(Spg2xx *m, int scanline)
{
	draw_lines(m, scanline, scanline);
}

void spg_renderer_draw_range(Spg2xx *m, int from, int to)
{
	if (m->soc110) {
		spg110_draw_range(m, from, to);
		return;
	}
	draw_lines(m, from, to);
}

/* asynchronous drawing: ctx receives the job's copy of RAM, video and I/O registers, then the
 * same per-line code runs. The palette lookup only depends on r3c / r30 (and the constant base
 * table), so rebuilding it when they differ from the last build gives the same pixels as the
 * in-place renderer, whose lut_dirty flag tracks the same writes. */
void spg_renderer_run_job(Spg2xx *ctx, const SpgRenderJob *job)
{
	memcpy(ctx->st.ram, job->ram, sizeof(job->ram));
	ctx->st.video = job->video;
	memcpy(ctx->st.io.regs, job->io_regs, sizeof(job->io_regs));
	ctx->st.sprite_limit = job->sprite_limit;
	ctx->xram = job->xram ? job->xram->data : NULL;   /* the board RAM as it was (xram_base set at create) */
	Spg2xx *m = ctx;
	V.lut_dirty = !ctx->lut_valid || ctx->lut_r3c != V.r3c || ctx->lut_r30 != V.r30;
	ctx->lut_valid = 1;
	ctx->lut_r3c = V.r3c;
	ctx->lut_r30 = V.r30;
	spg_renderer_draw_range(ctx, job->from, job->to);
}
