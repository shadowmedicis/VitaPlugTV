/*  VitaPlugTV frontend: main loop, input, navigation, emulation session, metrics.
 *  GPL-3.0-or-later.
 */
#include "app.h"
#include "gamemeta.h"
#include "update.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REPEAT_DELAY_US 320000
#define REPEAT_RATE_US   75000

/* ----------------------------------------------------------- navigation --- */

void app_push(App *a, ScreenId s)
{
	if (a->depth < 8)
		a->stack[a->depth++] = a->screen;
	a->screen = s;
}

void app_pop(App *a)
{
	a->screen = a->depth > 0 ? a->stack[--a->depth] : SCR_HOME;
}

void app_toast(App *a, int warning, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(a->toast, sizeof(a->toast), fmt, ap);
	va_end(ap);
	a->toast_warning = warning;
	a->toast_until = plat_time_us() + 2500000;
}

void app_inject(App *a, uint32_t keys) { a->inject |= keys; }

int app_log_level(const GlobalCfg *c)
{
	return c->log_level == 0 ? -1 : c->log_level == 1 ? LOG_INFO : LOG_DEBUG;
}

void app_go_home(App *a)
{
	if (a->machine)
		play_stop(a);
	a->paused = 0;
	a->error[0] = 0;
	a->depth = 0;
	a->screen = SCR_HOME;
	a->home_focus = 6;   /* the "resume" card */
}

void app_apply_language(App *a)
{
	a->french = lang_french(&a->cfg);
	ui_large_text = a->cfg.text_size;
}

/* ----------------------------------------------------------------- input --- */

static void input_update(App *a)
{
	plat_pad_read(&a->pad);
	const uint32_t h = a->pad.held;
	uint32_t k = 0;
	if (h & (PAD_UP | PAD_LS_UP)) k |= K_UP;
	if (h & (PAD_DOWN | PAD_LS_DOWN)) k |= K_DOWN;
	if (h & (PAD_LEFT | PAD_LS_LEFT)) k |= K_LEFT;
	if (h & (PAD_RIGHT | PAD_LS_RIGHT)) k |= K_RIGHT;
	if (h & PAD_CROSS) k |= K_OK;
	if (h & PAD_CIRCLE) k |= K_BACK;
	if (h & PAD_SQUARE) k |= K_SQUARE;
	if (h & PAD_TRIANGLE) k |= K_TRIANGLE;
	if (h & PAD_L) k |= K_L;
	if (h & PAD_R) k |= K_R;
	if (h & PAD_START) k |= K_START;
	if (h & PAD_SELECT) k |= K_SELECT;

	/* touch: footer hints tapped last frame, then the widgets' own injections */
	static const uint32_t glyph_key[] = { K_OK, K_BACK, K_SQUARE, K_TRIANGLE, 0, 0, K_START, K_SELECT, K_L, K_R };
	uint32_t touch_keys = a->inject;
	for (int g = 0; g < (int)(sizeof(glyph_key) / sizeof(glyph_key[0])); g++)
		if (ui_tapped_glyphs & (1u << g))
			touch_keys |= glyph_key[g];
	ui_tapped_glyphs = 0;
	a->inject = 0;
	ui_touch_update(a->pad.touch, (float)a->pad.tx, (float)a->pad.ty);

	const uint64_t now = plat_time_us();
	uint32_t pressed = k & ~a->keys_held;
	const uint32_t dirs = K_UP | K_DOWN | K_LEFT | K_RIGHT;
	if (pressed & dirs) {
		a->repeat_mask = pressed & dirs;
		a->repeat_at = now + REPEAT_DELAY_US;
	} else if ((k & a->repeat_mask) && now >= a->repeat_at) {
		pressed |= k & a->repeat_mask;
		a->repeat_at = now + REPEAT_RATE_US;
	}
	if (!(k & a->repeat_mask))
		a->repeat_mask = 0;
	a->keys_held = k;
	a->keys = pressed | touch_keys;
}

/* --------------------------------------------------------------- labels --- */

const char *label_ratio(const App *a, int v)
{
	switch (v) {
	case RATIO_FULL: return T("Plein \xc3\xa9" "cran", "Full screen");
	case RATIO_PIXEL2: return T("Pixel \xc3\x97" "2", "Pixel \xc3\x97" "2");
	default: return T("4:3 d'origine", "Original 4:3");
	}
}
const char *label_filter(const App *a, int v) { return v == FILTER_SMOOTH ? T("Liss\xc3\xa9", "Smooth") : T("Aucun (net)", "None (sharp)"); }
const char *label_frameskip(const App *a, int v) { return v == FSKIP_1 ? "1" : v == FSKIP_2 ? "2" : v == FSKIP_AUTO ? "Auto" : T("Aucun", "None"); }
const char *label_combo(const App *a, int v)
{
	(void)a;
	switch (v) {
	case COMBO_SELECT_START: return "SELECT + START";
	case COMBO_LR_SELECT: return "L + R + SELECT";
	default: return "L + R + START";
	}
}
const char *label_cpu(const App *a, int v) { return v == CPU_HIGH ? T("\xc3\x89lev\xc3\xa9" "e (444 MHz)", "High (444 MHz)") : "Standard"; }
const char *label_map(const App *a, int v)
{
	switch (v) {
	case MAP_A: return T("Bouton A", "Button A");
	case MAP_B: return T("Bouton B", "Button B");
	case MAP_C: return T("Bouton C", "Button C");
	case MAP_D: return T("Bouton D", "Button D");
	case MAP_MENU: return T("Pause console", "Console pause");
	case MAP_E: return T("Bouton E", "Button E");
	case MAP_F: return T("Bouton F", "Button F");
	default: return T("Non assign\xc3\xa9", "Unassigned");
	}
}
const char *label_vb(const App *a, int vb)
{
	switch (vb) {
	case VB_CROSS: return T("Croix", "Cross");
	case VB_CIRCLE: return T("Rond", "Circle");
	case VB_SQUARE: return T("Carr\xc3\xa9", "Square");
	case VB_TRIANGLE: return "Triangle";
	case VB_L: return "L";
	case VB_R: return "R";
	case VB_START: return "START";
	default: return "SELECT";
	}
}

