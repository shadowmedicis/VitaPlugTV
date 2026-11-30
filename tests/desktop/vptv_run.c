/*  vptv_run - desktop test bench for the VitaPlugTV core (no Vita code).
 *
 *    vptv_run --rom FILE [--machine ID] [--frames N] [--input SPEC]
 *             [--png-every K --out DIR] [--png-last FILE] [--wav FILE]
 *             [--trace FILE] [--trace-from F] [--trace-frames N] [--hash] [--quiet]
 *
 *  --input SPEC: comma-separated "first-last:BUTTONS" (frames, inclusive), BUTTONS from
 *                UDLRABCDM, e.g. "60-120:A,200-260:R"
 *  --hash      : prints CRC32 of the last framebuffer and of the whole audio output
 *  --trace     : one line per instruction "frame pc op sp r1 r2 r3 r4 bp sr" (hex),
 *                for tools/trace_compare/trace_compare.py
 *
 *  Part of VitaPlugTV, GPL-3.0-or-later.
 */
#include "vptv.h"
#include "png.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct { int first, last; unsigned buttons; } InputSpan;

static InputSpan g_spans[64];
static int g_nspans;
static FILE *g_trace;
static uint32_t g_frame;

static unsigned parse_buttons(const char *s)
{
	unsigned b = 0;
	for (; *s && *s != ','; s++) {
		switch (*s) {
		case 'U': b |= VPTV_BTN_UP; break;
		case 'D': b |= VPTV_BTN_DOWN; break;
		case 'L': b |= VPTV_BTN_LEFT; break;
		case 'R': b |= VPTV_BTN_RIGHT; break;
		case 'A': b |= VPTV_BTN_A; break;
		case 'B': b |= VPTV_BTN_B; break;
		case 'C': b |= VPTV_BTN_C; break;
		case 'X': b |= VPTV_BTN_D; break;   /* button D (X avoids the clash with Down) */
		case 'M': b |= VPTV_BTN_MENU; break;
		default: break;
		}
	}
	return b;
}

static void parse_input(const char *spec)
{
	const char *p = spec;
	while (*p && g_nspans < 64) {
		InputSpan s;
		if (sscanf(p, "%d-%d:", &s.first, &s.last) != 2)
			break;
		const char *c = strchr(p, ':');
		if (!c)
			break;
		s.buttons = parse_buttons(c + 1);
		g_spans[g_nspans++] = s;
		p = strchr(c, ',');
		if (!p)
			break;
		p++;
	}
}

static unsigned buttons_at(int frame)
{
	unsigned b = 0;
	for (int i = 0; i < g_nspans; i++)
		if (frame >= g_spans[i].first && frame <= g_spans[i].last)
			b |= g_spans[i].buttons;
	return b;
}

static void trace_cb(void *user, uint32_t pc, uint16_t op, const uint16_t r[8])
{
	(void)user;
	fprintf(g_trace, "%u %06x %04x %04x %04x %04x %04x %04x %04x %04x\n", g_frame, pc, op,
		r[0], r[1], r[2], r[3], r[4], r[5], r[6]);
}

static void wav_header(FILE *f, uint32_t frames, unsigned rate)
{
	const uint32_t data = frames * 4;
	uint8_t h[44] = { 'R', 'I', 'F', 'F' };
	#define LE32(o, v) do { h[o] = (v) & 0xff; h[o+1] = ((v) >> 8) & 0xff; h[o+2] = ((v) >> 16) & 0xff; h[o+3] = ((v) >> 24) & 0xff; } while (0)
	LE32(4, 36 + data);
	memcpy(h + 8, "WAVEfmt ", 8);
	LE32(16, 16);
	h[20] = 1; h[22] = 2;
	LE32(24, rate);
	LE32(28, rate * 4);
	h[32] = 4; h[34] = 16;
	memcpy(h + 36, "data", 4);
	LE32(40, data);
	fseek(f, 0, SEEK_SET);
	fwrite(h, 1, 44, f);
}

