/* VitaCell - crisp TrueType text (exact-size glyphs, 1:1 drawing). See text.c. */
#ifndef VPTV_TEXT_H
#define VPTV_TEXT_H

typedef struct vptv_font vptv_font;

vptv_font *vptv_font_load(const char *path);
void vptv_font_free(vptv_font *f);
void vptv_text_shutdown(void);
/* y is the baseline. Both return the advance width in pixels, or -1 when the glyph cache
 * is full (the caller then uses vita2d's font code for that string). */
int vptv_font_draw(vptv_font *f, int x, int base, unsigned color, int size, const char *s);
int vptv_font_width(vptv_font *f, int size, const char *s);

#endif
