/*  VitaPlugTV platform-vita: drawing on top of vita2d (960x544, design pixels = screen pixels).
 *  Primitives adapted from VitaCell (same author). GPL-3.0-or-later.
 */
#include "../platform.h"
#include "text.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <psp2/gxm.h>
#include <vita2d.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static const char *const s_font_files[FONT_COUNT] = {
	"app0:assets/fonts/Exo2-Medium.ttf",
	"app0:assets/fonts/Exo2-SemiBold.ttf",
	"app0:assets/fonts/Exo2-Bold.ttf",
	"app0:assets/fonts/Exo2-ExtraBoldItalic.ttf",
	"app0:assets/fonts/Exo2-MediumItalic.ttf",
	"app0:assets/fonts/JetBrainsMono-Regular.ttf",
};
static vita2d_font *s_fallback[FONT_COUNT];
static vptv_font *s_crisp[FONT_COUNT];

/* emulator framebuffer: two textures, written alternately so the GPU never reads the one being filled */
static vita2d_texture *s_fb_tex[2];
static int s_fb_cur, s_fb_w, s_fb_h;
/* zero-copy targets: drawing threads write the game picture straight into these */
static vita2d_texture *s_tgt_tex[4];
static int s_tgt_w[4], s_tgt_h[4];
static int s_shown = -1;   /* -1: the uploaded textures */


int gfx_init(void)
{
	vita2d_init_advanced_with_msaa(4 * 1024 * 1024, SCE_GXM_MULTISAMPLE_4X);
	vita2d_set_vblank_wait(1);
	for (int i = 0; i < FONT_COUNT; i++) {
		s_fallback[i] = vita2d_load_font_file(s_font_files[i]);
		s_crisp[i] = vptv_font_load(s_font_files[i]);
		if (!s_fallback[i])
			return -1;
	}
	return 0;
}

void gfx_term(void)
{
	vita2d_wait_rendering_done();
	for (int i = 0; i < FONT_COUNT; i++) {
		if (s_fallback[i])
			vita2d_free_font(s_fallback[i]);
		vptv_font_free(s_crisp[i]);
	}
	vptv_text_shutdown();
	for (int i = 0; i < 2; i++)
		if (s_fb_tex[i])
			vita2d_free_texture(s_fb_tex[i]);
	for (int i = 0; i < 4; i++)
		if (s_tgt_tex[i])
			vita2d_free_texture(s_tgt_tex[i]);
	vita2d_fini();
}

static int s_vsync = 1;

void gfx_set_vsync(int on)
{
	on = on ? 1 : 0;
	if (on != s_vsync) {
		s_vsync = on;
		vita2d_set_vblank_wait(on);
	}
}

void gfx_frame_begin(uint32_t clear)
{
	vita2d_pool_reset();
	vita2d_set_clear_color(clear);
	vita2d_start_drawing();
	vita2d_clear_screen();
}

extern int plat_ime_active(void);

void gfx_frame_end(void)
{
	vita2d_end_drawing();
	if (plat_ime_active())
		vita2d_common_dialog_update();
	vita2d_swap_buffers();
}

uint32_t gfx_mix(uint32_t a, uint32_t b, float t)
{
	uint32_t out = 0;
	for (int sh = 0; sh < 32; sh += 8) {
		const float ca = (float)((a >> sh) & 0xff), cb = (float)((b >> sh) & 0xff);
		const uint32_t v = (uint32_t)(ca + (cb - ca) * t + 0.5f);
		out |= (v & 0xff) << sh;
	}
	return out;
}

static vita2d_color_vertex *verts(int n)
{
	return (vita2d_color_vertex *)vita2d_pool_memalign((unsigned)n * sizeof(vita2d_color_vertex), sizeof(vita2d_color_vertex));
}

static inline void setv(vita2d_color_vertex *v, float x, float y, uint32_t c)
{
	v->x = x; v->y = y; v->z = 0.5f; v->color = c;
}

