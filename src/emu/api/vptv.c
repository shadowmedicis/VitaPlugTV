/*  VitaPlugTV emulation API implementation: machine profiles, ROM loading
 *  (raw .bin or MAME-style .zip), frame loop, audio resampling to the
 *  platform rate, NVRAM and save states.
 *
 *  This file is part of VitaPlugTV. GPL-3.0-or-later.
 */
#include "vptv.h"

#include "../machine/spg2xx/spg2xx.h"
#include "../machine/spg243/jakks_gkr.h"
#include "../../../third_party/rebox/zip.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#define MAX_ROM_BYTES   (8u * 1024 * 1024)     /* 4M words: the whole SPG2xx external window */
#define AUDIO_RING      8192                   /* stereo frames, power of two */
#define STATE_MAGIC     0x54535056u            /* "VPST" */
#define STATE_VERSION   1u

struct VptvMachine {
	Spg2xx spg;
	JakksGkr board;
	VptvMachineDesc desc_store;
	const VptvMachineDesc *desc;
	GkrProfile profile;       /* a copy: built-in or parsed from a driver spec */
	uint16_t *rom;
	uint32_t rom_words;
	uint32_t rom_bytes;
	uint32_t rom_crc;
	unsigned sample_rate;
	double rs_pos;                 /* resampler position in SPU samples */
	int16_t rs_prev[2];            /* last SPU sample of the previous frame */
	int16_t ring[AUDIO_RING * 2];
	uint32_t ring_head, ring_tail;
	vptv_trace_fn trace;
	void *trace_user;
	uint16_t *xram;                /* board RAM (profile xram=), battery backed: the game's NVRAM */
	uint32_t xram_words;
	char error[256];
};

/* ------------------------------------------------------------ profiles --- */

static VptvMachineDesc s_desc[8];
static int s_desc_count;

static void desc_of(const GkrProfile *p, VptvMachineDesc *d)
{
	memset(d, 0, sizeof(*d));
	snprintf(d->id, sizeof(d->id), "%s", p->id);
	snprintf(d->short_name, sizeof(d->short_name), "%s", p->short_name);
	snprintf(d->soc, sizeof(d->soc), p->soc == 110 ? "SunPlus SPG110 (PA7801)" : "SunPlus SPG24x (SPG243 / QL8041)");
	snprintf(d->source, sizeof(d->source), "%s", p->source);
	d->map_words = p->map_mask + 1;
	d->has_eeprom = p->i2c || p->e93;
	d->has_analog = 0;
	for (int i = 0; i < 4; i++)
		if (p->adc[i] == GKR_ADC_X || p->adc[i] == GKR_ADC_Y || p->adc[i] == GKR_ADC_PLUNGER)
			d->has_analog = 1;
}

static void build_desc(void)
{
	if (s_desc_count)
		return;
	for (int i = 0; i < gkr_profile_count && i < 8; i++)
		desc_of(&gkr_profiles[i], &s_desc[s_desc_count++]);
}

const VptvMachineDesc *vptv_machine_list(int *count)
{
	build_desc();
	if (count)
		*count = s_desc_count;
	return s_desc;
}

const VptvMachineDesc *vptv_machine_find(const char *id)
{
	build_desc();
	if (!id)
		return NULL;
	for (int i = 0; i < s_desc_count; i++)
		if (!strcmp(s_desc[i].id, id) || !strcmp(s_desc[i].short_name, id))
			return &s_desc[i];
	return NULL;
}

static int profile_from(const char *machine, GkrProfile *out)
{
	if (!machine)
		return -1;
	if (!strncmp(machine, "gkr:", 4))
		return gkr_profile_parse(machine, out);
	for (int i = 0; i < gkr_profile_count; i++)
		if (!strcmp(gkr_profiles[i].id, machine) || !strcmp(gkr_profiles[i].short_name, machine)) {
			*out = gkr_profiles[i];
			return 0;
		}
	return -1;
}

int vptv_machine_describe(const char *machine, VptvMachineDesc *out)
{
	GkrProfile p;
	if (profile_from(machine, &p) != 0)
		return -1;
	desc_of(&p, out);
	return 0;
}

/* -------------------------------------------------------------- utils --- */