/* --------------------------------------------------------------- metrics --- */

static int cmp_u32(const void *x, const void *y)
{
	const uint32_t a = *(const uint32_t *)x, b = *(const uint32_t *)y;
	return a < b ? -1 : a > b;
}

static void metrics_frame(App *a, uint32_t emu_us, uint32_t frame_us)
{
	Metrics *m = &a->m;
	m->emu_us[m->pos] = emu_us;
	m->frame_us[m->pos] = frame_us;
	m->pos = (m->pos + 1) % FT_RING;
	if (m->n < FT_RING)
		m->n++;
	m->has_data = 1;
	m->frames_this_sec++;
	const uint64_t now = plat_time_us();
	if (now - m->sec_start >= 1000000) {
		m->fps = (float)m->frames_this_sec * 1e6f / (float)(now - m->sec_start);
		m->frames_this_sec = 0;
		m->sec_start = now;
	}
	if ((a->frame & 31) == 0 && m->n) {
		static uint32_t sorted[FT_RING];
		uint64_t sum = 0, esum = 0;
		for (int i = 0; i < m->n; i++) {
			sorted[i] = m->frame_us[i];
			sum += m->frame_us[i];
			esum += m->emu_us[i];
		}
		qsort(sorted, (size_t)m->n, sizeof(uint32_t), cmp_u32);
		m->avg_ms = (float)sum / m->n / 1000.0f;
		m->emu_avg_ms = (float)esum / m->n / 1000.0f;
		m->p95_ms = sorted[(m->n * 95) / 100 < m->n ? (m->n * 95) / 100 : m->n - 1] / 1000.0f;
		m->p99_ms = sorted[(m->n * 99) / 100 < m->n ? (m->n * 99) / 100 : m->n - 1] / 1000.0f;
		m->heap = plat_heap_used();
	}
}

/* ------------------------------------------------------------ play session --- */

static void render_job(void *arg)
{
	struct RenderSlot *sl = (struct RenderSlot *)arg;
	const uint64_t t0 = plat_time_us();
	vptv_render_run(sl->r);
	sl->us_last = (uint32_t)(plat_time_us() - t0);
}

/* the picture of the game as last drawn (async: waits for the workers) */
static const void *game_picture(App *a, int *w, int *h)
{
	if (a->render_slots) {
		int best = 0;
		for (int i = 0; i < a->render_slots; i++) {
			plat_worker_wait(a->slot[i].w);
			if (a->slot[i].seq > a->slot[best].seq)
				best = i;
		}
		return vptv_render_frame(a->slot[best].r, w, h);
	}
	return vptv_video_frame(a->machine, w, h);
}

/* pushes a frame of sound, stretched by a->stretch (>= 1) with linear interpolation */
static void audio_out(App *a, const int16_t *in, size_t n)
{
	if (!n)
		return;
	if (a->stretch <= 1.001f && a->st_pos >= -0.0001) {
		plat_audio_push(in, n);
		a->st_prev[0] = in[(n - 1) * 2];
		a->st_prev[1] = in[(n - 1) * 2 + 1];
		return;
	}
	static int16_t out[4096 * 2];
	const double step = 1.0 / a->stretch;
	double pos = a->st_pos;            /* -1 = the last sample of the previous frame */
	size_t k = 0;
	while (pos < (double)(n - 1) && k < 4096) {
		const int i = (int)(pos < 0 ? -1 : pos);
		const double f = pos - i;
		const int16_t *x0 = i < 0 ? a->st_prev : &in[i * 2];
		const int16_t *x1 = &in[(i + 1) * 2];
		out[k * 2] = (int16_t)(x0[0] + (x1[0] - x0[0]) * f);
		out[k * 2 + 1] = (int16_t)(x0[1] + (x1[1] - x0[1]) * f);
		k++;
		pos += step;
	}
	a->st_pos = pos - (double)n;       /* back to [-1, 0) */
	if (a->st_pos < -1) a->st_pos = -1;
	a->st_prev[0] = in[(n - 1) * 2];
	a->st_prev[1] = in[(n - 1) * 2 + 1];
	plat_audio_push(out, k);
}