void gfx_rect(float x, float y, float w, float h, uint32_t c)
{
	vita2d_draw_rectangle(x, y, w, h, c);
}

void gfx_vgradient(float x, float y, float w, float h, uint32_t top, uint32_t bottom)
{
	vita2d_color_vertex *v = verts(4);
	if (!v) return;
	setv(&v[0], x, y, top);
	setv(&v[1], x + w, y, top);
	setv(&v[2], x, y + h, bottom);
	setv(&v[3], x + w, y + h, bottom);
	vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, v, 4);
}

void gfx_circle(float cx, float cy, float r, uint32_t c)
{
	int n = (int)(r * 1.2f);
	if (n < 16) n = 16;
	if (n > 96) n = 96;
	vita2d_color_vertex *v = verts(n + 2);
	if (!v) return;
	setv(&v[0], cx, cy, c);
	for (int i = 0; i <= n; i++) {
		const float a = (float)i / n * 2.0f * (float)M_PI;
		setv(&v[i + 1], cx + cosf(a) * r, cy + sinf(a) * r, c);
	}
	vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLE_FAN, v, n + 2);
}

/* rounded rectangle as one fan around its center: no overdraw, so alpha works */
void gfx_rrect(float x, float y, float w, float h, float r, uint32_t c)
{
	if (r * 2 > w) r = w / 2;
	if (r * 2 > h) r = h / 2;
	if (r < 0.5f) { vita2d_draw_rectangle(x, y, w, h, c); return; }
	const int seg = 8;
	const int n = 4 * (seg + 1);
	vita2d_color_vertex *v = verts(n + 2);
	if (!v) return;
	setv(&v[0], x + w / 2, y + h / 2, c);
	const float cxs[4] = { x + w - r, x + r, x + r, x + w - r };
	const float cys[4] = { y + h - r, y + h - r, y + r, y + r };
	int k = 1;
	for (int q = 0; q < 4; q++)
		for (int i = 0; i <= seg; i++) {
			const float a = ((float)q + (float)i / seg) * (float)M_PI / 2.0f;
			setv(&v[k++], cxs[q] + cosf(a) * r, cys[q] + sinf(a) * r, c);
		}
	v[k] = v[1];
	vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLE_FAN, v, n + 2);
}

/* outline as a strip between the outer and inner rounded contour (no fill: works on any background) */
void gfx_rrect_outline(float x, float y, float w, float h, float r, float t, uint32_t c)
{
	if (r * 2 > w) r = w / 2;
	if (r * 2 > h) r = h / 2;
	const int seg = 8;
	const int n = 4 * (seg + 1);
	vita2d_color_vertex *v = verts(2 * (n + 1));
	if (!v) return;
	const float ri = r - t > 0 ? r - t : 0;
	const float cxs[4] = { x + w - r, x + r, x + r, x + w - r };
	const float cys[4] = { y + h - r, y + h - r, y + r, y + r };
	int k = 0;
	for (int q = 0; q < 4; q++)
		for (int i = 0; i <= seg; i++) {
			const float a = ((float)q + (float)i / seg) * (float)M_PI / 2.0f;
			const float ca = cosf(a), sa = sinf(a);
			/* inner contour: corner centers shrink toward the rectangle by the thickness when r < t */
			const float icx = cxs[q] + (r < t ? (q == 0 || q == 3 ? -(t - r) : (t - r)) : 0);
			const float icy = cys[q] + (r < t ? (q == 0 || q == 1 ? -(t - r) : (t - r)) : 0);
			setv(&v[k++], cxs[q] + ca * r, cys[q] + sa * r, c);
			setv(&v[k++], icx + ca * ri, icy + sa * ri, c);
		}
	v[k++] = v[0];
	v[k++] = v[1];
	vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, v, k);
}

