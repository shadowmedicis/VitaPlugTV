/* Minimal PNG writer for the test bench (RGBA8888 framebuffer, R in the lowest byte). GPL-3.0-or-later. */
#ifndef VPTV_TEST_PNG_H
#define VPTV_TEST_PNG_H
#include <stdint.h>
int png_write_rgba(const char *path, const uint32_t *px, int w, int h, int scale);
#endif