int play_effective(const App *a, int game_value, int global_value)
{
	(void)a;
	return game_value >= 0 ? game_value : global_value;
}

static void nvram_path(const Game *g, char *out, size_t n)
{
	snprintf(out, n, "%s/%s.eeprom", DIR_SAVES, g->id);
}

static void state_path(const Game *g, int manual, char *out, size_t n)
{
	snprintf(out, n, "%s/%s.%s", DIR_SAVES, g->id, manual ? "state" : "resume");
}

int play_has_state(const App *a, int idx, int manual)
{
	if (idx < 0 || idx >= a->lib.count)
		return 0;
	Game *g = (Game *)&a->lib.games[idx];
	if (!g->state_known[manual ? 1 : 0]) {   /* checked once, then kept up to date by play_save_state */
		char path[300];
		state_path(g, manual, path, sizeof(path));
		g->state_known[manual ? 1 : 0] = plat_file_exists(path) ? 2 : 1;
	}
	return g->state_known[manual ? 1 : 0] == 2;
}

/* manual = the pause menu slot, else the automatic resume point */
int play_save_state(App *a, int manual)
{
	if (!a->machine)
		return -1;
	if (a->io_worker)
		plat_worker_wait(a->io_worker);   /* a background write of the resume point ends first */
	const size_t n = vptv_state_size(a->machine);
	void *buf = malloc(n);
	if (!buf)
		return -1;
	int r = vptv_state_save(a->machine, buf, n);
	char path[300];
	state_path(&a->lib.games[a->play_game], manual, path, sizeof(path));
	if (r == VPTV_OK)
		r = plat_write_file(path, buf, n);
	free(buf);
	a->lib.games[a->play_game].state_known[manual ? 1 : 0] = r == 0 ? 2 : 0;
	plat_log(r == 0 ? LOG_INFO : LOG_ERROR, "state %s %s", r == 0 ? "saved to" : "NOT saved to", path);
	return r;
}

static void io_job_run(void *arg)
{
	App *a = (App *)arg;
	if (a->io_job.png_w)
		a->io_job.result = plat_write_png(a->io_job.path, a->io_job.buf, a->io_job.png_w, a->io_job.png_h);
	else
		a->io_job.result = plat_write_file(a->io_job.path, a->io_job.buf, a->io_job.size);
	free(a->io_job.buf);
	a->io_job.buf = NULL;
}

/* the app's title picture of a game without blocking it: PNG encoding and the memory card write
 * took ~25 ms on the emulation core (a late frame and a few sound underruns, 1.1.0 console log) */
static void play_capture_bg(App *a, Game *gm, const void *rgba, int w, int h)
{
	if (!a->io_worker)
		a->io_worker = plat_worker_start("vptv_io", 0, io_job_run, a);
	if (!a->io_worker || plat_worker_busy(a->io_worker))
		return;   /* the worker is writing the resume point: the picture waits for another session */
	plat_worker_wait(a->io_worker);
	void *copy = malloc((size_t)w * h * 4);
	if (!copy)
		return;
	memcpy(copy, rgba, (size_t)w * h * 4);
	char dir[300];
	snprintf(dir, sizeof(dir), "%s/%s", DIR_ARTWORK, gm->id);
	plat_mkdir(dir);
	snprintf(a->io_job.path, sizeof(a->io_job.path), "%s/title.png", dir);
	a->io_job.buf = copy;
	a->io_job.size = (size_t)w * h * 4;
	a->io_job.png_w = w;
	a->io_job.png_h = h;
	a->io_job.result = 0;
	meta_free(&gm->meta);   /* reloaded with the picture when the library shows it again */
	plat_log(LOG_INFO, "capture %s queued", a->io_job.path);
	plat_worker_kick(a->io_worker);
}

/* the resume point without blocking the game: the state is copied now, written by the I/O worker */
int play_save_state_bg(App *a)
{
	if (!a->machine)
		return -1;
	if (!a->io_worker)
		a->io_worker = plat_worker_start("vptv_io", 0, io_job_run, a);
	if (!a->io_worker || plat_worker_busy(a->io_worker))
		return a->io_worker ? 0 : play_save_state(a, 0);   /* still writing the last one: next time */
	plat_worker_wait(a->io_worker);
	if (a->io_job.result != 0)
		plat_log(LOG_ERROR, "background write of %s failed", a->io_job.path);
	const size_t n = vptv_state_size(a->machine);
	void *buf = malloc(n);
	if (!buf || vptv_state_save(a->machine, buf, n) != VPTV_OK) {
		free(buf);
		return -1;
	}
	state_path(&a->lib.games[a->play_game], 0, a->io_job.path, sizeof(a->io_job.path));
	a->io_job.png_w = a->io_job.png_h = 0;
	a->io_job.buf = buf;
	a->io_job.size = n;
	a->io_job.result = 0;
	a->lib.games[a->play_game].state_known[0] = 2;
	plat_worker_kick(a->io_worker);
	return 0;
}