static int fail(VptvMachine *m, int code, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(m->error, sizeof(m->error), fmt, ap);
	va_end(ap);
	return code;
}

uint32_t vptv_crc32(uint32_t crc, const void *data, size_t size)
{
	return (uint32_t)crc32(crc, (const Bytef *)data, (uInt)size);
}

static void cpu_trace(void *user, uint32_t lpc, uint16_t op, const UnspState *s)
{
	VptvMachine *m = (VptvMachine *)user;
	uint16_t regs[8];
	for (int i = 0; i < 8; i++)
		regs[i] = (uint16_t)s->r[i];
	m->trace(m->trace_user, lpc, op, regs);
}

/* ------------------------------------------------------------- create --- */

int vptv_init(VptvMachine **out, const VptvConfig *cfg)
{
	if (!out || !cfg)
		return VPTV_ERR_ARG;
	*out = NULL;
	GkrProfile prof;
	if (profile_from(cfg->machine_id, &prof) != 0)
		return VPTV_ERR_ARG;
	VptvMachine *m = (VptvMachine *)calloc(1, sizeof(*m));
	if (!m)
		return VPTV_ERR_NOMEM;
	m->profile = prof;
	desc_of(&m->profile, &m->desc_store);
	m->desc = &m->desc_store;
	m->sample_rate = cfg->sample_rate ? cfg->sample_rate : 48000;
	*out = m;
	if (cfg->rom_path) {
		const int r = vptv_load(m, cfg->rom_path);
		if (r != VPTV_OK)
			return r;   /* the machine exists: the caller reads vptv_last_error and destroys it */
	}
	return VPTV_OK;
}

void vptv_destroy(VptvMachine *m)
{
	if (!m)
		return;
	if (m->spg.rq) {
		for (int i = 0; i < m->spg.rq->count; i++)
			spg_xram_release(m->spg.rq->job[i].xram);
		spg_xram_release(m->spg.rq->xram_cur);
	}
	free(m->spg.rq);
	spg110_free_scratch(&m->spg);
	free(m->xram);
	free(m->rom);
	free(m);
}

const char *vptv_last_error(const VptvMachine *m)
{
	return m ? m->error : "no machine";
}

/* --------------------------------------------------------------- load --- */

static void attach(VptvMachine *m)
{
	SpgBoardHooks hooks;
	gkr_init(&m->board, &m->profile, &hooks);
	m->board.spg = &m->spg;
	spg2xx_init(&m->spg, m->rom, m->rom_words, m->board.profile->map_mask, &hooks);
	if (m->board.profile->soc == 110)
		spg2xx_set_soc110(&m->spg);
	if (m->board.profile->pal)
		spg2xx_set_pal(&m->spg, 1);
	if (m->board.profile->soc == 280)
		spg2xx_set_sprite_max(&m->spg, 64);
	free(m->xram);
	m->xram = NULL;
	m->xram_words = 0;
	if (m->board.profile->xram_base >= 0x4000) {
		/* MAME: NVRAM(config, "nvram", nvram_device::DEFAULT_ALL_0) */
		m->xram_words = 0x400000 - m->board.profile->xram_base;
		m->xram = (uint16_t *)calloc(m->xram_words, sizeof(uint16_t));
		if (m->xram)
			spg2xx_set_xram(&m->spg, m->xram, m->board.profile->xram_base);
		else
			m->xram_words = 0;
	}
	if (m->trace) {
		m->spg.cpu.trace = cpu_trace;
		m->spg.cpu.trace_user = m;
	}
	vptv_reset(m);
}

