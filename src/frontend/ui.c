/*  VitaPlugTV frontend widgets. GPL-3.0-or-later. */
#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

int ui_large_text = 1;

/* ------------------------------------------------------------------ touch --- */

UiTouch ui_touch;
uint32_t ui_tapped_glyphs;

void ui_touch_update(int down, float x, float y)
{
	UiTouch *t = &ui_touch;
	t->tap = 0;
	t->dy = 0;
	if (down && !t->down) {
		t->sx = x;
		t->sy = y;
		t->dragging = 0;
	} else if (down) {
		if (!t->dragging && (fabsf(x - t->sx) > 24 || fabsf(y - t->sy) > 24))
			t->dragging = 1;
		if (t->dragging)
			t->dy = y - t->y;
	} else if (t->down && !t->dragging) {
		t->tap = 1;
		t->tx = t->x;
		t->ty = t->y;
	}
	t->down = down;
	if (down) {
		t->x = x;
		t->y = y;
	}
}

int ui_tap(float x, float y, float w, float h)
{
	UiTouch *t = &ui_touch;
	if (t->tap && t->tx >= x && t->tx < x + w && t->ty >= y && t->ty < y + h) {
		t->tap = 0;
		return 1;
	}
	return 0;
}

int ui_pressing(float x, float y, float w, float h)
{
	const UiTouch *t = &ui_touch;
	return t->down && !t->dragging && t->x >= x && t->x < x + w && t->y >= y && t->y < y + h;
}

/* ------------------------------------------------------------------ brand --- */

void ui_logo_icon(float x, float y, float h, uint32_t c, int swoosh)
{
	const float w = h * 1.16f;
	const float t = h * 0.085f;
	/* antennas */
	gfx_line(x + 0.33f * w, y + 0.02f * h, x + 0.42f * w, y + 0.17f * h, t, c, 1);
	gfx_line(x + 0.67f * w, y + 0.02f * h, x + 0.58f * w, y + 0.17f * h, t, c, 1);
	/* body */
	gfx_rrect_outline(x, y + 0.16f * h, w, 0.70f * h, 0.20f * h, t, c);
	/* plus */
	const float px = x + 0.30f * w, py = y + 0.51f * h, a = 0.12f * h;
	gfx_line(px - a, py, px + a, py, t * 0.95f, c, 1);
	gfx_line(px, py - a, px, py + a, t * 0.95f, c, 1);
	/* four buttons */
	const float bx = x + 0.69f * w, by = y + 0.51f * h, d = 0.085f * w, r = 0.052f * h;
	gfx_circle(bx, by - d, r, C_BLUE_DOT);
	gfx_circle(bx + d, by, r, C_ORANGE);
	gfx_circle(bx, by + d, r, C_YELLOW);
	gfx_circle(bx - d, by, r, c);
	if (swoosh)
		gfx_quad_curve(x + 0.06f * w, y + 0.99f * h, x + 0.62f * w, y + 1.01f * h, x + 1.04f * w, y + 0.74f * h, h * 0.05f, C_ORANGE);
}

float ui_wordmark_width(int size)
{
	return (float)(gfx_text_width(FONT_BLACK_ITALIC, size, "Vita") + gfx_text_width(FONT_BLACK_ITALIC, size, "Plug") +
		gfx_text_width(FONT_BLACK_ITALIC, size, "TV"));
}

void ui_wordmark(float x, float y, int size)
{
	x += gfx_text(FONT_BLACK_ITALIC, size, x, y, C_TEXT, "Vita");
	x += gfx_text(FONT_BLACK_ITALIC, size, x, y, C_ORANGE, "Plug");
	gfx_text(FONT_BLACK_ITALIC, size, x, y, C_TEXT, "TV");
}

/* ------------------------------------------------------------------ chrome --- */

void ui_background(void)
{
	gfx_rect(0, 0, SCREEN_W, SCREEN_H, C_BG);
}

