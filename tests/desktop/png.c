/* Minimal PNG writer (RGB, zlib-compressed IDAT). Part of VitaPlugTV, GPL-3.0-or-later. */
#include "png.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

static void be32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }

static void chunk(FILE *f, const char *type, const uint8_t *data, uint32_t len)
{
	uint8_t hdr[8];
	be32(hdr, len);
	memcpy(hdr + 4, type, 4);
	fwrite(hdr, 1, 8, f);
	if (len)
		fwrite(data, 1, len, f);
	uint32_t crc = crc32(0, (const Bytef *)type, 4);
	if (len)
		crc = crc32(crc, data, len);
	uint8_t c[4];
	be32(c, crc);
	fwrite(c, 1, 4, f);
}

int png_write_rgba(const char *path, const uint32_t *px, int w, int h, int scale)
{
	if (scale < 1)
		scale = 1;
	const int W = w * scale, H = h * scale;
	const size_t row = (size_t)W * 3 + 1;
	uint8_t *raw = malloc(row * H);
	if (!raw)
		return -1;
	for (int y = 0; y < H; y++) {
		uint8_t *r = raw + row * y;
		r[0] = 0;
		for (int x = 0; x < W; x++) {
			const uint32_t p = px[(y / scale) * w + x / scale];
			r[1 + x * 3] = p & 0xff;
			r[2 + x * 3] = (p >> 8) & 0xff;
			r[3 + x * 3] = (p >> 16) & 0xff;
		}
	}
	uLongf zlen = compressBound(row * H);
	uint8_t *z = malloc(zlen);
	if (!z || compress2(z, &zlen, raw, row * H, 6) != Z_OK) {
		free(raw);
		free(z);
		return -1;
	}
	FILE *f = fopen(path, "wb");
	if (!f) {
		free(raw);
		free(z);
		return -1;
	}
	static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
	fwrite(sig, 1, 8, f);
	uint8_t ihdr[13];
	be32(ihdr, W);
	be32(ihdr + 4, H);
	ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
	chunk(f, "IHDR", ihdr, 13);
	chunk(f, "IDAT", z, (uint32_t)zlen);
	chunk(f, "IEND", NULL, 0);
	fclose(f);
	free(raw);
	free(z);
	return 0;
}
