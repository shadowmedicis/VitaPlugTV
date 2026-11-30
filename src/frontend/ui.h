/*  VitaPlugTV frontend: theme and widgets (drawn with platform.h only).
 *  Colors and metrics follow docs/mockups (PS Vita App Mockups), scaled from the
 *  1456x825 mockup canvas to the 960x544 screen. GPL-3.0-or-later.
 */
#ifndef VPTV_UI_H
#define VPTV_UI_H

#include "../platform/platform.h"

/* palette: night blue / electric blue / orange / white */
#define C_BG          HEX(0x0B1230)
#define C_BG_DEEP     HEX(0x070C22)
#define C_LINE        HEX(0x1C2858)
#define C_PANEL       HEX(0x111B45)
#define C_PANEL_HI    HEX(0x15214F)
#define C_PANEL_LINE  HEX(0x26346C)
#define C_ROW         HEX(0x131F4B)
#define C_ORANGE      HEX(0xFF8A00)
#define C_ORANGE_DK   HEX(0xC46A00)
#define C_BLUE        HEX(0x2167FF)
#define C_BLUE_LIGHT  HEX(0x6A97FF)
#define C_BLUE_DOT    HEX(0x3D8BFF)
#define C_YELLOW      HEX(0xFFC531)
#define C_TEXT        HEX(0xFFFFFF)
#define C_TEXT2       HEX(0xD3DAF2)
#define C_MUTED       HEX(0x8E99C4)
#define C_DIM         HEX(0x5F6B9C)
#define C_INK         HEX(0x0B1230)   /* dark text on orange / white */
#define C_TV_GHOST    HEX(0x1D2A5E)
#define C_GREEN       HEX(0x3FD68B)
#define C_RED         HEX(0xFF6B6B)

/* text size offset from the "Taille du texte" setting (0 normal, 1 large) */
extern int ui_large_text;
#define TS(n) ((n) + (ui_large_text ? 1 : 0))

typedef enum { GLYPH_CROSS, GLYPH_CIRCLE, GLYPH_SQUARE, GLYPH_TRIANGLE, GLYPH_DPAD, GLYPH_STICK, GLYPH_START, GLYPH_SELECT, GLYPH_L, GLYPH_R } Glyph;

/* ------------------------------------------------------------ touch --- */
/* Front touch panel, in screen pixels. A tap = finger lifted less than 24 px from where it
 * landed; more than that is a drag (dy = this frame's vertical motion, for scrolling lists). */
typedef struct {
	int down;                 /* finger on the panel */
	float x, y;               /* current point */
	float sx, sy;             /* where it landed */
	int dragging;
	float dy;                 /* vertical motion this frame while dragging */
	int tap;                  /* a tap ended this frame (cleared by the widget that takes it) */
	float tx, ty;             /* tap point */
} UiTouch;
extern UiTouch ui_touch;
void ui_touch_update(int down, float x, float y);
int  ui_tap(float x, float y, float w, float h);      /* takes the tap if it is inside the box */
int  ui_pressing(float x, float y, float w, float h); /* finger held inside (pressed look) */
/* footer hints touched this frame, as a bit mask of (1 << Glyph): the app turns them into keys */
extern uint32_t ui_tapped_glyphs;

/* brand */
void ui_logo_icon(float x, float y, float h, uint32_t frame_color, int swoosh);  /* TV + gamepad pictogram, h = height */
void ui_wordmark(float x, float y, int size);                                     /* "VitaPlugTV" (Plug in orange) */
float ui_wordmark_width(int size);

/* page chrome */
void ui_background(void);
/* home / splash backdrop: rows of Plug & Play pictograms (TV consoles, joysticks, game keys...),
 * drifting slowly; t = frame counter */
void ui_backdrop(uint32_t t, uint8_t alpha);
/* big touch tile (home menu): returns 1 when tapped */
int ui_tile(float x, float y, float w, float h, int icon, const char *label, const char *sub, int focused);
void ui_header(const char *crumb1, const char *crumb2);   /* logo + breadcrumb, line under it */
void ui_header_title(const char *title, const char *subtitle, int icon);  /* icon: 0 none, 1 gear, 2 pulse */
typedef struct { Glyph g; const char *label; } Hint;
void ui_footer(const Hint *hints, int n);

/* widgets */
void ui_glyph(Glyph g, float cx, float cy, float r, uint32_t c);
void ui_badge(float x, float y, const char *text, int style, int align_right); /* style 0 filled blue, 1 outline, 2 muted fill, 3 orange outline, 4 green */
float ui_badge_width(const char *text);
void ui_chip(float x, float y, float h, const char *text, int selected, int focused, float *w_out);
void ui_button(float x, float y, float w, float h, const char *text, int primary, int focused, int icon);  /* icon 1 = play */
void ui_toast(const char *text, int warning);
void ui_spinner(float cx, float cy, float r, uint32_t c, uint32_t frame);

/* icons, box of size s at (x, y) */
void ui_icon_gamepad(float x, float y, float s, uint32_t c);
void ui_icon_star(float cx, float cy, float r, uint32_t c, int filled);
void ui_icon_gear(float cx, float cy, float r, uint32_t c);
void ui_icon_pulse(float x, float y, float s, uint32_t c);
void ui_icon_info(float cx, float cy, float r, uint32_t c);
void ui_icon_search(float cx, float cy, float r, uint32_t c);
void ui_icon_play(float cx, float cy, float r, uint32_t c);
void ui_icon_refresh(float cx, float cy, float r, uint32_t c);
void ui_icon_save(float cx, float cy, float r, uint32_t c);
void ui_icon_back(float cx, float cy, float r, uint32_t c);
void ui_icon_warning(float cx, float cy, float r, uint32_t c);
void ui_icon_folder(float x, float y, float s, uint32_t c);
void ui_tv_ghost(float cx, float cy, float w, uint32_t c);   /* the big outlined TV of the home screen */

/* generic cover (monogram on a colored tile) */
void ui_cover(float x, float y, float w, float h, float r, uint32_t bg, uint32_t fg, const char *mono, int mono_size, const char *caption);

#endif