void ui_header(const char *crumb1, const char *crumb2)
{
	ui_logo_icon(30, 21, 27, C_TEXT, 0);
	ui_wordmark(78, 17, 27);
	float x = 78 + ui_wordmark_width(27) + 10;
	char buf[160];
	if (crumb1) {
		snprintf(buf, sizeof(buf), crumb2 ? "\xe2\x80\xba %s \xe2\x80\xba %s" : "\xe2\x80\xba %s", crumb1, crumb2);
		gfx_text(FONT_MEDIUM, TS(17), x, 22, C_MUTED, buf);
	}
	gfx_rect(0, 64, SCREEN_W, 1, C_LINE);
}

void ui_header_title(const char *title, const char *subtitle, int icon)
{
	float x = 30;
	if (icon == 1) {
		ui_icon_gear(44, 33, 13, C_TEXT);
		x = 72;
	} else if (icon == 2) {
		ui_icon_pulse(30, 21, 24, C_TEXT);
		x = 68;
	}
	const int tw = gfx_text(FONT_BOLD, 28, x, 15, C_TEXT, title);
	if (subtitle)
		gfx_text(FONT_MEDIUM, TS(15), x + tw + 16, 24, C_MUTED, subtitle);
	gfx_rect(0, 64, SCREEN_W, 1, C_LINE);
}

void ui_glyph(Glyph g, float cx, float cy, float r, uint32_t c)
{
	const float t = 1.7f;
	switch (g) {
	case GLYPH_CROSS: case GLYPH_CIRCLE: case GLYPH_SQUARE: case GLYPH_TRIANGLE: {
		gfx_ring(cx, cy, r - t / 2, t, c);
		const float s = r * 0.42f;
		if (g == GLYPH_CROSS) {
			gfx_line(cx - s, cy - s, cx + s, cy + s, t, c, 1);
			gfx_line(cx + s, cy - s, cx - s, cy + s, t, c, 1);
		} else if (g == GLYPH_CIRCLE) {
			gfx_ring(cx, cy, s, t, c);
		} else if (g == GLYPH_SQUARE) {
			gfx_rrect_outline(cx - s, cy - s, 2 * s, 2 * s, 1, t, c);
		} else {
			const float h = s * 1.1f;
			gfx_line(cx, cy - h, cx + h, cy + h * 0.7f, t, c, 1);
			gfx_line(cx + h, cy + h * 0.7f, cx - h, cy + h * 0.7f, t, c, 1);
			gfx_line(cx - h, cy + h * 0.7f, cx, cy - h, t, c, 1);
		}
		break;
	}
	case GLYPH_DPAD: {
		const float a = r * 0.95f, b = r * 0.36f;
		gfx_rrect_outline(cx - b, cy - a, 2 * b, 2 * a, 2, t, c);
		gfx_rrect_outline(cx - a, cy - b, 2 * a, 2 * b, 2, t, c);
		gfx_rect(cx - b + t, cy - b + t * 0.2f, 2 * b - 2 * t, 2 * b - t * 0.4f, C_PANEL);
		break;
	}
	case GLYPH_STICK:
		gfx_ring(cx, cy, r - t / 2, t, c);
		gfx_circle(cx, cy, r * 0.45f, c);
		break;
	case GLYPH_START: case GLYPH_SELECT: case GLYPH_L: case GLYPH_R: {
		const char *s = g == GLYPH_START ? "STA" : g == GLYPH_SELECT ? "SEL" : g == GLYPH_L ? "L" : "R";
		gfx_text_center(FONT_BOLD, (int)(r * 1.05f), cx, cy - r * 0.68f, c, s);
		break;
	}
	}
}

/* every hint is also a touch button for its action */
void ui_footer(const Hint *hints, int n)
{
	gfx_rect(0, 499, SCREEN_W, 1, C_LINE);
	float x = 932;
	const int size = TS(16);
	for (int i = n - 1; i >= 0; i--) {
		const int w = gfx_text_width(FONT_MEDIUM, size, hints[i].label);
		const float bx = x - w - 34, bw = (float)w + 44;
		if (hints[i].g != GLYPH_DPAD && hints[i].g != GLYPH_STICK) {
			if (ui_pressing(bx, 502, bw, 40))
				gfx_rrect(bx, 504, bw, 36, 18, C_PANEL_HI);
			if (ui_tap(bx, 500, bw, 44))
				ui_tapped_glyphs |= 1u << hints[i].g;
		}
		x -= w;
		gfx_text(FONT_MEDIUM, size, x, 510, C_TEXT2, hints[i].label);
		x -= 26;
		ui_glyph(hints[i].g, x + 9, 522, 10, C_TEXT2);
		x -= 26;
	}
}