void gfx_line(float x0, float y0, float x1, float y1, float w, uint32_t c, int round_caps)
{
	const float dx = x1 - x0, dy = y1 - y0;
	const float len = sqrtf(dx * dx + dy * dy);
	if (len < 0.001f) {
		if (round_caps) gfx_circle(x0, y0, w / 2, c);
		return;
	}
	const float nx = -dy / len * w / 2, ny = dx / len * w / 2;
	vita2d_color_vertex *v = verts(4);
	if (!v) return;
	setv(&v[0], x0 + nx, y0 + ny, c);
	setv(&v[1], x0 - nx, y0 - ny, c);
	setv(&v[2], x1 + nx, y1 + ny, c);
	setv(&v[3], x1 - nx, y1 - ny, c);
	vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, v, 4);
	if (round_caps) {
		gfx_circle(x0, y0, w / 2, c);
		gfx_circle(x1, y1, w / 2, c);
	}
}

/* angles in radians, 0 = 3 o'clock, clockwise */
void gfx_arc(float cx, float cy, float r, float thick, float a0, float a1, uint32_t c, int round_caps)
{
	if (a1 <= a0) return;
	int n = (int)((a1 - a0) * r / 3.0f);
	if (n < 4) n = 4;
	if (n > 256) n = 256;
	vita2d_color_vertex *v = verts(2 * (n + 1));
	if (!v) return;
	const float ri = r - thick / 2, ro = r + thick / 2;
	for (int i = 0; i <= n; i++) {
		const float a = a0 + (a1 - a0) * i / n;
		const float ca = cosf(a), sa = sinf(a);
		setv(&v[2 * i], cx + ca * ro, cy + sa * ro, c);
		setv(&v[2 * i + 1], cx + ca * ri, cy + sa * ri, c);
	}
	vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, v, 2 * (n + 1));
	if (round_caps) {
		gfx_circle(cx + cosf(a0) * r, cy + sinf(a0) * r, thick / 2, c);
		gfx_circle(cx + cosf(a1) * r, cy + sinf(a1) * r, thick / 2, c);
	}
}

void gfx_ring(float cx, float cy, float r, float t, uint32_t c)
{
	gfx_arc(cx, cy, r, t, 0, 2 * (float)M_PI + 0.02f, c, 0);
}

void gfx_triangle(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t c)
{
	vita2d_color_vertex *v = verts(3);
	if (!v) return;
	setv(&v[0], x0, y0, c);
	setv(&v[1], x1, y1, c);
	setv(&v[2], x2, y2, c);
	vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLES, v, 3);
}

/* thick quadratic Bezier as one triangle strip */
void gfx_quad_curve(float x0, float y0, float cx, float cy, float x1, float y1, float w, uint32_t c)
{
	const int n = 48;
	vita2d_color_vertex *v = verts(2 * (n + 1));
	if (!v) return;
	for (int i = 0; i <= n; i++) {
		const float t = (float)i / n, u = 1 - t;
		const float px = u * u * x0 + 2 * u * t * cx + t * t * x1;
		const float py = u * u * y0 + 2 * u * t * cy + t * t * y1;
		float tx = 2 * u * (cx - x0) + 2 * t * (x1 - cx);
		float ty = 2 * u * (cy - y0) + 2 * t * (y1 - cy);
		const float l = sqrtf(tx * tx + ty * ty);
		if (l > 0.0001f) { tx /= l; ty /= l; }
		setv(&v[2 * i], px - ty * w / 2, py + tx * w / 2, c);
		setv(&v[2 * i + 1], px + ty * w / 2, py - tx * w / 2, c);
	}
	vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, v, 2 * (n + 1));
}

