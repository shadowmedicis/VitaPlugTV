/*  "Vita cost model" benchmark: runs a dump with a fixed input script, one getpid() per frame as a
 *  marker for tests/perf/count_plugin.c. Phase "emu": CPU + sound (drawing off, as on the Vita where
 *  drawing runs on other cores); phase "draw": the same frames drawn with the async renderer only.
 *  vita_bench ROM MACHINE FRAMES PHASE [STATE]   (PHASE = emu | draw; STATE = a .resume file from the
 *  console, to measure the same scene as a console log). GPL-3.0-or-later. */
#include "vptv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static unsigned input_at(int f)
{
	unsigned in = 0;
	if ((f > 300 && f < 310) || (f > 600 && f < 610) || (f > 700 && f < 710)) in |= VPTV_BTN_A;
	if (f > 800) in |= ((f / 200) & 1) ? VPTV_BTN_RIGHT : VPTV_BTN_LEFT;
	if (f % 97 < 3) in |= VPTV_BTN_A;
	return in;
}

int main(int argc, char **argv)
{
	if (argc < 5) {
		fprintf(stderr, "usage: vita_bench ROM MACHINE FRAMES emu|draw\n");
		return 2;
	}
	const int frames = atoi(argv[3]), draw = !strcmp(argv[4], "draw");
	VptvConfig cfg = { argv[2], argv[1], 48000 };
	VptvMachine *m = NULL;
	if (vptv_init(&m, &cfg) != VPTV_OK) {
		fprintf(stderr, "init failed\n");
		return 1;
	}
	if (argc > 5) {
		FILE *f = fopen(argv[5], "rb");
		static unsigned char st[1 << 20];
		const size_t n = f ? fread(st, 1, sizeof(st), f) : 0;
		if (f)
			fclose(f);
		if (!n || vptv_state_load(m, st, n) != VPTV_OK) {
			fprintf(stderr, "state %s not loaded: %s\n", argv[5], vptv_last_error(m));
			return 1;
		}
	}
	vptv_set_render_async(m, 1);
	VptvRender *r = vptv_render_create(m);
	static int16_t buf[4096 * 2];
	getpid();   /* start mark */
	for (int f = 0; f < frames; f++) {
		vptv_set_input(m, 0, input_at(f));
		if (draw) {
			/* emulation outside the counted region is impossible in one process: count both,
			 * the script subtracts the "emu" phase frame by frame */
			vptv_run_frame(m);
			while (vptv_audio_read(m, buf, 4096) > 0) {}
			vptv_render_take(m, r);
			vptv_render_run(r);
		} else {
			vptv_run_frame(m);
			while (vptv_audio_read(m, buf, 4096) > 0) {}
			vptv_render_take(m, r);   /* the snapshot copy stays on the emulation core */
		}
		getpid();
	}
	vptv_render_destroy(r);
	vptv_destroy(m);
	return 0;
}