/* ------------------------------------------------------------- backdrop --- */

/* one picture (assets/backdrop.png, made by tools/design/backdrop.py from the same pictograms):
 * 0.2.0 drew ~90 vector pictograms every frame, which made the menus slow on the console */
void ui_backdrop(uint32_t t, uint8_t alpha)
{
	static GfxImage *img;
	static int tried;
	(void)t;
	if (!tried) {
		tried = 1;
		img = gfx_image_load("app0:assets/backdrop.png");
	}
	if (img)
		gfx_image_draw(img, 0, 0, SCREEN_W, SCREEN_H, HEXA(0xFFFFFF, alpha > 0x80 ? 0xFF : 0x60 + alpha));
	else
		gfx_vgradient(0, 0, SCREEN_W, SCREEN_H, HEX(0x0D1640), HEX(0x070C22));
}

int ui_tile(float x, float y, float w, float h, int icon, const char *label, const char *sub, int focused)
{
	const int pressed = ui_pressing(x, y, w, h);
	gfx_rrect(x, y, w, h, 18, focused ? C_ORANGE : pressed ? C_PANEL_HI : HEXA(0x111B45, 0xE8));
	if (!focused)
		gfx_rrect_outline(x, y, w, h, 18, 1.5f, C_PANEL_LINE);
	const uint32_t c = focused ? C_INK : C_TEXT;
	const float is = 34, ix = x + 22, iy = y + (h - is) / 2;
	switch (icon) {
	case 0: ui_icon_gamepad(ix, iy, is, c); break;
	case 1: ui_icon_star(ix + is / 2, iy + is / 2, is * 0.48f, c, focused); break;
	case 2: ui_icon_folder(ix, iy, is, c); break;
	case 3: ui_icon_gear(ix + is / 2, iy + is / 2, is * 0.48f, c); break;
	case 4: ui_icon_pulse(ix, iy, is, c); break;
	default: ui_icon_info(ix + is / 2, iy + is / 2, is * 0.45f, c); break;
	}
	const float tx = x + 22 + is + 16, tw = w - (tx - x) - 12;
	const int ls = gfx_fit_size(FONT_BOLD, TS(21), tw, label);
	if (sub && sub[0]) {
		gfx_text(FONT_BOLD, ls, tx, y + h / 2 - ls * 1.18f, c, label);
		gfx_text(FONT_MEDIUM, gfx_fit_size(FONT_MEDIUM, TS(14), tw, sub), tx, y + h / 2 + 3, focused ? HEX(0x3A2A10) : C_MUTED, sub);
	} else {
		gfx_text(FONT_BOLD, ls, tx, y + h / 2 - ls * 0.65f, c, label);
	}
	return ui_tap(x, y, w, h);
}

/* ----------------------------------------------------------------- widgets --- */

float ui_badge_width(const char *text)
{
	return (float)gfx_text_width(FONT_BOLD, TS(13), text) + 22;
}

void ui_badge(float x, float y, const char *text, int style, int align_right)
{
	const float w = ui_badge_width(text), h = 22;
	if (align_right)
		x -= w;
	uint32_t bg = C_BLUE, fg = C_TEXT;
	switch (style) {
	case 0: gfx_rrect(x, y, w, h, h / 2, C_BLUE); break;
	case 1: gfx_rrect_outline(x, y, w, h, h / 2, 1.5f, C_TEXT2); fg = C_TEXT2; break;
	case 2: gfx_rrect(x, y, w, h, h / 2, HEX(0x26346C)); fg = C_TEXT2; break;
	case 3: gfx_rrect_outline(x, y, w, h, h / 2, 1.5f, C_ORANGE); fg = C_ORANGE; break;
	case 4: gfx_rrect(x, y, w, h, h / 2, HEX(0x168A55)); break;
	}
	(void)bg;
	gfx_text_center(FONT_BOLD, TS(13), x + w / 2, y + 3, fg, text);
}