int vptv_load_memory(VptvMachine *m, const void *data, size_t size)
{
	if (!m || !data)
		return VPTV_ERR_ARG;
	if (size < 2 * 0x10000 || size > MAX_ROM_BYTES || (size & 1))
		return fail(m, VPTV_ERR_FORMAT, "dump size %u bytes: expected an even size between 128 KiB and 8 MiB", (unsigned)size);
	uint32_t words = (uint32_t)(size / 2), p2 = 1;
	while (p2 < words)
		p2 <<= 1;
	uint16_t *rom = (uint16_t *)calloc(p2, sizeof(uint16_t));
	if (!rom)
		return fail(m, VPTV_ERR_NOMEM, "out of memory for a %u byte dump", (unsigned)size);
	/* ROM_LOAD16_WORD_SWAP on a big-endian 16-bit space: the file holds little-endian words */
	const uint8_t *b = (const uint8_t *)data;
	for (uint32_t i = 0; i < words; i++)
		rom[i] = (uint16_t)(b[2 * i] | (b[2 * i + 1] << 8));
	/* a dump smaller than a power of two repeats (mirror), like a smaller ROM chip on the bus */
	for (uint32_t i = words; i < p2; i++)
		rom[i] = rom[i % words];
	free(m->rom);
	m->rom = rom;
	m->rom_words = p2;
	m->rom_bytes = (uint32_t)size;
	m->rom_crc = vptv_crc32(0, data, size);
	attach(m);
	return VPTV_OK;
}

static int load_zip(VptvMachine *m, const char *path)
{
	rbx_zip *z = rbx_zip_open(path);
	if (!z)
		return fail(m, VPTV_ERR_FORMAT, "%s: not a readable zip", path);
	/* the largest entry is the program ROM (GKR sets hold a single file) */
	int best = -1;
	uint32_t best_size = 0;
	for (int i = 0; i < rbx_zip_count(z); i++) {
		const rbx_zip_entry *e = rbx_zip_get(z, i);
		if (e && e->size > best_size && e->size <= MAX_ROM_BYTES) {
			best = i;
			best_size = e->size;
		}
	}
	if (best < 0) {
		rbx_zip_close(z);
		return fail(m, VPTV_ERR_FORMAT, "%s: no usable entry", path);
	}
	uint8_t *buf = (uint8_t *)malloc(best_size);
	if (!buf) {
		rbx_zip_close(z);
		return fail(m, VPTV_ERR_NOMEM, "out of memory");
	}
	const int r = rbx_zip_read(z, best, buf);
	rbx_zip_close(z);
	if (r != 0) {
		free(buf);
		return fail(m, VPTV_ERR_FORMAT, "%s: entry could not be inflated", path);
	}
	const int res = vptv_load_memory(m, buf, best_size);
	free(buf);
	return res;
}

int vptv_load(VptvMachine *m, const char *path)
{
	if (!m || !path)
		return VPTV_ERR_ARG;
	const size_t n = strlen(path);
	if (n > 4 && (!strcmp(path + n - 4, ".zip") || !strcmp(path + n - 4, ".ZIP")))
		return load_zip(m, path);
	FILE *f = fopen(path, "rb");
	if (!f)
		return fail(m, VPTV_ERR_IO, "%s: cannot open", path);
	fseek(f, 0, SEEK_END);
	const long size = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (size <= 0 || (unsigned long)size > MAX_ROM_BYTES) {
		fclose(f);
		return fail(m, VPTV_ERR_FORMAT, "%s: size %ld bytes is not a dump size", path, size);
	}
	uint8_t *buf = (uint8_t *)malloc((size_t)size);
	if (!buf) {
		fclose(f);
		return fail(m, VPTV_ERR_NOMEM, "out of memory");
	}
	const size_t got = fread(buf, 1, (size_t)size, f);
	fclose(f);
	if (got != (size_t)size) {
		free(buf);
		return fail(m, VPTV_ERR_IO, "%s: short read", path);
	}
	const int r = vptv_load_memory(m, buf, (size_t)size);
	free(buf);
	return r;
}

/* ----------------------------------------------------------- running --- */

void vptv_reset(VptvMachine *m)
{
	if (!m || !m->rom)
		return;
	spg2xx_reset(&m->spg);
	m->board.st.porta_key_mode = 0;
	m->rs_pos = 0.0;
	m->rs_prev[0] = m->rs_prev[1] = 0;
	m->ring_head = m->ring_tail = 0;
}

void vptv_set_input(VptvMachine *m, unsigned port, unsigned buttons)
{
	if (!m || port != 0 || !m->board.profile)
		return;
	gkr_set_buttons(&m->board, buttons);
}

void vptv_set_analog(VptvMachine *m, unsigned port, int axis, int value)
{
	if (!m || port != 0 || !m->board.profile)
		return;
	gkr_set_analog(&m->board, axis, value);
}