static int load_state_file(App *a, int manual)
{
	char path[300];
	state_path(&a->lib.games[a->play_game], manual, path, sizeof(path));
	size_t n = 0;
	void *buf = plat_read_file(path, &n);
	if (!buf)
		return -1;
	const int r = vptv_state_load(a->machine, buf, n);
	free(buf);
	if (r != VPTV_OK) {
		plat_log(LOG_ERROR, "state %s rejected: %s", path, vptv_last_error(a->machine));
		return -1;
	}
	plat_audio_clear();
	plat_log(LOG_INFO, "state loaded from %s", path);
	return 0;
}

int play_load_state(App *a) { return a->machine ? load_state_file(a, 1) : -1; }

int play_start(App *a, int idx, int resume)
{
	Game *g = &a->lib.games[idx];
	game_cfg_load(g->id, &a->play_cfg);
	g->cfg_known = 0;
	const char *mid = game_machine(g, a->play_cfg.machine);
	if (g->db && g->status == COMPAT_UNSUPPORTED) {
		app_toast(a, 1, "%s (%s)", T("Ce jeu n'est pas encore \xc3\xa9mul\xc3\xa9", "This game is not emulated yet"), g->db->short_hw);
		plat_log(LOG_INFO, "launch %s refused: %s not emulated", g->id, g->db->short_hw);
		return -1;
	}
	if (!mid[0]) {
		app_toast(a, 1, "%s", T("Choisissez un profil machine dans les param\xc3\xa8tres du jeu", "Pick a machine profile in the game settings"));
		return -1;
	}
	VptvConfig cfg = { mid, g->path, 48000 };
	VptvMachine *m = NULL;
	plat_log(LOG_INFO, "launch %s (%s) machine %s", g->id, g->path, mid);
	const int r = vptv_init(&m, &cfg);
	if (r != VPTV_OK) {
		app_toast(a, 1, "%s: %s", T("Lancement impossible", "Cannot start"), m ? vptv_last_error(m) : "?");
		plat_log(LOG_ERROR, "launch failed (%d): %s", r, m ? vptv_last_error(m) : "unknown machine");
		vptv_destroy(m);
		return -1;
	}
	/* board EEPROM from saves/ */
	char path[300];
	nvram_path(g, path, sizeof(path));
	size_t nsize = 0, fsize = 0;
	uint8_t *nv = vptv_nvram(m, &nsize);
	void *data = nv ? plat_read_file(path, &fsize) : NULL;
	if (data && fsize == nsize) {
		memcpy(nv, data, nsize);
		vptv_reset(m);
		plat_log(LOG_INFO, "nvram loaded from %s", path);
	}
	free(data);

	a->machine = m;
	a->play_game = idx;
	/* drawing on core 1; without the worker the core draws in place as before */
	a->render_slots = 0;
	a->render_next = 0;
	a->shown_seq = 0;
	for (int i = 0; i < 2; i++) {
		struct RenderSlot *sl = &a->slot[i];
		if (!sl->w)
			sl->w = plat_worker_start(i ? "vptv_render2" : "vptv_render1", i + 1, render_job, sl);
		sl->has_frame = 0;
		sl->seq = 0;
		sl->tex = -1;
		sl->flip = 0;
		if (!sl->w || a->render_slots != i)
			break;
		sl->r = vptv_render_create(m);
		if (sl->r)
			a->render_slots++;
	}
	if (a->render_slots && vptv_set_render_async(m, 1) == VPTV_OK) {
		plat_log(LOG_INFO, "drawing on %d core(s) besides the emulation (asynchronous, bit-identical)", a->render_slots);
	} else {
		for (int i = 0; i < 2; i++) {
			vptv_render_destroy(a->slot[i].r);
			a->slot[i].r = NULL;
		}
		a->render_slots = 0;
		vptv_set_render_async(m, 0);
		plat_log(LOG_INFO, "drawing in place");
	}
	a->st_pos = 0;
	a->st_prev[0] = a->st_prev[1] = 0;
	a->frame_us_avg = 16667;
	a->stretch = 1;
	a->autosave_frames = 0;
	a->play_frames = 0;
	if (resume && load_state_file(a, 0) != 0)
		app_toast(a, 1, "%s", T("Sauvegarde automatique illisible : nouvelle partie", "Resume point unreadable: new game"));
	a->paused = 0;
	a->pause_focus = 0;
	a->combo_latch = 0;
	a->frameskip_count = 0;
	snprintf(a->machine_id, sizeof(a->machine_id), "%s", mid);
	memset(&a->m, 0, sizeof(a->m));
	a->m.sec_start = plat_time_us();
	a->m.alloc_base = plat_alloc_count();
	snprintf(a->cfg.last_game, sizeof(a->cfg.last_game), "%s", g->id);
	cfg_save(&a->cfg);
	a->skip_run = 0;
	a->home_latch = 0;
	a->perf_t0 = 0;
	a->perf_frames = a->perf_skipped = a->perf_emu_max = a->perf_drawn = 0;
	a->perf_emu_sum = a->perf_render_sum = 0;
	char clocks[64];
	plat_clock_info(clocks, sizeof(clocks));
	plat_log(LOG_INFO, "play: frameskip %s, %s", label_frameskip(a, play_effective(a, a->play_cfg.frameskip, a->cfg.frameskip)), clocks);
	plat_audio_set_volume(a->cfg.volume);
	plat_audio_clear();
	app_push(a, SCR_PLAY);
	app_toast(a, 0, "%s %s %s", T("Menu :", "Menu:"), label_combo(a, play_effective(a, a->play_cfg.pause_combo, COMBO_LR_START)),
		T("ou toucher l'\xc3\xa9" "cran \xc2\xb7 START+SELECT : accueil", "or tap the screen \xc2\xb7 START+SELECT: home"));
	a->toast_until = plat_time_us() + 4500000;
	return 0;
}