void gfx_rrect_dashed(float x, float y, float w, float h, float r, float t, float dash, uint32_t c)
{
	/* straight edges dashed, corners solid quarter arcs */
	const float gap = dash * 0.8f;
	for (float p = x + r; p < x + w - r; p += dash + gap) {
		const float e = p + dash < x + w - r ? dash : x + w - r - p;
		gfx_rect(p, y, e, t, c);
		gfx_rect(p, y + h - t, e, t, c);
	}
	for (float p = y + r; p < y + h - r; p += dash + gap) {
		const float e = p + dash < y + h - r ? dash : y + h - r - p;
		gfx_rect(x, p, t, e, c);
		gfx_rect(x + w - t, p, t, e, c);
	}
	const float hp = (float)M_PI / 2;
	gfx_arc(x + r, y + r, r - t / 2, t, 2 * hp, 3 * hp, c, 0);
	gfx_arc(x + w - r, y + r, r - t / 2, t, 3 * hp, 4 * hp, c, 0);
	gfx_arc(x + w - r, y + h - r, r - t / 2, t, 0, hp, c, 0);
	gfx_arc(x + r, y + h - r, r - t / 2, t, hp, 2 * hp, c, 0);
}

void gfx_clip(int x, int y, int w, int h)
{
	vita2d_enable_clipping();
	vita2d_set_clip_rectangle(x, y, x + w, y + h);
}

void gfx_clip_off(void)
{
	vita2d_disable_clipping();
}

/* ------------------------------------------------------------- text --- */

#define LINE_FACTOR 1.25f
#define BASELINE_FACTOR 0.95f

static int text_run(FontId f, int size, float x, float y, uint32_t c, const char *s, int draw)
{
	if (!s || !*s || (unsigned)f >= FONT_COUNT)
		return 0;
	const float base = y + size * BASELINE_FACTOR;
	if (s_crisp[f]) {
		const int w = draw ? vptv_font_draw(s_crisp[f], (int)(x + 0.5f), (int)(base + 0.5f), c, size, s)
		                   : vptv_font_width(s_crisp[f], size, s);
		if (w >= 0)
			return w;
	}
	if (draw)
		return vita2d_font_draw_text(s_fallback[f], (int)x, (int)base, c, (unsigned)size, s);
	return vita2d_font_text_width(s_fallback[f], (unsigned)size, s);
}

int gfx_text(FontId f, int size, float x, float y, uint32_t c, const char *s) { return text_run(f, size, x, y, c, s, 1); }
int gfx_text_width(FontId f, int size, const char *s) { return text_run(f, size, 0, 0, 0, s, 0); }

int gfx_text_center(FontId f, int size, float cx, float y, uint32_t c, const char *s)
{
	const int w = gfx_text_width(f, size, s);
	gfx_text(f, size, cx - w / 2.0f, y, c, s);
	return w;
}

int gfx_text_right(FontId f, int size, float rx, float y, uint32_t c, const char *s)
{
	const int w = gfx_text_width(f, size, s);
	gfx_text(f, size, rx - w, y, c, s);
	return w;
}

int gfx_fit_size(FontId f, int size, float max_w, const char *s)
{
	while (size > 9 && gfx_text_width(f, size, s) > max_w)
		size--;
	return size;
}

int gfx_text_wrap(FontId f, int size, float x, float y, float max_w, float line_h, uint32_t c, const char *s, int draw)
{
	char line[256];
	float cy = y;
	const char *p = s;
	while (*p) {
		/* take words while they fit */
		int n = 0, last_space = -1;
		const char *q = p;
		while (*q && *q != '\n' && n < (int)sizeof(line) - 1) {
			line[n] = *q;
			line[n + 1] = 0;
			if (*q == ' ')
				last_space = n;
			if (gfx_text_width(f, size, line) > max_w && last_space > 0) {
				n = last_space;
				q = p + last_space + 1;
				break;
			}
			n++;
			q++;
		}
		line[n] = 0;
		if (draw)
			gfx_text(f, size, x, cy, c, line);
		cy += line_h;
		if (*q == '\n')
			q++;
		if (q == p)
			break;
		p = q;
	}
	return (int)(cy - y);
}

/* ----------------------------------------------------------- images --- */

struct GfxImage { vita2d_texture *tex; };