void ui_chip(float x, float y, float h, const char *text, int selected, int focused, float *w_out)
{
	const int size = TS(16);
	const float w = (float)gfx_text_width(FONT_SEMIBOLD, size, text) + 40;
	if (selected) {
		gfx_rrect(x, y, w, h, h / 2, C_TEXT);
		gfx_text_center(FONT_BOLD, size, x + w / 2, y + (h - size * 1.25f) / 2, C_INK, text);
	} else {
		gfx_rrect_outline(x, y, w, h, h / 2, 1.5f, focused ? C_ORANGE : C_PANEL_LINE);
		gfx_text_center(FONT_SEMIBOLD, size, x + w / 2, y + (h - size * 1.25f) / 2, C_TEXT2, text);
	}
	if (focused && selected)
		gfx_rrect_outline(x - 3, y - 3, w + 6, h + 6, h / 2 + 3, 2, C_ORANGE);
	if (w_out)
		*w_out = w;
}

void ui_button(float x, float y, float w, float h, const char *text, int primary, int focused, int icon)
{
	const int size = TS(19);
	if (primary) {
		if (focused)
			gfx_rrect_outline(x - 5, y - 5, w + 10, h + 10, (h + 10) / 2, 2.5f, C_ORANGE);
		gfx_rrect(x, y, w, h, h / 2, C_ORANGE);
		const int tw = gfx_text_width(FONT_BOLD, size, text);
		float tx = x + (w - tw) / 2;
		if (icon == 1) {
			tx += 10;
			ui_icon_play(tx - 18, y + h / 2, 7, C_INK);
		}
		gfx_text(FONT_BOLD, size, tx, y + (h - size * 1.25f) / 2, C_INK, text);
	} else {
		gfx_rrect(x, y, w, h, h / 2, C_PANEL_HI);
		gfx_rrect_outline(x, y, w, h, h / 2, 1.5f, focused ? C_ORANGE : C_PANEL_LINE);
		if (focused)
			gfx_rrect_outline(x - 5, y - 5, w + 10, h + 10, (h + 10) / 2, 2.5f, C_ORANGE);
		gfx_text_center(FONT_SEMIBOLD, size, x + w / 2, y + (h - size * 1.25f) / 2, C_TEXT, text);
	}
}

void ui_toast(const char *text, int warning)
{
	const int size = TS(16);
	const float w = (float)gfx_text_width(FONT_MEDIUM, size, text) + 64, h = 40;
	const float x = 24, y = 482;
	gfx_rrect(x, y, w, h, 10, HEX(0x121D4C));
	gfx_rrect_outline(x, y, w, h, 10, 1.5f, HEX(0x2B3B7C));
	if (warning)
		ui_icon_warning(x + 24, y + h / 2, 10, C_YELLOW);
	else
		ui_icon_info(x + 24, y + h / 2, 9, C_BLUE_LIGHT);
	gfx_text(FONT_MEDIUM, size, x + 44, y + (h - size * 1.25f) / 2, C_TEXT, text);
}

void ui_spinner(float cx, float cy, float r, uint32_t c, uint32_t frame)
{
	const float a = (float)(frame % 60) / 60.0f * 2 * (float)M_PI;
	gfx_arc(cx, cy, r, 3, a, a + 4.2f, c, 1);
}

/* ------------------------------------------------------------------- icons --- */

void ui_icon_gamepad(float x, float y, float s, uint32_t c)
{
	const float t = s * 0.1f;
	gfx_rrect_outline(x, y + s * 0.2f, s, s * 0.6f, s * 0.22f, t, c);
	const float px = x + s * 0.3f, py = y + s * 0.5f, a = s * 0.11f;
	gfx_line(px - a, py, px + a, py, t, c, 1);
	gfx_line(px, py - a, px, py + a, t, c, 1);
	gfx_circle(x + s * 0.66f, y + s * 0.5f, s * 0.055f, c);
	gfx_circle(x + s * 0.78f, y + s * 0.5f, s * 0.055f, c);
}