int main(int argc, char **argv)
{
	const char *rom = NULL, *machine = "jakks_gkr_mv_i2c", *out_dir = NULL, *png_last = NULL, *wav = NULL, *trace = NULL;
	int frames = 300, png_every = 0, do_hash = 0, quiet = 0, trace_from = 0, trace_frames = 1;
	for (int i = 1; i < argc; i++) {
		const char *a = argv[i];
		const char *v = i + 1 < argc ? argv[i + 1] : NULL;
		if (!strcmp(a, "--rom") && v) { rom = v; i++; }
		else if (!strcmp(a, "--machine") && v) { machine = v; i++; }
		else if (!strcmp(a, "--frames") && v) { frames = atoi(v); i++; }
		else if (!strcmp(a, "--input") && v) { parse_input(v); i++; }
		else if (!strcmp(a, "--png-every") && v) { png_every = atoi(v); i++; }
		else if (!strcmp(a, "--out") && v) { out_dir = v; i++; }
		else if (!strcmp(a, "--png-last") && v) { png_last = v; i++; }
		else if (!strcmp(a, "--wav") && v) { wav = v; i++; }
		else if (!strcmp(a, "--trace") && v) { trace = v; i++; }
		else if (!strcmp(a, "--trace-from") && v) { trace_from = atoi(v); i++; }
		else if (!strcmp(a, "--trace-frames") && v) { trace_frames = atoi(v); i++; }
		else if (!strcmp(a, "--hash")) do_hash = 1;
		else if (!strcmp(a, "--quiet")) quiet = 1;
		else if (!strcmp(a, "--list")) {
			int n;
			const VptvMachineDesc *d = vptv_machine_list(&n);
			for (int k = 0; k < n; k++)
				printf("%-18s %-10s %s\n", d[k].id, d[k].short_name, d[k].source);
			return 0;
		} else {
			fprintf(stderr, "unknown option %s (see the header of tests/desktop/vptv_run.c)\n", a);
			return 2;
		}
	}
	if (!rom) {
		fprintf(stderr, "usage: vptv_run --rom FILE [--machine ID] [--frames N] [--hash] ... (--list for machines)\n");
		return 2;
	}

	VptvConfig cfg = { machine, rom, 48000 };
	VptvMachine *m = NULL;
	int r = vptv_init(&m, &cfg);
	if (r != VPTV_OK) {
		fprintf(stderr, "init failed (%d): %s\n", r, m ? vptv_last_error(m) : "unknown machine");
		vptv_destroy(m);
		return 1;
	}

	FILE *wf = NULL;
	if (wav) {
		wf = fopen(wav, "wb");
		if (wf)
			fseek(wf, 44, SEEK_SET);
	}
	if (trace)
		g_trace = fopen(trace, "w");

	uint32_t audio_crc = 0, audio_frames = 0;
	int16_t abuf[4096 * 2];
	const clock_t t0 = clock();
	int status = 0;
	for (int f = 0; f < frames; f++) {
		g_frame = (uint32_t)f;
		if (g_trace && f == trace_from)
			vptv_set_trace(m, trace_cb, NULL);
		if (g_trace && f == trace_from + trace_frames)
			vptv_set_trace(m, NULL, NULL);
		vptv_set_input(m, 0, buttons_at(f));
		r = vptv_run_frame(m);
		size_t n;
		while ((n = vptv_audio_read(m, abuf, 4096)) > 0) {
			audio_crc = vptv_crc32(audio_crc, abuf, n * 4);
			audio_frames += (uint32_t)n;
			if (wf)
				fwrite(abuf, 4, n, wf);
		}
		if (png_every && out_dir && (f + 1) % png_every == 0) {
			char path[512];
			snprintf(path, sizeof(path), "%s/frame%05d.png", out_dir, f + 1);
			int w, h;
			png_write_rgba(path, vptv_video_frame(m, &w, &h), w, h, 2);
		}
		if (r != VPTV_OK) {
			fprintf(stderr, "frame %d: %s\n", f, vptv_last_error(m));
			status = 3;
			break;
		}
	}
	const double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;

	int w, h;
	const uint32_t *fb = vptv_video_frame(m, &w, &h);
	if (png_last)
		png_write_rgba(png_last, fb, w, h, 2);
	if (wf) {
		wav_header(wf, audio_frames, 48000);
		fclose(wf);
	}
	if (g_trace)
		fclose(g_trace);

	VptvInfo info;
	vptv_get_info(m, &info);
	if (!quiet) {
		printf("machine      %s\n", info.machine_id);
		printf("rom          %u bytes, crc32 %08x\n", info.rom_bytes, info.rom_crc32);
		printf("frames       %u (%.1f emulated fps on this host, %.3f s)\n", info.frame, secs > 0 ? info.frame / secs : 0.0, secs);
		printf("instructions %llu (%.0f per frame)\n", (unsigned long long)info.instructions, info.frame ? (double)info.instructions / info.frame : 0.0);
		printf("cpu cycles   %u last frame, irqs %u, spu samples %u\n", info.cycles_last_frame, info.irqs_last_frame, info.spu_samples_last_frame);
		printf("audio        %u frames at 48000 Hz\n", audio_frames);
		if (info.halted)
			printf("HALTED       opcode %04x at %06x\n", info.halt_op, info.halt_pc);
	}
	if (do_hash)
		printf("video_crc32 %08x\naudio_crc32 %08x\n", vptv_crc32(0, fb, (size_t)w * h * 4), audio_crc);
	vptv_destroy(m);
	return status;
}