static void ring_push(VptvMachine *m, int16_t l, int16_t r)
{
	if (((m->ring_head - m->ring_tail) & 0xffffffffu) >= AUDIO_RING)
		m->ring_tail++;   /* full: drop the oldest frame (the consumer is late) */
	const uint32_t i = m->ring_head & (AUDIO_RING - 1);
	m->ring[i * 2] = l;
	m->ring[i * 2 + 1] = r;
	m->ring_head++;
}

/* Linear resampling of the frame's SPU output (70312.5 Hz) to the output rate. Deterministic. */
static void resample_frame(VptvMachine *m)
{
	const uint32_t n = m->spg.audio_raw_count;
	const int16_t *src = m->spg.audio_raw;
	const double step = 70312.5 / (double)m->sample_rate;
	double pos = m->rs_pos;
	while (pos < (double)n) {
		const int i = (int)pos;
		const double f = pos - (double)i;
		const int16_t *b = &src[i * 2];
		const int16_t *a = i > 0 ? &src[(i - 1) * 2] : m->rs_prev;
		/* interpolate between the previous sample and this one */
		const int l = (int)((double)a[0] + ((double)b[0] - (double)a[0]) * f);
		const int r = (int)((double)a[1] + ((double)b[1] - (double)a[1]) * f);
		ring_push(m, (int16_t)l, (int16_t)r);
		pos += step;
	}
	m->rs_pos = pos - (double)n;
	if (n) {
		m->rs_prev[0] = src[(n - 1) * 2];
		m->rs_prev[1] = src[(n - 1) * 2 + 1];
	}
}

int vptv_run_frame(VptvMachine *m)
{
	if (!m)
		return VPTV_ERR_ARG;
	if (!m->rom)
		return fail(m, VPTV_ERR_NOROM, "no dump loaded");
	if (m->spg.rq) {   /* work of the previous frame not taken: dropped */
		for (int i = 0; i < m->spg.rq->count; i++)
			spg_xram_release(m->spg.rq->job[i].xram);
		m->spg.rq->count = 0;
	}
	spg2xx_run_frame(&m->spg);
	resample_frame(m);
	if (m->spg.cpu.s.halted)
		return fail(m, VPTV_ERR_HALTED, "CPU halted: unimplemented opcode %04x at %06x",
			m->spg.cpu.s.bad_op[0], (unsigned)m->spg.cpu.s.bad_pc);
	return VPTV_OK;
}

const void *vptv_video_frame(const VptvMachine *m, int *w, int *h)
{
	if (w) *w = SPG_SCREEN_W;
	if (h) *h = SPG_SCREEN_H;
	return m ? m->spg.fb : NULL;
}

size_t vptv_audio_available(const VptvMachine *m)
{
	return m ? (size_t)(m->ring_head - m->ring_tail) : 0;
}

size_t vptv_audio_read(VptvMachine *m, int16_t *dst, size_t frames)
{
	if (!m || !dst)
		return 0;
	size_t n = 0;
	while (n < frames && m->ring_tail != m->ring_head) {
		const uint32_t i = m->ring_tail & (AUDIO_RING - 1);
		dst[n * 2] = m->ring[i * 2];
		dst[n * 2 + 1] = m->ring[i * 2 + 1];
		m->ring_tail++;
		n++;
	}
	return n;
}

/* --------------------------------------------------------------- NVRAM --- */

uint8_t *vptv_nvram(VptvMachine *m, size_t *size)
{
	if (m && m->xram) {   /* battery-backed board RAM (words in host order) */
		if (size) *size = (size_t)m->xram_words * 2;
		return (uint8_t *)m->xram;
	}
	if (m && m->board.profile && m->board.profile->e93) {   /* 93C66: 16-bit cells, little endian */
		if (size) *size = eeprom93_size(&m->board.st.e93);
		return m->board.st.e93.data;
	}
	if (!m || !m->board.profile || !m->board.profile->i2c) {
		if (size) *size = 0;
		return NULL;
	}
	if (size) *size = m->board.st.eeprom.data_size;
	return m->board.st.eeprom.data;
}