static void save_nvram(App *a)
{
	if (!a->machine || !vptv_nvram_dirty(a->machine, 1))
		return;
	size_t n = 0;
	uint8_t *nv = vptv_nvram(a->machine, &n);
	if (!nv)
		return;
	char path[300];
	nvram_path(&a->lib.games[a->play_game], path, sizeof(path));
	if (plat_write_file(path, nv, n) == 0)
		plat_log(LOG_INFO, "nvram saved to %s", path);
	else
		plat_log(LOG_ERROR, "cannot save %s", path);
}

void play_stop(App *a)
{
	if (!a->machine)
		return;
	play_save_state(a, 0);   /* resume point: the game continues where it was left */
	if (a->play_frames >= 1800) {
		Game *gm = &a->lib.games[a->play_game];
		char p2[320];
		snprintf(p2, sizeof(p2), "%s/%s/screenshot.png", DIR_ARTWORK, gm->id);
		if (!plat_file_exists(p2)) {
			int w, h;
			const void *fb = game_picture(a, &w, &h);
			meta_save_capture(gm->id, &gm->meta, META_SHOT, fb, w, h);
		}
	}
	save_nvram(a);
	VptvInfo info;
	vptv_get_info(a->machine, &info);
	plat_log(LOG_INFO, "stop after %u frames, %.1f fps, frame %.2f ms (p99 %.2f), emu %.2f ms", info.frame, a->m.fps,
		a->m.avg_ms, a->m.p99_ms, a->m.emu_avg_ms);
	for (int i = 0; i < 2; i++) {
		if (a->slot[i].w)
			plat_worker_wait(a->slot[i].w);
		vptv_render_destroy(a->slot[i].r);
		a->slot[i].r = NULL;
	}
	a->render_slots = 0;
	vptv_destroy(a->machine);
	a->machine = NULL;
	plat_audio_clear();
	gfx_set_vsync(1);
}

static unsigned map_buttons(App *a)
{
	const uint32_t h = a->pad.held;
	unsigned b = 0;
	if (h & PAD_UP) b |= VPTV_BTN_UP;
	if (h & PAD_DOWN) b |= VPTV_BTN_DOWN;
	if (h & PAD_LEFT) b |= VPTV_BTN_LEFT;
	if (h & PAD_RIGHT) b |= VPTV_BTN_RIGHT;
	if (a->play_cfg.stick) {
		if (h & PAD_LS_UP) b |= VPTV_BTN_UP;
		if (h & PAD_LS_DOWN) b |= VPTV_BTN_DOWN;
		if (h & PAD_LS_LEFT) b |= VPTV_BTN_LEFT;
		if (h & PAD_LS_RIGHT) b |= VPTV_BTN_RIGHT;
	}
	static const uint32_t vb_pad[VB_COUNT] = { PAD_CROSS, PAD_CIRCLE, PAD_SQUARE, PAD_TRIANGLE, PAD_L, PAD_R, PAD_START, PAD_SELECT };
	static const unsigned target_btn[MAP_COUNT] = { 0, VPTV_BTN_A, VPTV_BTN_B, VPTV_BTN_C, VPTV_BTN_D, VPTV_BTN_MENU, VPTV_BTN_E, VPTV_BTN_F };
	for (int i = 0; i < VB_COUNT; i++) {
		if (!(h & vb_pad[i]))
			continue;
		const int t = a->play_cfg.map[i] >= 0 ? a->play_cfg.map[i] : map_default(&a->cfg, i);
		b |= target_btn[t];
	}
	return b;
}

static uint32_t combo_mask(int combo)
{
	switch (combo) {
	case COMBO_SELECT_START: return PAD_SELECT | PAD_START;
	case COMBO_LR_SELECT: return PAD_L | PAD_R | PAD_SELECT;
	default: return PAD_L | PAD_R | PAD_START;
	}
}

/* audio-paced timing: the emulated sound must reach the speaker at 48 kHz, so the loop waits
 * while more than AUDIO_TARGET frames are queued (vsync is off in game). If the console falls
 * behind (queue below AUDIO_LOW), the automatic frame skip stops drawing for a few frames. */
#define AUDIO_TARGET 3000   /* ~62 ms: absorbs a 40 ms emulation spike without stretching */
#define AUDIO_LOW    1300   /* ~27 ms */
#define SKIP_MAX     3      /* draw at least one frame out of 4 */

#ifdef VPTV_RELEASE
#define PERF_LOG_LEVEL LOG_DEBUG   /* release: performance lines only with "Detailed" logs */
#else
#define PERF_LOG_LEVEL LOG_INFO
#endif

