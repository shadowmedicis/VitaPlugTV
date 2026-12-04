/*  Machine tests on the original test card ROM (tests/roms/testcard.s):
 *  cold boot + CPU self test, vblank and 1024 Hz interrupt rates, tile/sprite/palette
 *  output, input port A, SPU tone, reset / reload / save-state determinism and the
 *  golden hashes shared with the Vita autotest.
 *
 *    test_machine testcard.bin golden.txt [out.png]     (VPTV_UPDATE_GOLDEN=1 rewrites golden.txt)
 *
 *  Part of VitaPlugTV, GPL-3.0-or-later.
 */
#include "vptv.h"
#include "../desktop/png.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, passes;
#define CHECK(c, ...) do { if (c) passes++; else { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static VptvMachine *boot(const char *rom)
{
	VptvMachine *m = NULL;
	VptvConfig cfg = { "jakks_gkr_mv_i2c", rom, 48000 };
	if (vptv_init(&m, &cfg) != VPTV_OK) {
		printf("cannot load %s: %s\n", rom, m ? vptv_last_error(m) : "?");
		exit(1);
	}
	return m;
}

/* runs n frames with the given buttons; returns the CRC32 of the audio produced, fills stats */
static uint32_t run(VptvMachine *m, int n, unsigned buttons, long *energy, int *crossings)
{
	static int16_t buf[4096 * 2];
	uint32_t crc = 0;
	long e = 0;
	int cross = 0, prev = 0;
	for (int f = 0; f < n; f++) {
		vptv_set_input(m, 0, buttons);
		if (vptv_run_frame(m) != VPTV_OK) {
			printf("frame failed: %s\n", vptv_last_error(m));
			fails++;
			return 0;
		}
		size_t k;
		while ((k = vptv_audio_read(m, buf, 4096)) > 0) {
			crc = vptv_crc32(crc, buf, k * 4);
			for (size_t i = 0; i < k; i++) {
				const int s = buf[i * 2];
				e += s < 0 ? -s : s;
				const int sign = s > 0 ? 1 : (s < 0 ? -1 : 0);
				if (sign && prev && sign != prev)
					cross++;
				if (sign)
					prev = sign;
			}
		}
	}
	if (energy) *energy = e;
	if (crossings) *crossings = cross;
	return crc;
}

static uint32_t video_crc(const VptvMachine *m)
{
	int w, h;
	const void *fb = vptv_video_frame(m, &w, &h);
	return vptv_crc32(0, fb, (size_t)w * h * 4);
}

static uint32_t pixel(const VptvMachine *m, int x, int y)
{
	int w, h;
	const uint32_t *fb = vptv_video_frame(m, &w, &h);
	return fb[y * w + x] & 0x00ffffff;
}

