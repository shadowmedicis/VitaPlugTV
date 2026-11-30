/* VitaPlugTV - crisp TrueType text (from VitaCell, same author).
 * vita2d's font code rasterizes each glyph once at a fixed size and scales the bitmap with
 * bilinear filtering, which makes 13-17 px text soft on the Vita's 960x544 screen. Here each
 * glyph is rendered by FreeType at the exact pixel size with light hinting, cached in an
 * 8-bit atlas sampled with POINT filtering, and drawn 1:1 at whole-pixel positions. */
#include <stdlib.h>
#include <string.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <vita2d.h>
#include "text.h"

#define ATLAS_W 2048
#define ATLAS_H 1024
#define CACHE_N 8192   /* power of two, open addressing */
#define PAD 1

struct vptv_font {
	FT_Face face;
	int id;
	int has_kerning;
};

typedef struct {
	unsigned key;           /* 0 = empty */
	short x, y, w, h;       /* atlas rect (w/h 0 for blank glyphs like space) */
	short left, top;        /* bitmap offset from the pen / baseline */
	int adv26;              /* advance, 26.6 fixed point */
} Glyph;

static FT_Library g_ft;
static vita2d_texture *g_atlas;
static unsigned char *g_pixels;
static int g_stride;
static int g_shelf_x, g_shelf_y, g_shelf_h;
static int g_full;
static Glyph g_cache[CACHE_N];
static int g_cached;
static int g_next_id = 1;

static int atlas_init(void)
{
	if (g_atlas) return 1;
	g_atlas = vita2d_create_empty_texture_format(ATLAS_W, ATLAS_H, SCE_GXM_TEXTURE_FORMAT_U8_R111);
	if (!g_atlas) return 0;
	vita2d_texture_set_filters(g_atlas, SCE_GXM_TEXTURE_FILTER_POINT, SCE_GXM_TEXTURE_FILTER_POINT);
	g_pixels = vita2d_texture_get_datap(g_atlas);
	g_stride = vita2d_texture_get_stride(g_atlas);
	memset(g_pixels, 0, (size_t)g_stride * ATLAS_H);
	return 1;
}

vptv_font *vptv_font_load(const char *path)
{
	if (!g_ft && FT_Init_FreeType(&g_ft)) return NULL;
	if (!atlas_init()) return NULL;
	vptv_font *f = calloc(1, sizeof(*f));
	if (!f) return NULL;
	if (FT_New_Face(g_ft, path, 0, &f->face)) { free(f); return NULL; }
	f->id = g_next_id++;
	f->has_kerning = FT_HAS_KERNING(f->face) ? 1 : 0;
	return f;
}

void vptv_font_free(vptv_font *f)
{
	if (!f) return;
	FT_Done_Face(f->face);
	free(f);
}

void vptv_text_shutdown(void)
{
	if (g_atlas) { vita2d_free_texture(g_atlas); g_atlas = NULL; }
	if (g_ft) { FT_Done_FreeType(g_ft); g_ft = NULL; }
}

static int alloc_rect(int w, int h, int *ox, int *oy)
{
	if (g_shelf_x + w + PAD > ATLAS_W) {
		g_shelf_y += g_shelf_h + PAD;
		g_shelf_x = 0;
		g_shelf_h = 0;
	}
	if (g_shelf_y + h + PAD > ATLAS_H) return 0;
	*ox = g_shelf_x;
	*oy = g_shelf_y;
	g_shelf_x += w + PAD;
	if (h > g_shelf_h) g_shelf_h = h;
	return 1;
}