static void perf_log(App *a, uint64_t now)
{
	if (!a->perf_t0) {
		PlatAudioStats as;
		plat_audio_stats(&as);
		a->perf_t0 = now;
		a->perf_underruns0 = as.underruns;
		return;
	}
	if (now - a->perf_t0 < 10000000 || !a->perf_frames)
		return;
	PlatAudioStats as;
	plat_audio_stats(&as);
	VptvInfo info;
	vptv_get_info(a->machine, &info);
	const float secs = (float)(now - a->perf_t0) / 1e6f;
	plat_log(PERF_LOG_LEVEL, "perf: %.1f fps, emu (cpu+sound) %.2f ms avg / %.2f max, draw %s %.2f ms, shown %u of %u, "
		"audio queue %d, underruns +%u, stretch %.2f, cycles %u; loop: wait %.2f, upload %.2f, screen %.2f ms",
		a->perf_frames / secs, (float)a->perf_emu_sum / a->perf_frames / 1000.0f, a->perf_emu_max / 1000.0f,
		a->render_slots == 2 ? "cores 1+2" : a->render_slots ? "core 1" : "in place", a->perf_drawn ? (float)a->perf_render_sum / a->perf_drawn / 1000.0f : 0.0f,
		a->perf_frames - a->perf_skipped, a->perf_frames, as.fill_frames, as.underruns - a->perf_underruns0, a->stretch,
		info.cycles_last_frame, a->perf_wait_sum / 1000.0f / a->perf_frames, a->perf_upload_sum / 1000.0f / a->perf_frames,
		a->perf_gfx_sum / 1000.0f / a->perf_frames);
	a->perf_wait_sum = a->perf_upload_sum = a->perf_gfx_sum = 0;
	a->perf_t0 = now;
	a->perf_frames = a->perf_skipped = a->perf_emu_max = a->perf_drawn = 0;
	a->perf_emu_sum = a->perf_render_sum = 0;
	a->perf_underruns0 = as.underruns;
}

static void open_pause(App *a)
{
	a->paused = 1;
	a->pause_focus = 0;
	a->combo_latch = 1;
	plat_audio_clear();
	gfx_set_vsync(1);
	play_save_state_bg(a);
}