int main(int argc, char **argv)
{
	if (argc < 3) {
		printf("usage: test_machine testcard.bin golden.txt [out.png]\n");
		return 2;
	}
	const char *rom = argv[1];

	/* ---- cold boot ---- */
	VptvMachine *m = boot(rom);
	long energy;
	int crossings;
	const uint32_t audio_quiet = run(m, 120, 0, &energy, &crossings);
	(void)audio_quiet;
	VptvInfo info;
	vptv_get_info(m, &info);
	CHECK(!info.halted, "CPU halted at %06x op %04x", info.halt_pc, info.halt_op);
	CHECK(vptv_peek(m, 0x0008) == 0x600d, "boot self test result %04x (0x600d expected)", vptv_peek(m, 0x0008));
	const uint16_t frames = vptv_peek(m, 0x0000), ticks = vptv_peek(m, 0x0001);
	CHECK(frames >= 118 && frames <= 120, "vblank IRQs in 120 frames: %u", frames);
	const double ratio = frames ? (double)ticks / frames : 0;
	CHECK(ratio > 16.8 && ratio < 17.3, "1024 Hz IRQs per frame: %.2f (17.07 expected)", ratio);
	CHECK(energy == 0, "silence without input (energy %ld)", energy);
	CHECK(info.cycles_last_frame >= 449990 && info.cycles_last_frame <= 450010, "cycles per frame %u", info.cycles_last_frame);
	CHECK(info.spu_samples_last_frame >= 1171 && info.spu_samples_last_frame <= 1173, "SPU samples per frame %u", info.spu_samples_last_frame);

	/* ---- picture ---- */
	CHECK(pixel(m, 20, 40) == 0xffffff, "white bar at (20,40): %06x", pixel(m, 20, 40));
	CHECK(pixel(m, 60, 40) == 0x00ffff, "yellow bar (RGBA R low): %06x", pixel(m, 60, 40));
	CHECK(pixel(m, 300, 40) == 0x000000, "black bar: %06x", pixel(m, 300, 40));
	CHECK(pixel(m, 100, 4) == 0x311008, "navy top band: %06x", pixel(m, 100, 4));
	int text_px = 0;
	for (int x = 80; x < 240; x++)
		for (int y = 8; y < 16; y++)
			text_px += pixel(m, x, y) == 0xffffff;
	CHECK(text_px > 100, "title text drawn (%d white pixels)", text_px);
	int sprite_px = 0;
	for (int y = 0; y < 240; y++)
		for (int x = 0; x < 320; x++)
			sprite_px += pixel(m, x, y) == 0x42c6ff;   /* light orange 0x7f08 (sprite palette only) */
	CHECK(sprite_px > 20, "sprite drawn (%d light orange pixels)", sprite_px);

	const uint32_t v120 = video_crc(m);
	if (argc > 3) {
		int w, h;
		png_write_rgba(argv[3], vptv_video_frame(m, &w, &h), w, h, 2);
	}

	/* ---- input + sound: hold A then RIGHT ---- */
	const uint16_t x0 = vptv_peek(m, 0x0003);
	const uint32_t audio_a = run(m, 30, VPTV_BTN_A | VPTV_BTN_RIGHT, &energy, &crossings);
	CHECK(vptv_peek(m, 0x0002) == 0x1800, "port A read by the game: %04x", vptv_peek(m, 0x0002));
	CHECK(vptv_peek(m, 0x0003) != x0, "sprite moved");
	CHECK(energy > 1000000, "tone while A is held (energy %ld)", energy);
	/* 440 Hz over 30 frames (0.5 s): ~440 sign changes */
	CHECK(crossings > 400 && crossings < 480, "square wave ~440 Hz: %d sign changes in 0.5 s", crossings);
	run(m, 5, 0, NULL, NULL);
	run(m, 10, 0, &energy, NULL);
	CHECK(energy == 0, "tone stops on release (energy %ld)", energy);

	/* ---- determinism: reset, reload ---- */
	vptv_reset(m);
	run(m, 120, 0, NULL, NULL);
	CHECK(video_crc(m) == v120, "reset reproduces frame 120");
	CHECK(vptv_load(m, rom) == VPTV_OK, "reload");
	run(m, 120, 0, NULL, NULL);
	CHECK(video_crc(m) == v120, "reload reproduces frame 120");

	/* ---- save state round trip ---- */
	const size_t ss = vptv_state_size(m);
	void *state = malloc(ss);
	CHECK(vptv_state_save(m, state, ss) == VPTV_OK, "state save");
	const uint32_t a1 = run(m, 60, VPTV_BTN_A | VPTV_BTN_DOWN, NULL, NULL);
	const uint32_t h1 = video_crc(m);
	CHECK(vptv_state_load(m, state, ss) == VPTV_OK, "state load");
	const uint32_t a2 = run(m, 60, VPTV_BTN_A | VPTV_BTN_DOWN, NULL, NULL);
	CHECK(video_crc(m) == h1 && a1 == a2, "state load reproduces video and audio");
	free(state);

	/* ---- golden hashes (shared with the Vita autotest) ---- */
	char line[256];
	uint32_t gv = 0, ga = 0;
	int have = 0;
	FILE *g = fopen(argv[2], "r");
	if (g) {
		while (fgets(line, sizeof(line), g)) {
			if (sscanf(line, "video_frame120 %x", &gv) == 1) have |= 1;
			if (sscanf(line, "audio_a30 %x", &ga) == 1) have |= 2;
		}
		fclose(g);
	}
	if (getenv("VPTV_UPDATE_GOLDEN") || have != 3) {
		g = fopen(argv[2], "w");
		if (g) {
			fprintf(g, "# tests/roms/testcard.s on jakks_gkr_mv_i2c, 48 kHz (written by test_machine)\n");
			fprintf(g, "video_frame120 %08x\naudio_a30 %08x\n", v120, audio_a);
			fclose(g);
		}
		printf("golden hashes written: video %08x audio %08x\n", v120, audio_a);
	} else {
		CHECK(gv == v120, "golden video %08x, got %08x", gv, v120);
		CHECK(ga == audio_a, "golden audio %08x, got %08x", ga, audio_a);
	}

	vptv_destroy(m);

	/* ---- driver options: PAL (50 Hz, 540000 cycles, PAL flag) and SPG28x (64 sprites) ---- */
	{
		static const char *pal_spec = "gkr:map=1m;eeprom=1;up=8000;down=4000;left=2000;right=1000;a=0800;b=0400;"
			"c=0200;d=0100;menu=0020;p3=fffe;adc=----;center=000;pal=1;soc=28x;name=pal-test";
		VptvMachine *p = NULL;
		VptvConfig pc = { pal_spec, argv[1], 48000 };
		CHECK(vptv_init(&p, &pc) == VPTV_OK, "PAL / SPG28x spec loads");
		if (p) {
			for (int f = 0; f < 10; f++)
				vptv_run_frame(p);
			VptvInfo pi;
			vptv_get_info(p, &pi);
			CHECK(pi.cycles_last_frame == 540000, "PAL frame: %u cycles", pi.cycles_last_frame);
			CHECK(pi.spu_samples_last_frame >= 1405 && pi.spu_samples_last_frame <= 1407, "PAL frame: %u SPU samples (20 ms)", pi.spu_samples_last_frame);
			CHECK(vptv_peek(p, 0x0008) == 0x600d, "test card self test on the PAL / SPG28x machine");
			vptv_destroy(p);
		}
	}
	printf("machine: %d passed, %d failed\n", passes, fails);
	return fails ? 1 : 0;
}