int vptv_nvram_dirty(VptvMachine *m, int clear)
{
	if (!m)
		return 0;
	const int e93 = m->board.profile && m->board.profile->e93;
	const int d = m->xram ? m->spg.xram_dirty : e93 ? m->board.st.e93.dirty : m->board.st.eeprom.dirty;
	if (clear) {
		if (e93)
			m->board.st.e93.dirty = 0;
		else
			m->board.st.eeprom.dirty = 0;
		m->spg.xram_dirty = 0;
	}
	return d;
}

/* ---------------------------------------------------------- save state --- */

typedef struct {
	uint32_t magic, version, rom_crc, size;
	char machine[32];
} StateHeader;

size_t vptv_state_size(const VptvMachine *m)
{
	return sizeof(StateHeader) + sizeof(SpgState) + sizeof(GkrState) + sizeof(double) + 2 * sizeof(int16_t)
		+ (m ? (size_t)m->xram_words * 2 : 0);
}

int vptv_state_save(const VptvMachine *m, void *buf, size_t size)
{
	if (!m || !buf || size < vptv_state_size(m) || !m->rom)
		return VPTV_ERR_ARG;
	uint8_t *p = (uint8_t *)buf;
	StateHeader h;
	memset(&h, 0, sizeof(h));
	h.magic = STATE_MAGIC;
	h.version = STATE_VERSION;
	h.rom_crc = m->rom_crc;
	h.size = (uint32_t)vptv_state_size(m);
	snprintf(h.machine, sizeof(h.machine), "%s", m->desc->id);
	memcpy(p, &h, sizeof(h)); p += sizeof(h);
	SpgState st = m->spg.st;
	st.cpu = m->spg.cpu.s;
	memcpy(p, &st, sizeof(st)); p += sizeof(st);
	memcpy(p, &m->board.st, sizeof(m->board.st)); p += sizeof(m->board.st);
	memcpy(p, &m->rs_pos, sizeof(double)); p += sizeof(double);
	memcpy(p, m->rs_prev, 2 * sizeof(int16_t)); p += 2 * sizeof(int16_t);
	if (m->xram)
		memcpy(p, m->xram, (size_t)m->xram_words * 2);
	return VPTV_OK;
}

int vptv_state_load(VptvMachine *m, const void *buf, size_t size)
{
	if (!m || !buf || size < vptv_state_size(m) || !m->rom)
		return VPTV_ERR_ARG;
	const uint8_t *p = (const uint8_t *)buf;
	StateHeader h;
	memcpy(&h, p, sizeof(h)); p += sizeof(h);
	if (h.magic != STATE_MAGIC || h.version != STATE_VERSION || h.size != vptv_state_size(m)
		|| h.rom_crc != m->rom_crc || strncmp(h.machine, m->desc->id, sizeof(h.machine)))
		return fail(m, VPTV_ERR_STATE, "save state from another dump, machine or version");
	memcpy(&m->spg.st, p, sizeof(SpgState)); p += sizeof(SpgState);
	memcpy(&m->board.st, p, sizeof(GkrState)); p += sizeof(GkrState);
	memcpy(&m->rs_pos, p, sizeof(double)); p += sizeof(double);
	memcpy(m->rs_prev, p, 2 * sizeof(int16_t)); p += 2 * sizeof(int16_t);
	if (m->xram)
		memcpy(m->xram, p, (size_t)m->xram_words * 2);
	spg2xx_post_load(&m->spg);
	m->ring_head = m->ring_tail = 0;
	return VPTV_OK;
}

/* --------------------------------------------------------- diagnostics --- */

void vptv_get_info(const VptvMachine *m, VptvInfo *info)
{
	memset(info, 0, sizeof(*info));
	if (!m)
		return;
	info->machine_id = m->desc->id;
	info->frame = m->spg.st.frame;
	info->cycles_last_frame = m->spg.stats.cycles;
	info->instructions = m->spg.cpu.instructions;
	info->irqs_last_frame = m->spg.stats.irqs_raised;
	info->spu_samples_last_frame = m->spg.stats.audio_samples;
	info->halted = (int)m->spg.cpu.s.halted;
	info->halt_pc = m->spg.cpu.s.bad_pc;
	info->halt_op = m->spg.cpu.s.bad_op[0];
	info->rom_bytes = m->rom_bytes;
	info->rom_crc32 = m->rom_crc;
}