void play_frame(App *a)
{
	const uint64_t t_start = plat_time_us();
	if (a->paused || !a->machine)
		gfx_set_vsync(1);
	if (!a->paused && a->machine) {
		gfx_set_vsync(0);
		const int combo_id = play_effective(a, a->play_cfg.pause_combo, COMBO_LR_START);
		const uint32_t combo = combo_mask(combo_id);
		const uint32_t home = PAD_START | PAD_SELECT;
		if ((a->pad.held & combo) == combo && !a->combo_latch) {
			open_pause(a);
		} else if (combo_id != COMBO_SELECT_START && (a->pad.held & home) == home && !(a->pad.held & (PAD_L | PAD_R))) {
			/* START + SELECT: straight back to the home screen (the resume point is saved) */
			plat_log(LOG_INFO, "START+SELECT: back to the home screen");
			app_go_home(a);
			a->home_latch = 1;
			app_toast(a, 0, "%s", T("Partie sauvegard\xc3\xa9" "e \xc2\xb7 \xc2\xab Reprendre \xc2\xbb pour continuer", "Game saved \xc2\xb7 \"Resume\" to continue"));
		} else if (ui_touch.tap) {
			/* the games do not use the touch panel: a tap opens the pause menu */
			ui_touch.tap = 0;
			open_pause(a);
		} else {
			if ((a->pad.held & combo) != combo)
				a->combo_latch = 0;
			vptv_set_input(a->machine, 0, a->combo_latch ? 0 : map_buttons(a));
			if (a->play_cfg.stick) {
				vptv_set_analog(a->machine, 0, VPTV_AXIS_X, a->pad.lx * 256);
				vptv_set_analog(a->machine, 0, VPTV_AXIS_Y, a->pad.ly * 256);
			}
			const int skip = play_effective(a, a->play_cfg.frameskip, a->cfg.frameskip);
			int render;
			if (skip == FSKIP_AUTO)   /* async: the worker being busy already drops frames */
				render = a->render_slots || a->skip_run >= SKIP_MAX || plat_audio_fill() >= AUDIO_LOW || a->play_frames < 60;
			else
				render = skip == 0 || a->frameskip_count >= skip;
			a->frameskip_count = render ? 0 : a->frameskip_count + 1;
			a->skip_run = render ? 0 : a->skip_run + 1;
			vptv_set_render(a->machine, render);
			const uint32_t allocs0 = plat_alloc_count();
			const uint64_t t0 = plat_time_us();
			const int r = vptv_run_frame(a->machine);
			const uint64_t t1 = plat_time_us();
			a->m.alloc_frames++;
			/* the app's own pictures of the game (only when the pack has none) */
			if (r == VPTV_OK && a->autosave_frames == 299) {
				Game *gm = &a->lib.games[a->play_game];
				char p2[320];
				snprintf(p2, sizeof(p2), "%s/%s/title.png", DIR_ARTWORK, gm->id);
				if (!plat_file_exists(p2)) {
					int w, h;
					const void *fb = game_picture(a, &w, &h);
					play_capture_bg(a, gm, fb, w, h);
				}
			}
			a->play_frames++;
			if (++a->autosave_frames >= 1800 && r == VPTV_OK) {   /* every 30 s: survives the app being closed */
				a->autosave_frames = 0;
				play_save_state_bg(a);
			}
			a->m.allocs_per_frame = a->m.allocs_per_frame * 0.95f + (float)(plat_alloc_count() - allocs0) * 0.05f;
			if (r != VPTV_OK) {
				snprintf(a->error, sizeof(a->error), "%s", vptv_last_error(a->machine));
				plat_log(LOG_ERROR, "emulation: %s", a->error);
				a->paused = 1;
			}
			/* sound: below full speed, stretch it so the queue does not run dry. The control is the
			 * queue level only (0.2.1 used the frame period, which includes the pacing wait: the
			 * stretched sound filled the queue, the loop waited, the period grew, the stretch stayed
			 * at its maximum and the game ran at ~45 fps). At or above the target: no stretch. */
			/* 0.2.3 stretched below the same level the pacing waits above: both settled together at
			 * stretch ~1.08 with ~6 ms of waiting per frame (55 fps). Stretch only below AUDIO_LOW now:
			 * between AUDIO_LOW and AUDIO_TARGET the game runs freely and the queue refills by itself. */
			const int fill = plat_audio_fill();
			float want = 1.0f;
			if (fill < AUDIO_LOW)
				want = 1.0f + 0.35f * (float)(AUDIO_LOW - fill) / (float)AUDIO_LOW;
			a->stretch = want > a->stretch ? a->stretch * 0.8f + want * 0.2f : a->stretch * 0.7f + want * 0.3f;
			if (a->stretch < 1.002f)
				a->stretch = 1.0f;
			int16_t buf[1024 * 2];
			size_t n;
			while ((n = vptv_audio_read(a->machine, buf, 1024)) > 0)
				audio_out(a, buf, n);
			if (a->render_slots) {
				/* show the newest picture a worker has finished (an older one is skipped), then
				 * give this frame to any free worker: 0.2.6 used strict alternation and dropped a
				 * frame whenever the worker in turn was busy, even with the other one free
				 * (console log: 353 of 600 pictures shown at 60 fps) */
				struct RenderSlot *best = NULL;
				for (int i = 0; i < a->render_slots; i++) {
					struct RenderSlot *sl = &a->slot[i];
					if (sl->has_frame && !plat_worker_busy(sl->w)) {
						plat_worker_wait(sl->w);
						if (sl->seq > a->shown_seq && (!best || sl->seq > best->seq))
							best = sl;
						else if (sl->seq <= a->shown_seq)
							sl->has_frame = 0;   /* older than what is on screen */
					}
				}
				if (best) {
					int w, h;
					const uint64_t tu = plat_time_us();
					if (best->tex >= 0)
						gfx_fb_show(best->tex);   /* drawn straight into a texture: nothing to copy */
					else
						gfx_fb_upload(vptv_render_frame(best->r, &w, &h), w, h);
					a->perf_upload_sum += plat_time_us() - tu;
					a->shown_seq = best->seq;
					best->has_frame = 0;
					a->perf_render_sum += best->us_last;
					a->perf_drawn++;
				}
				/* a free worker with nothing left to show takes this frame */
				struct RenderSlot *sl = NULL;
				for (int i = 0; i < a->render_slots && !sl; i++) {
					struct RenderSlot *c = &a->slot[(a->render_next + i) % a->render_slots];
					if (!c->has_frame && !plat_worker_busy(c->w))
						sl = c;
				}
				if (sl) {
					plat_worker_wait(sl->w);
					if (vptv_render_take(a->machine, sl->r) > 0) {
						/* two textures per worker, alternately: the GPU never reads the one being drawn,
						 * and the one on screen is never redrawn (its worker would be holding it) */
						const int ti = (int)(sl - a->slot) * 2 + sl->flip;
						int stride = 0;
						void *px = gfx_fb_texture(ti, 320, 240, &stride);
						if (px && stride == 320) {
							vptv_render_set_target(sl->r, px, stride);
							sl->tex = ti;
							sl->flip ^= 1;
						} else {
							vptv_render_set_target(sl->r, NULL, 0);
							sl->tex = -1;
						}
						sl->has_frame = 1;
						sl->seq = a->play_frames;
						plat_worker_kick(sl->w);
					}
					a->render_next = (int)(sl - a->slot + 1) % a->render_slots;
				} else {
					render = 0;   /* both workers busy: this picture is dropped */
				}
			} else if (render) {
				int w, h;
				const void *fb = vptv_video_frame(a->machine, &w, &h);
				gfx_fb_upload(fb, w, h);
				a->perf_drawn++;
			}
			VptvInfo info;
			vptv_get_info(a->machine, &info);
			a->m.cycles = info.cycles_last_frame;
			const uint32_t emu_us = (uint32_t)(t1 - t0);
			metrics_frame(a, emu_us, a->m.last_us ? (uint32_t)(t_start - a->m.last_us) : 16667);
			a->perf_frames++;
			a->perf_skipped += !render;
			a->perf_emu_sum += emu_us;
			if (emu_us > a->perf_emu_max)
				a->perf_emu_max = emu_us;
			perf_log(a, t1);
			/* pace on the audio clock: sleep for exactly the excess queued sound (48 frames per ms) */
			const uint64_t tw = plat_time_us();
			for (int i = 0; i < 8; i++) {
				const int excess = plat_audio_fill() - AUDIO_TARGET;
				if (excess <= 0)
					break;
				const int us = excess * 1000 / 48;
				plat_sleep_us(us > 40000 ? 40000 : us < 200 ? 200 : (unsigned)us);
			}
			a->perf_wait_sum += plat_time_us() - tw;
		}
	}
	a->m.last_us = t_start;
	if (a->screen != SCR_PLAY)
		return;   /* left for the home screen */

	const uint64_t tg = plat_time_us();
	gfx_frame_begin(HEX(0x000000));
	scr_play(a);
	gfx_frame_end();
	if (a->machine && !a->paused)
		a->perf_gfx_sum += plat_time_us() - tg;
}