void ui_icon_star(float cx, float cy, float r, uint32_t c, int filled)
{
	float px[10], py[10];
	for (int i = 0; i < 10; i++) {
		const float a = -(float)M_PI / 2 + i * (float)M_PI / 5;
		const float rr = (i & 1) ? r * 0.45f : r;
		px[i] = cx + cosf(a) * rr;
		py[i] = cy + sinf(a) * rr;
	}
	if (filled) {
		for (int i = 0; i < 10; i++)
			gfx_triangle(cx, cy, px[i], py[i], px[(i + 1) % 10], py[(i + 1) % 10], c);
	} else {
		for (int i = 0; i < 10; i++)
			gfx_line(px[i], py[i], px[(i + 1) % 10], py[(i + 1) % 10], 1.8f, c, 1);
	}
}

void ui_icon_gear(float cx, float cy, float r, uint32_t c)
{
	gfx_ring(cx, cy, r * 0.42f, r * 0.14f, c);
	for (int i = 0; i < 8; i++) {
		const float a = i * (float)M_PI / 4;
		gfx_line(cx + cosf(a) * r * 0.68f, cy + sinf(a) * r * 0.68f, cx + cosf(a) * r, cy + sinf(a) * r, r * 0.14f, c, 1);
	}
}

void ui_icon_pulse(float x, float y, float s, uint32_t c)
{
	const float t = s * 0.09f, my = y + s * 0.5f;
	gfx_line(x, my, x + s * 0.28f, my, t, c, 1);
	gfx_line(x + s * 0.28f, my, x + s * 0.42f, y + s * 0.2f, t, c, 1);
	gfx_line(x + s * 0.42f, y + s * 0.2f, x + s * 0.58f, y + s * 0.8f, t, c, 1);
	gfx_line(x + s * 0.58f, y + s * 0.8f, x + s * 0.7f, my, t, c, 1);
	gfx_line(x + s * 0.7f, my, x + s, my, t, c, 1);
}

void ui_icon_info(float cx, float cy, float r, uint32_t c)
{
	gfx_ring(cx, cy, r, r * 0.16f, c);
	gfx_circle(cx, cy - r * 0.42f, r * 0.13f, c);
	gfx_line(cx, cy - r * 0.1f, cx, cy + r * 0.5f, r * 0.17f, c, 1);
}

void ui_icon_search(float cx, float cy, float r, uint32_t c)
{
	gfx_ring(cx - r * 0.15f, cy - r * 0.15f, r * 0.55f, r * 0.17f, c);
	gfx_line(cx + r * 0.25f, cy + r * 0.25f, cx + r * 0.75f, cy + r * 0.75f, r * 0.18f, c, 1);
}

void ui_icon_play(float cx, float cy, float r, uint32_t c)
{
	gfx_triangle(cx - r * 0.6f, cy - r, cx - r * 0.6f, cy + r, cx + r, cy, c);
}

void ui_icon_refresh(float cx, float cy, float r, uint32_t c)
{
	gfx_arc(cx, cy, r * 0.7f, r * 0.2f, -0.6f, 4.4f, c, 1);
	const float ax = cx + cosf(-0.6f) * r * 0.7f, ay = cy + sinf(-0.6f) * r * 0.7f;
	gfx_triangle(ax - r * 0.32f, ay - r * 0.05f, ax + r * 0.32f, ay - r * 0.05f, ax, ay + r * 0.35f, c);
}

void ui_icon_save(float cx, float cy, float r, uint32_t c)
{
	gfx_rrect_outline(cx - r, cy - r, 2 * r, 2 * r, r * 0.2f, r * 0.16f, c);
	gfx_rect(cx - r * 0.5f, cy - r, r * 0.9f, r * 0.55f, c);
	gfx_rrect_outline(cx - r * 0.55f, cy + r * 0.05f, r * 1.1f, r * 0.75f, 1, r * 0.14f, c);
}

