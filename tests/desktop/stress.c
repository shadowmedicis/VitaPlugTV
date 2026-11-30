/*  Stability test: plays a dump with seeded random inputs and checks, along the way, that
 *   - the CPU never halts (unimplemented opcode),
 *   - a save state reloaded replays the next frames identically (video + audio + RAM),
 *   - asynchronous drawing gives the same picture as drawing in place.
 *  Meant to run under AddressSanitizer / UndefinedBehaviorSanitizer (scripts/stress.sh).
 *  stress ROM MACHINE FRAMES SEED. GPL-3.0-or-later. */
#include "vptv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rng = 1;
static uint32_t next_rand(void) { rng = rng * 1103515245u + 12345u; return rng >> 8; }

/* input held for a random 4..40 frames, menu pressed now and then */
static unsigned input_at(int f)
{
	static unsigned cur;
	static int until;
	if (f >= until) {
		const uint32_t r = next_rand();
		cur = 0;
		if (r & 1) cur |= VPTV_BTN_A;
		if (r & 2) cur |= VPTV_BTN_B;
		if ((r & 12) == 4) cur |= VPTV_BTN_LEFT;
		if ((r & 12) == 8) cur |= VPTV_BTN_RIGHT;
		if ((r & 48) == 16) cur |= VPTV_BTN_UP;
		if ((r & 48) == 32) cur |= VPTV_BTN_DOWN;
		if ((r & 0x1c0) == 0x40) cur |= VPTV_BTN_C;
		if ((r & 0x1c0) == 0x80) cur |= VPTV_BTN_D | VPTV_BTN_E;
		if ((r & 0x3e00) == 0x200) cur |= VPTV_BTN_MENU;
		until = f + 4 + (int)((r >> 14) % 37);
	}
	return cur;
}

static uint32_t run(VptvMachine *m, int frames, const unsigned *inputs, VptvRender *r)
{
	static int16_t buf[4096 * 2];
	uint32_t crc = 0;
	for (int i = 0; i < frames; i++) {
		vptv_set_input(m, 0, inputs[i]);
		vptv_run_frame(m);
		size_t n;
		while ((n = vptv_audio_read(m, buf, 4096)) > 0)
			crc = vptv_crc32(crc, buf, n * 4);
		if (r) {
			vptv_render_take(m, r);
			vptv_render_run(r);
		}
	}
	int w, h;
	const void *px = r ? vptv_render_frame(r, &w, &h) : vptv_video_frame(m, &w, &h);   /* w, h first */
	crc = vptv_crc32(crc, px, (size_t)w * h * 4);
	for (uint32_t a = 0; a < 0x2800; a++) {
		const uint16_t v = vptv_peek(m, a);
		crc = vptv_crc32(crc, &v, 2);
	}
	return crc;
}

int main(int argc, char **argv)
{
	if (argc < 5) {
		fprintf(stderr, "usage: stress ROM MACHINE FRAMES SEED\n");
		return 2;
	}
	const int frames = atoi(argv[3]);
	rng = (uint32_t)strtoul(argv[4], NULL, 0);
	VptvConfig cfg = { argv[2], argv[1], 48000 };
	VptvMachine *m = NULL, *ref = NULL;
	if (vptv_init(&m, &cfg) != VPTV_OK || vptv_init(&ref, &cfg) != VPTV_OK || vptv_set_render_async(ref, 1) != VPTV_OK) {
		fprintf(stderr, "init failed: %s\n", m ? vptv_last_error(m) : "?");
		return 1;
	}
	VptvRender *r = vptv_render_create(ref);
	unsigned *inputs = malloc(sizeof(unsigned) * (size_t)frames);
	for (int f = 0; f < frames; f++)
		inputs[f] = input_at(f);
	const size_t ssize = vptv_state_size(m);
	void *st = malloc(ssize);
	int fails = 0, checks = 0;
	static int16_t buf[4096 * 2];
	const int chunk = 1500, replay = 120;
	for (int f = 0; f < frames; f += chunk) {
		const int len = f + chunk <= frames ? chunk : frames - f;
		/* play the chunk on both machines; every 7th frame the async picture must match */
		for (int i = 0; i < len; i++) {
			vptv_set_input(m, 0, inputs[f + i]);
			vptv_set_input(ref, 0, inputs[f + i]);
			vptv_run_frame(m);
			vptv_run_frame(ref);
			while (vptv_audio_read(m, buf, 4096) > 0) {}
			while (vptv_audio_read(ref, buf, 4096) > 0) {}
			const int taken = vptv_render_take(ref, r);
			if (taken && (i % 7) == 0) {
				vptv_render_run(r);
				int w, h;
				const void *pa = vptv_video_frame(m, &w, &h);   /* w, h set before they are used */
				const uint32_t a = vptv_crc32(0, pa, (size_t)w * h * 4);
				const void *pb = vptv_render_frame(r, &w, &h);
				const uint32_t b = vptv_crc32(0, pb, (size_t)w * h * 4);
				checks++;
				if (a != b && fails++ < 5)
					fprintf(stderr, "frame %d: async picture %08x != in place %08x\n", f + i, (unsigned)b, (unsigned)a);
			}
			VptvInfo info;
			vptv_get_info(m, &info);
			if (info.halted) {
				fprintf(stderr, "frame %d: CPU halted at %06x (opcode %04x)\n", f + i, (unsigned)info.halt_pc, (unsigned)info.halt_op);
				return 1;
			}
		}
		/* save, play, reload, replay: identical */
		if (f + len + replay <= frames) {
			if (vptv_state_save(m, st, ssize) != VPTV_OK) {
				fprintf(stderr, "state save failed\n");
				return 1;
			}
			const uint32_t a = run(m, replay, inputs + f + len, NULL);
			if (vptv_state_load(m, st, ssize) != VPTV_OK) {
				fprintf(stderr, "state load failed: %s\n", vptv_last_error(m));
				return 1;
			}
			const uint32_t b = run(m, replay, inputs + f + len, NULL);
			checks++;
			if (a != b && fails++ < 5)
				fprintf(stderr, "frame %d: replay after state load differs (%08x / %08x)\n", f + len, (unsigned)a, (unsigned)b);
			/* the reference machine follows the same path */
			run(ref, replay, inputs + f + len, NULL);
			f += replay;
		}
	}
	printf("%s: %d frames, %d checks, %d failures\n", argv[1], frames, checks, fails);
	free(st);
	free(inputs);
	vptv_render_destroy(r);
	vptv_destroy(m);
	vptv_destroy(ref);
	return fails ? 1 : 0;
}