/* ------------------------------------------------------------- main loop --- */

/* system keyboard for the library search: keys are swallowed while it is open */
static int ime_poll(App *a)
{
	if (!a->ime_target)
		return 0;
	char out[48];
	const int r = plat_ime_poll(out, sizeof(out));
	if (r == 0)
		return 1;
	if (r == 1) {
		snprintf(a->search, sizeof(a->search), "%s", out);
		a->lib_cursor = 0;
		a->lib_scroll_row = 0;
		lib_rebuild_view(a);
	}
	a->ime_target = 0;
	return 1;
}

static void make_dirs(void)
{
	plat_mkdir("ux0:data");
	plat_mkdir(VPTV_DATA);
	plat_mkdir(DIR_ROMS);
	plat_mkdir(DIR_DRIVERS);
	plat_mkdir(DIR_BIOS);
	plat_mkdir(DIR_ARTWORK);
	plat_mkdir(DIR_SAVES);
	plat_mkdir(DIR_CONFIG);
	plat_mkdir(DIR_LOGS);
}

static void draw_screen(App *a)
{
	switch (a->screen) {
	case SCR_SPLASH: scr_splash(a); break;
	case SCR_HOME: scr_home(a); break;
	case SCR_LIBRARY: scr_library(a); break;
	case SCR_GAME: scr_game(a); break;
	case SCR_SETTINGS: scr_settings(a); break;
	case SCR_GAME_SETTINGS: scr_game_settings(a); break;
	case SCR_DIAG: scr_diag(a); break;
	case SCR_ABOUT: scr_about(a); break;
	case SCR_BROWSER: scr_browser(a); break;
	default: break;
	}
}

int app_main(void)
{
	static App app;
	App *a = &app;
	memset(a, 0, sizeof(*a));
	make_dirs();
	cfg_load(&a->cfg);
	plat_log_open(DIR_LOGS "/session.log");
	plat_log_level(app_log_level(&a->cfg));
	char clocks[64];
	plat_clock_info(clocks, sizeof(clocks));
	plat_log(LOG_INFO, "VitaPlugTV %s by %s, core %s, %s (stock clocks, never changed)", APP_VERSION, APP_DEVELOPER, VPTV_CORE_VERSION, clocks);
	fav_load();
	app_apply_language(a);
	if (gfx_init() != 0)
		plat_log(LOG_ERROR, "gfx_init: fonts missing");
	plat_audio_open(48000);
	plat_audio_set_volume(a->cfg.volume);

	a->screen = SCR_SPLASH;
	a->splash_start = plat_time_us();
	update_init(a);   /* result of an update that just ran (toast), removes the updater app */
#ifdef VPTV_AUTOTEST
	autotest_start(a);
#endif
	while (!a->quit) {
		input_update(a);
		if (ime_poll(a))
			a->keys = 0;
#ifdef VPTV_AUTOTEST
		autotest_before_frame(a);
#endif
		update_tick(a);
		if (a->screen == SCR_PLAY) {
			play_frame(a);
		} else {
			gfx_frame_begin(C_BG);
			if (update_modal(a)) {   /* the update window takes the input: the screen under it is only drawn */
				const uint32_t keys = a->keys;
				const int tap = ui_touch.tap, dragging = ui_touch.dragging;
				a->keys = 0;
				ui_touch.tap = 0;
				ui_touch.dragging = 0;
				draw_screen(a);
				ui_touch.tap = tap;
				ui_touch.dragging = dragging;
				a->keys = keys;
				update_draw(a);
			} else {
				draw_screen(a);
			}
			if (a->toast[0] && plat_time_us() < a->toast_until)
				ui_toast(a->toast, a->toast_warning);
			gfx_frame_end();
		}
#ifdef VPTV_AUTOTEST
		autotest_after_frame(a);
#endif
		a->frame++;
	}
	play_stop(a);
	update_shutdown();
	plat_worker_stop(a->io_worker);
	plat_worker_stop(a->slot[0].w);
	plat_worker_stop(a->slot[1].w);
	cfg_save(&a->cfg);
	plat_audio_close();
	gfx_term();
	return 0;
}
