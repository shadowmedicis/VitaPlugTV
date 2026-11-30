/*  Asynchronous drawing must give the same pictures as drawing in place:
 *  runs a dump twice (sync / async, same inputs) and compares every frame's CRC.
 *  test_async ROM MACHINE FRAMES. GPL-3.0-or-later. */
#include "vptv.h"

#include <stdio.h>
#include <stdlib.h>

static unsigned input_at(int f)
{
	unsigned in = 0;
	if ((f > 100 && f < 110) || (f > 300 && f < 310) || (f > 400 && f < 410)) in |= VPTV_BTN_A | VPTV_BTN_MENU;
	if (f > 450 && f < 900) in |= VPTV_BTN_RIGHT;
	if (f > 600 && f < 700) in |= VPTV_BTN_B;
	return in;
}

int main(int argc, char **argv)
{
	if (argc < 4) {
		fprintf(stderr, "usage: test_async ROM MACHINE FRAMES\n");
		return 2;
	}
	const int frames = atoi(argv[3]);
	VptvConfig cfg = { argv[2], argv[1], 48000 };
	VptvMachine *a = NULL, *b = NULL;
	if (vptv_init(&a, &cfg) != VPTV_OK || vptv_init(&b, &cfg) != VPTV_OK || vptv_set_render_async(b, 1) != VPTV_OK) {
		fprintf(stderr, "init failed\n");
		return 1;
	}
	VptvRender *r = vptv_render_create(b);
	static int16_t buf[4096 * 2];
	int bad = 0, drawn = 0;
	for (int f = 0; f < frames; f++) {
		vptv_set_input(a, 0, input_at(f));
		vptv_set_input(b, 0, input_at(f));
		vptv_run_frame(a);
		vptv_run_frame(b);
		while (vptv_audio_read(a, buf, 4096) > 0) {}
		while (vptv_audio_read(b, buf, 4096) > 0) {}
		drawn += vptv_render_take(b, r) > 0;
		vptv_render_run(r);
		int w, h;
		/* the frame pointer first: argument evaluation order is unspecified (w, h are set by the call) */
		const void *pa = vptv_video_frame(a, &w, &h);
		const uint32_t ca = vptv_crc32(0, pa, (size_t)w * h * 4);
		const void *pb = vptv_render_frame(r, &w, &h);
		const uint32_t cb = vptv_crc32(0, pb, (size_t)w * h * 4);
		if (ca != cb && bad++ < 5)
			fprintf(stderr, "frame %d: sync %08x async %08x\n", f, (unsigned)ca, (unsigned)cb);
	}
	printf("%s: %d frames, %d drawn asynchronously, %d different\n", argv[1], frames, drawn, bad);
	vptv_render_destroy(r);
	vptv_destroy(a);
	vptv_destroy(b);
	return bad ? 1 : 0;
}