void vptv_set_trace(VptvMachine *m, vptv_trace_fn fn, void *user)
{
	if (!m)
		return;
	m->trace = fn;
	m->trace_user = user;
	m->spg.cpu.trace = fn ? cpu_trace : NULL;
	m->spg.cpu.trace_user = fn ? m : NULL;
}

void vptv_set_render(VptvMachine *m, int enabled)
{
	if (m)
		m->spg.render_disabled = !enabled;
}

uint16_t vptv_peek(const VptvMachine *m, uint32_t addr)
{
	return (m && m->rom) ? spg2xx_peek(&m->spg, addr) : 0;
}

/* ------------------------------------------------------ async drawing --- */

struct VptvRender {
	Spg2xx ctx;               /* drawing only: RAM / registers come from the jobs */
	SpgRenderQueue q;
};

int vptv_set_render_async(VptvMachine *m, int on)
{
	if (!m)
		return VPTV_ERR_ARG;
	if (!on) {
		if (m->spg.rq) {
			for (int i = 0; i < m->spg.rq->count; i++)
				spg_xram_release(m->spg.rq->job[i].xram);
			spg_xram_release(m->spg.rq->xram_cur);
		}
		free(m->spg.rq);
		m->spg.rq = NULL;
		return VPTV_OK;
	}
	if (!m->spg.rq) {
		m->spg.rq = (SpgRenderQueue *)calloc(1, sizeof(SpgRenderQueue));
		if (!m->spg.rq)
			return VPTV_ERR_NOMEM;
	}
	return VPTV_OK;
}

VptvRender *vptv_render_create(const VptvMachine *m)
{
	if (!m || !m->rom)
		return NULL;
	VptvRender *r = (VptvRender *)calloc(1, sizeof(VptvRender));
	if (!r)
		return NULL;
	r->ctx.rom = m->spg.rom;
	r->ctx.rom_mask = m->spg.rom_mask;
	r->ctx.map_mask = m->spg.map_mask;
	r->ctx.xram_base = m->spg.xram_base;   /* contents come with each job */
	r->ctx.soc110 = m->spg.soc110;
	spg_renderer_init_tables(&r->ctx);
	return r;
}

static void render_release_jobs(VptvRender *r)
{
	for (int i = 0; i < r->q.count; i++) {
		spg_xram_release(r->q.job[i].xram);
		r->q.job[i].xram = NULL;
	}
	r->q.count = 0;
}

void vptv_render_destroy(VptvRender *r)
{
	if (r) {
		render_release_jobs(r);
		spg110_free_scratch(&r->ctx);
	}
	free(r);
}

int vptv_render_take(VptvMachine *m, VptvRender *r)
{
	if (!m || !r || !m->spg.rq)
		return 0;
	SpgRenderQueue *q = m->spg.rq;
	render_release_jobs(r);   /* the jobs it drew last time (the worker is done with them) */
	r->q.count = q->count;
	r->q.overflow = q->overflow;
	for (int i = 0; i < q->count; i++)
		r->q.job[i] = q->job[i];
	q->count = 0;
	return r->q.count;
}

void vptv_render_run(VptvRender *r)
{
	if (!r)
		return;
	for (int i = 0; i < r->q.count; i++)
		spg_renderer_run_job(&r->ctx, &r->q.job[i]);
	/* the jobs (and their board RAM references) are released by the next take or destroy,
	 * on the emulation thread */
	r->ctx.xram = NULL;
}

const void *vptv_render_frame(const VptvRender *r, int *w, int *h)
{
	if (w) *w = SPG_SCREEN_W;
	if (h) *h = SPG_SCREEN_H;
	if (!r)
		return NULL;
	return r->ctx.fb_target ? (const void *)r->ctx.fb_target : (const void *)r->ctx.fb;
}

void vptv_render_set_target(VptvRender *r, void *pixels, int stride)
{
	if (!r)
		return;
	r->ctx.fb_target = (uint32_t *)pixels;
	r->ctx.fb_stride = stride > 0 ? stride : SPG_SCREEN_W;
}