/* Returns the cached glyph, rasterizing it on first use. NULL if it cannot be cached. */
static const Glyph *glyph_get(vptv_font *f, int size, unsigned gi)
{
	unsigned key = ((unsigned)f->id << 24) | ((unsigned)(size & 0xFF) << 16) | (gi & 0xFFFF);
	unsigned h = (key * 2654435761u) & (CACHE_N - 1);
	while (g_cache[h].key) {
		if (g_cache[h].key == key) return &g_cache[h];
		h = (h + 1) & (CACHE_N - 1);
	}
	if (g_full || g_cached >= CACHE_N * 3 / 4) { g_full = 1; return NULL; }

	FT_Set_Pixel_Sizes(f->face, 0, size);
	if (FT_Load_Glyph(f->face, gi, FT_LOAD_RENDER | FT_LOAD_TARGET_LIGHT)) return NULL;
	FT_GlyphSlot s = f->face->glyph;
	Glyph g;
	memset(&g, 0, sizeof(g));
	g.key = key;
	g.adv26 = (int)s->advance.x;
	g.left = (short)s->bitmap_left;
	g.top = (short)s->bitmap_top;
	int bw = (int)s->bitmap.width, bh = (int)s->bitmap.rows;
	if (bw > 0 && bh > 0) {
		int ax, ay;
		if (s->bitmap.pixel_mode != FT_PIXEL_MODE_GRAY || !alloc_rect(bw, bh, &ax, &ay)) {
			g_full = 1;
			return NULL;
		}
		for (int r = 0; r < bh; r++)
			memcpy(g_pixels + (size_t)(ay + r) * g_stride + ax, s->bitmap.buffer + r * s->bitmap.pitch, bw);
		g.x = (short)ax; g.y = (short)ay; g.w = (short)bw; g.h = (short)bh;
	}
	g_cache[h] = g;
	g_cached++;
	return &g_cache[h];
}

static int utf8_next(const char *s, unsigned *cp)
{
	const unsigned char *u = (const unsigned char *)s;
	if (u[0] < 0x80) { *cp = u[0]; return 1; }
	if ((u[0] & 0xE0) == 0xC0 && u[1]) { *cp = ((u[0] & 0x1F) << 6) | (u[1] & 0x3F); return 2; }
	if ((u[0] & 0xF0) == 0xE0 && u[1] && u[2]) { *cp = ((u[0] & 0x0F) << 12) | ((u[1] & 0x3F) << 6) | (u[2] & 0x3F); return 3; }
	if (u[1] && u[2] && u[3]) { *cp = ((u[0] & 0x07) << 18) | ((u[1] & 0x3F) << 12) | ((u[2] & 0x3F) << 6) | (u[3] & 0x3F); return 4; }
	*cp = '?';
	return 1;
}

/* Draws (draw = 1) or measures one line. Returns the advance width in pixels, or -1 if a
 * glyph could not be cached (the caller then falls back to vita2d's own font code). */
static int run(vptv_font *f, int draw, int x, int base, unsigned color, int size, const char *s)
{
	if (!f || size <= 0 || size > 255) return -1;
	int pen26 = 0;
	unsigned prev = 0;
	while (*s) {
		unsigned cp;
		s += utf8_next(s, &cp);
		if (cp == '\n') break;
		unsigned gi = FT_Get_Char_Index(f->face, cp);
		if (f->has_kerning && prev && gi) {
			FT_Vector k;
			FT_Set_Pixel_Sizes(f->face, 0, size);
			if (!FT_Get_Kerning(f->face, prev, gi, FT_KERNING_DEFAULT, &k)) pen26 += (int)k.x;
		}
		const Glyph *g = glyph_get(f, size, gi);
		if (!g) return -1;
		if (draw && g->w > 0) {
			int gx = x + ((pen26 + 32) >> 6) + g->left;
			int gy = base - g->top;
			vita2d_draw_texture_tint_part(g_atlas, (float)gx, (float)gy, g->x, g->y, g->w, g->h, color);
		}
		pen26 += g->adv26;
		prev = gi;
	}
	return (pen26 + 32) >> 6;
}

int vptv_font_draw(vptv_font *f, int x, int base, unsigned color, int size, const char *s)
{
	/* measure first: it caches every glyph, so a full atlas never leaves a half-drawn line */
	if (run(f, 0, 0, 0, 0, size, s) < 0) return -1;
	return run(f, 1, x, base, color, size, s);
}

int vptv_font_width(vptv_font *f, int size, const char *s)
{
	return run(f, 0, 0, 0, 0, size, s);
}