void ui_icon_back(float cx, float cy, float r, uint32_t c)
{
	const float t = r * 0.18f;
	gfx_arc(cx + r * 0.1f, cy + r * 0.15f, r * 0.6f, t, -(float)M_PI / 2, (float)M_PI / 2, c, 0);
	gfx_line(cx - r * 0.8f, cy - r * 0.45f, cx + r * 0.1f, cy - r * 0.45f, t, c, 1);
	gfx_line(cx - r * 0.8f, cy - r * 0.45f, cx - r * 0.4f, cy - r * 0.85f, t, c, 1);
	gfx_line(cx - r * 0.8f, cy - r * 0.45f, cx - r * 0.4f, cy - r * 0.05f, t, c, 1);
}

void ui_icon_warning(float cx, float cy, float r, uint32_t c)
{
	const float t = r * 0.2f;
	gfx_line(cx, cy - r, cx + r, cy + r * 0.8f, t, c, 1);
	gfx_line(cx + r, cy + r * 0.8f, cx - r, cy + r * 0.8f, t, c, 1);
	gfx_line(cx - r, cy + r * 0.8f, cx, cy - r, t, c, 1);
	gfx_line(cx, cy - r * 0.3f, cx, cy + r * 0.25f, t, c, 1);
	gfx_circle(cx, cy + r * 0.55f, t * 0.6f, c);
}

void ui_icon_folder(float x, float y, float s, uint32_t c)
{
	const float t = s * 0.09f;
	gfx_rrect_outline(x, y + s * 0.22f, s, s * 0.62f, s * 0.08f, t, c);
	gfx_line(x + t / 2, y + s * 0.22f, x + s * 0.12f, y + s * 0.1f, t, c, 1);
	gfx_line(x + s * 0.12f, y + s * 0.1f, x + s * 0.4f, y + s * 0.1f, t, c, 1);
	gfx_line(x + s * 0.4f, y + s * 0.1f, x + s * 0.48f, y + s * 0.22f, t, c, 1);
}

void ui_tv_ghost(float cx, float cy, float w, uint32_t c)
{
	const float h = w * 0.8f, t = w * 0.075f;
	const float x = cx - w / 2, y = cy - h / 2;
	gfx_line(x + w * 0.37f, y - h * 0.13f, x + w * 0.45f, y + h * 0.02f, t * 0.85f, c, 1);
	gfx_line(x + w * 0.63f, y - h * 0.13f, x + w * 0.55f, y + h * 0.02f, t * 0.85f, c, 1);
	gfx_rrect_outline(x, y, w, h, w * 0.2f, t, c);
	const float px = x + w * 0.27f, py = y + h * 0.5f, a = w * 0.13f;
	gfx_line(px - a, py, px + a, py, t * 0.85f, c, 1);
	gfx_line(px, py - a, px, py + a, t * 0.85f, c, 1);
	const float bx = x + w * 0.7f, by = py, d = w * 0.1f, r = w * 0.07f;
	gfx_circle(bx, by - d, r, c);
	gfx_circle(bx + d, by, r, c);
	gfx_circle(bx, by + d, r, c);
	gfx_circle(bx - d, by, r, c);
}

void ui_cover(float x, float y, float w, float h, float r, uint32_t bg, uint32_t fg, const char *mono, int mono_size, const char *caption)
{
	gfx_rrect(x, y, w, h, r, bg);
	if (mono) {
		const int size = gfx_fit_size(FONT_BLACK_ITALIC, mono_size, w * 0.8f, mono);
		gfx_text_center(FONT_BLACK_ITALIC, size, x + w / 2, y + h / 2 - size * 0.62f, fg, mono);
	}
	if (caption)
		gfx_text_wrap(FONT_MEDIUM, TS(13), x + 14, y + h - (gfx_text_width(FONT_MEDIUM, TS(13), caption) > w - 28 ? 46 : 28),
			w - 28, 18, HEXA(0xFFFFFF, 0xD8), caption, 1);
}