GfxImage *gfx_image_load(const char *path)
{
	vita2d_texture *t = vita2d_load_PNG_file(path);
	if (!t)
		return NULL;
	vita2d_texture_set_filters(t, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
	GfxImage *img = (GfxImage *)malloc(sizeof(*img));
	if (!img) {
		vita2d_free_texture(t);
		return NULL;
	}
	img->tex = t;
	return img;
}

void gfx_image_free(GfxImage *img)
{
	if (!img)
		return;
	vita2d_wait_rendering_done();
	vita2d_free_texture(img->tex);
	free(img);
}

int gfx_image_size(const GfxImage *img, int *w, int *h)
{
	if (!img)
		return -1;
	*w = (int)vita2d_texture_get_width(img->tex);
	*h = (int)vita2d_texture_get_height(img->tex);
	return 0;
}

void gfx_image_draw(const GfxImage *img, float x, float y, float w, float h, uint32_t tint)
{
	if (!img)
		return;
	const float sx = w / vita2d_texture_get_width(img->tex);
	const float sy = h / vita2d_texture_get_height(img->tex);
	vita2d_draw_texture_tint_scale(img->tex, x, y, sx, sy, tint);
}

/* ----------------------------------------------- emulator framebuffer --- */

void gfx_fb_upload(const void *rgba, int w, int h)
{
	if (!s_fb_tex[0] || w != s_fb_w || h != s_fb_h) {
		vita2d_wait_rendering_done();
		for (int i = 0; i < 2; i++) {
			if (s_fb_tex[i])
				vita2d_free_texture(s_fb_tex[i]);
			s_fb_tex[i] = vita2d_create_empty_texture(w, h);
		}
		s_fb_w = w;
		s_fb_h = h;
	}
	s_fb_cur ^= 1;
	s_shown = -1;   /* the uploaded picture is the one to draw */
	vita2d_texture *t = s_fb_tex[s_fb_cur];
	if (!t)
		return;
	uint8_t *dst = (uint8_t *)vita2d_texture_get_datap(t);
	const unsigned stride = vita2d_texture_get_stride(t);
	const uint8_t *src = (const uint8_t *)rgba;
	for (int y = 0; y < h; y++)
		memcpy(dst + (size_t)y * stride, src + (size_t)y * w * 4, (size_t)w * 4);
}


void *gfx_fb_texture(int i, int w, int h, int *stride)
{
	if (i < 0 || i >= 4)
		return NULL;
	if (!s_tgt_tex[i] || s_tgt_w[i] != w || s_tgt_h[i] != h) {
		vita2d_wait_rendering_done();
		if (s_tgt_tex[i])
			vita2d_free_texture(s_tgt_tex[i]);
		s_tgt_tex[i] = vita2d_create_empty_texture(w, h);
		s_tgt_w[i] = w;
		s_tgt_h[i] = h;
		if (!s_tgt_tex[i])
			return NULL;
		memset(vita2d_texture_get_datap(s_tgt_tex[i]), 0, (size_t)vita2d_texture_get_stride(s_tgt_tex[i]) * h);
	}
	if (stride)
		*stride = (int)(vita2d_texture_get_stride(s_tgt_tex[i]) / 4);
	return vita2d_texture_get_datap(s_tgt_tex[i]);
}

void gfx_fb_show(int i)
{
	s_shown = (i >= 0 && i < 4 && s_tgt_tex[i]) ? i : -1;
}

void gfx_fb_draw(float x, float y, float w, float h, int smooth, uint32_t tint)
{
	vita2d_texture *t = s_shown >= 0 ? s_tgt_tex[s_shown] : s_fb_tex[s_fb_cur];
	const float tw = s_shown >= 0 ? (float)s_tgt_w[s_shown] : (float)s_fb_w;
	const float th = s_shown >= 0 ? (float)s_tgt_h[s_shown] : (float)s_fb_h;
	if (!t)
		return;
	const SceGxmTextureFilter f = smooth ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT;
	vita2d_texture_set_filters(t, f, f);
	vita2d_draw_texture_tint_scale(t, x, y, w / tw, h / th, tint);
}
