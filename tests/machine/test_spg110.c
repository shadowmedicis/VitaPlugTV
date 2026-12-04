/*  Machine tests of the SPG110 SoC (machine spec "soc=110") on the original test program
 *  tests/roms/spg110test.s: video DMA and its busy flag, vblank / raster / 1024 Hz interrupts on
 *  their SPG110 lines, HSL palette, tile pages, sprite, SPU phase register, save-state
 *  determinism and golden hashes.
 *
 *    test_spg110 spg110test.bin golden.txt [out.png]     (VPTV_UPDATE_GOLDEN=1 rewrites golden.txt)
 *
 *  Part of VitaPlugTV, GPL-3.0-or-later.
 */
#include "vptv.h"
#include "../desktop/png.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SPEC "gkr:soc=110;map=4m;pa=plain;p3=0;name=spg110"

static int fails, passes;
#define CHECK(c, ...) do { if (c) passes++; else { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint32_t run(VptvMachine *m, int n)
{
	static int16_t buf[4096 * 2];
	uint32_t crc = 0;
	for (int f = 0; f < n; f++) {
		if (vptv_run_frame(m) != VPTV_OK) {
			printf("frame failed: %s\n", vptv_last_error(m));
			fails++;
			return 0;
		}
		size_t k;
		while ((k = vptv_audio_read(m, buf, 4096)) > 0)
			crc = vptv_crc32(crc, buf, k * 4);
	}
	return crc;
}

static uint32_t video_crc(const VptvMachine *m)
{
	int w, h;
	const void *fb = vptv_video_frame(m, &w, &h);
	return vptv_crc32(0, fb, (size_t)w * h * 4);
}

int main(int argc, char **argv)
{
	if (argc < 3) {
		printf("usage: test_spg110 spg110test.bin golden.txt [out.png]\n");
		return 2;
	}
	VptvMachine *m = NULL;
	VptvConfig cfg = { SPEC, argv[1], 48000 };
	if (vptv_init(&m, &cfg) != VPTV_OK) {
		printf("cannot load %s: %s\n", argv[1], m ? vptv_last_error(m) : "?");
		return 1;
	}
	VptvMachineDesc d;
	CHECK(vptv_machine_describe(SPEC, &d) == 0 && strstr(d.soc, "SPG110") != NULL, "machine description names the SPG110");

	const uint32_t audio_a = run(m, 120);
	const uint32_t v120 = video_crc(m);
	const unsigned frames = vptv_peek(m, 0x0000), rasters = vptv_peek(m, 0x0001), ticks = vptv_peek(m, 0x0002);
	CHECK(vptv_peek(m, 0x0003) == 0x600d, "every video DMA busy then done (got %04x)", vptv_peek(m, 0x0003));
	CHECK(frames >= 118 && frames <= 120, "vblank IRQ0 count %u", frames);
	CHECK(rasters + 1 >= frames && rasters <= frames, "raster IRQ count %u for %u frames", rasters, frames);
	/* 1024 Hz on IRQ5 (SPG24x: IRQ6), from the moment interrupts are on */
	CHECK(ticks >= 1990 && ticks <= 2050, "1024 Hz IRQ5 ticks %u in 2 s", ticks);
	CHECK(vptv_peek(m, 0x1000) == 0 && vptv_peek(m, 0x2300) == 0, "no RAM between 0x1000 and 0x1fff, nor at 0x2300");

	/* the picture: background, page 0 band, page 1 frame over page 0, transparent centre, sprite */
	int w, h;
	const uint32_t *fb = vptv_video_frame(m, &w, &h);
	int colours = 0;
	uint32_t seen[16];
	for (int i = 0; i < w * h && colours < 16; i += 7) {
		int k = 0;
		while (k < colours && seen[k] != fb[i]) k++;
		if (k == colours) seen[colours++] = fb[i];
	}
	CHECK(colours >= 5, "picture has %d colours (checker, band, frame, sprite)", colours);

	/* save-state round trip: same pictures and sound after a load */
	const size_t ss = vptv_state_size(m);
	void *state = malloc(ss);
	CHECK(vptv_state_save(m, state, ss) == VPTV_OK, "state save");
	const uint32_t a1 = run(m, 60);
	const uint32_t h1 = video_crc(m);
	CHECK(vptv_state_load(m, state, ss) == VPTV_OK, "state load");
	const uint32_t a2 = run(m, 60);
	CHECK(video_crc(m) == h1 && a1 == a2, "state load reproduces video and audio");
	free(state);

	/* golden hashes */
	if (argc > 3)
		png_write_rgba(argv[3], fb, w, h, 1);
	unsigned gv = 0, ga = 0;
	int have = 0;
	FILE *g = fopen(argv[2], "r");
	if (g) {
		char line[128];
		while (fgets(line, sizeof(line), g)) {
			if (sscanf(line, "video_frame120 %x", &gv) == 1) have |= 1;
			if (sscanf(line, "audio_a120 %x", &ga) == 1) have |= 2;
		}
		fclose(g);
	}
	if (getenv("VPTV_UPDATE_GOLDEN") || have != 3) {
		g = fopen(argv[2], "w");
		if (g) {
			fprintf(g, "# tests/roms/spg110test.s on %s, 48 kHz (written by test_spg110)\n", SPEC);
			fprintf(g, "video_frame120 %08x\naudio_a120 %08x\n", v120, audio_a);
			fclose(g);
		}
		printf("golden hashes written: video %08x audio %08x\n", v120, audio_a);
	} else {
		CHECK(gv == v120, "golden video %08x, got %08x", gv, v120);
		CHECK(ga == audio_a, "golden audio %08x, got %08x", ga, audio_a);
	}
	vptv_destroy(m);
	printf("%d passed, %d failed\n", passes, fails);
	return fails ? 1 : 0;
}
