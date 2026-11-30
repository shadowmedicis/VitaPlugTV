/* emu-api contract without a dump: argument checks and error codes. Part of VitaPlugTV, GPL-3.0-or-later. */
#include "vptv.h"

#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
	VptvMachine *m = NULL;
	VptvConfig bad = { "no_such_machine", NULL, 48000 };
	CHECK(vptv_init(&m, &bad) == VPTV_ERR_ARG && m == NULL, "unknown machine rejected");

	int n = 0;
	const VptvMachineDesc *d = vptv_machine_list(&n);
	CHECK(n >= 2 && d, "machine list");
	CHECK(vptv_machine_find("spg243") && !strcmp(vptv_machine_find("spg243")->id, "jakks_gkr_mv_i2c"), "short name lookup");

	VptvMachineDesc dd;
	CHECK(vptv_machine_describe("gkr:map=2m;eeprom=1;a=0400;b=0800;menu=0020;p3=0008;adc=xxyy;center=800;name=test", &dd) == 0
		&& dd.map_words == 0x200000 && dd.has_eeprom && dd.has_analog && !strcmp(dd.short_name, "test"), "driver spec parsed");
	CHECK(vptv_machine_describe("gkr:map=3m", &dd) != 0, "bad map rejected");
	CHECK(vptv_machine_describe("gkr:bogus=1", &dd) != 0, "unknown key rejected");
	CHECK(vptv_machine_describe("jakks_gkr_sw_i2c", &dd) == 0 && dd.has_analog, "built-in describe");

	VptvConfig cfg = { "jakks_gkr_mv_i2c", NULL, 48000 };
	CHECK(vptv_init(&m, &cfg) == VPTV_OK && m, "init without a dump");
	CHECK(vptv_run_frame(m) == VPTV_ERR_NOROM, "run without a dump");
	CHECK(vptv_load(m, "/nonexistent/file.bin") == VPTV_ERR_IO, "missing file");
	static uint8_t tiny[100];
	CHECK(vptv_load_memory(m, tiny, sizeof(tiny)) == VPTV_ERR_FORMAT, "too small");
	CHECK(strlen(vptv_last_error(m)) > 0, "error message set");
	int16_t buf[8];
	CHECK(vptv_audio_read(m, buf, 4) == 0, "no audio before running");
	int w = 0, h = 0;
	CHECK(vptv_video_frame(m, &w, &h) && w == 320 && h == 240, "framebuffer geometry");
	CHECK(vptv_crc32(0, "123456789", 9) == 0xcbf43926u, "crc32 check value");
	vptv_destroy(m);
	vptv_destroy(NULL);

	printf("api: %s\n", fails ? "FAILED" : "all passed");
	return fails ? 1 : 0;
}
