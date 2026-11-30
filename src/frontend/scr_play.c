/*  VitaPlugTV frontend: in-game picture, pause menu, overlay, diagnostics screen.
 *  GPL-3.0-or-later.
 */
#include "app.h"

#include <stdio.h>
#include <string.h>

static void picture_rect(const App *a, float *x, float *y, float *w, float *h)
{
	switch (play_effective(a, a->play_cfg.ratio, a->cfg.ratio)) {
	case RATIO_FULL: *x = 0; *y = 0; *w = SCREEN_W; *h = SCREEN_H; break;
	case RATIO_PIXEL2: *w = 640; *h = 480; *x = 160; *y = 32; break;
	default: *h = SCREEN_H; *w = SCREEN_H * 4.0f / 3.0f; *x = (SCREEN_W - *w) / 2; *y = 0; break;
	}
}

static void overlay(App *a)
{
	char s[96];
	snprintf(s, sizeof(s), "%.1f img/s \xc2\xb7 %.2f ms \xc2\xb7 emu %.2f ms", a->m.fps, a->m.avg_ms, a->m.emu_avg_ms);
	const float w = (float)gfx_text_width(FONT_MONO, 13, s) + 16;
	gfx_rrect(SCREEN_W - w - 8, 8, w, 24, 6, HEXA(0x000000, 0xA0));
	gfx_text(FONT_MONO, 13, SCREEN_W - w, 11, C_TEXT, s);
}

static void pause_menu(App *a)
{
	enum { P_RESUME, P_RESET, P_SAVE, P_LOAD, P_SETTINGS, P_QUIT, P_HOME, P_COUNT };
	const Game *g = &a->lib.games[a->play_game];
	const int has_state = play_has_state(a, a->play_game, 1);
	const int dis_load = !has_state;
	if (a->keys & K_UP) {
		a->pause_focus = (a->pause_focus + P_COUNT - 1) % P_COUNT;
		if (a->pause_focus == P_LOAD && dis_load) a->pause_focus--;
	}
	if (a->keys & K_DOWN) {
		a->pause_focus = (a->pause_focus + 1) % P_COUNT;
		if (a->pause_focus == P_LOAD && dis_load) a->pause_focus++;
	}
	if (a->keys & K_BACK && !a->error[0]) {
		a->paused = 0;
		a->combo_latch = 1;
	}
	if (a->keys & K_OK) {
		switch (a->pause_focus) {
		case P_RESUME:
			if (!a->error[0]) {
				a->paused = 0;
				a->combo_latch = 1;
			}
			break;
		case P_RESET:
			vptv_reset(a->machine);
			a->error[0] = 0;
			plat_audio_clear();
			a->paused = 0;
			a->combo_latch = 1;
			plat_log(LOG_INFO, "console reset");
			break;
		case P_SAVE:
			if (play_save_state(a, 1) == 0)
				app_toast(a, 0, "%s", T("\xc3\x89tat sauvegard\xc3\xa9", "State saved"));
			else
				app_toast(a, 1, "%s", T("Sauvegarde impossible", "Cannot save"));
			break;
		case P_LOAD:
			if (play_load_state(a) == 0) {
				a->error[0] = 0;
				a->paused = 0;
				a->combo_latch = 1;
				app_toast(a, 0, "%s", T("\xc3\x89tat charg\xc3\xa9", "State loaded"));
			} else {
				app_toast(a, 1, "%s", T("Sauvegarde illisible", "Unreadable save"));
			}
			break;
		case P_SETTINGS:
			a->gcfg = a->play_cfg;
			a->gset_focus = 1;
			a->gset_panel = 0;
			a->gset_map_focus = 0;
			a->gset_from_pause = 1;
			app_push(a, SCR_GAME_SETTINGS);
			return;
		case P_QUIT:
			play_stop(a);
			a->error[0] = 0;
			app_pop(a);
			return;
		case P_HOME:
			app_go_home(a);
			return;
		}
	}

	gfx_rect(0, 0, SCREEN_W, SCREEN_H, HEXA(0x000000, 0x50));
	gfx_rect(0, 0, 378, SCREEN_H, HEXA(0x0F1A47, 0xF4));
	gfx_rect(378, 0, 2, SCREEN_H, C_ORANGE);
	ui_logo_icon(25, 31, 24, C_TEXT, 0);
	gfx_text(FONT_BLACK_ITALIC, 31, 68, 24, C_TEXT, "Pause");
	gfx_text(FONT_MEDIUM, gfx_fit_size(FONT_MEDIUM, TS(16), 330, g->title), 24, 68, C_TEXT2, g->title);

	const char *labels[P_COUNT] = {
		T("Reprendre", "Resume"), T("R\xc3\xa9initialiser la console", "Reset the console"), T("Sauvegarder l'\xc3\xa9tat", "Save state"),
		T("Charger l'\xc3\xa9tat", "Load state"), T("Param\xc3\xa8tres du jeu", "Game settings"), T("Quitter vers la biblioth\xc3\xa8que", "Quit to the library"),
		T("Quitter vers l'accueil", "Quit to the home screen")
	};
	for (int i = 0; i < P_COUNT; i++) {
		const float y = 96 + i * 50;
		const int f = a->pause_focus == i, dis = (i == P_LOAD && dis_load) || (i == P_RESUME && a->error[0]);
		if (!dis && ui_tap(24, y - 2, 330, 50)) {   /* touch: choose and confirm */
			a->pause_focus = i;
			app_inject(a, K_OK);
		}
		if (!f && ui_pressing(24, y, 330, 46))
			gfx_rrect(24, y, 330, 46, 23, C_PANEL_HI);
		if (f)
			gfx_rrect(24, y, 330, 46, 23, C_ORANGE);
		const uint32_t c = f ? C_INK : dis ? C_DIM : C_TEXT;
		const float cx = 48, cy = y + 23;
		switch (i) {
		case P_RESUME: ui_icon_play(cx, cy, 7, c); break;
		case P_RESET: ui_icon_refresh(cx, cy, 10, c); break;
		case P_SAVE: ui_icon_save(cx, cy, 8, c); break;
		case P_LOAD: ui_icon_back(cx, cy, 10, c); break;
		case P_SETTINGS: ui_icon_gear(cx, cy, 10, c); break;
		case P_QUIT: ui_icon_back(cx, cy, 11, c); break;
		case P_HOME: ui_icon_gamepad(cx - 11, cy - 11, 22, c); break;
		}
		gfx_text(f ? FONT_BOLD : FONT_SEMIBOLD, gfx_fit_size(FONT_SEMIBOLD, TS(19), 270, labels[i]), 70, cy - TS(19) * 0.65f, c, labels[i]);
	}
	if (a->error[0])
		gfx_text_wrap(FONT_MEDIUM, TS(14), 24, 446, 330, 19, C_RED, a->error, 1);
	else
		gfx_text_wrap(FONT_MEDIUM, 13, 24, 448, 330, 17, C_MUTED,
			T("Sauvegarde automatique : la partie reprend ici, m\xc3\xaame apr\xc3\xa8s avoir quitt\xc3\xa9 l'application.",
			  "Saved automatically: the game resumes here, even after leaving the app."), 1);
	gfx_rect(24, 486, 330, 1, C_PANEL_LINE);
	char m[128];
	snprintf(m, sizeof(m), "%s %s %s", T("Menu :", "Menu:"), label_combo(a, play_effective(a, a->play_cfg.pause_combo, COMBO_LR_START)),
		T("ou toucher l'\xc3\xa9" "cran \xc2\xb7 START+SELECT : accueil", "or tap the screen \xc2\xb7 START+SELECT: home"));
	gfx_text(FONT_MEDIUM, gfx_fit_size(FONT_MEDIUM, 14, 330, m), 24, 494, C_TEXT2, m);
	gfx_text(FONT_MEDIUM, gfx_fit_size(FONT_MEDIUM, 14, 330, T("Le jeu est en pause tant que ce menu est ouvert.", "The game is paused while this menu is open.")),
		24, 515, C_TEXT2, T("Le jeu est en pause tant que ce menu est ouvert.", "The game is paused while this menu is open."));
	/* touch outside the panel: back to the game */
	if (!a->error[0] && ui_tap(380, 0, SCREEN_W - 380, SCREEN_H))
		app_inject(a, K_BACK);
}

/* small "pause" button in the corner (touch), the whole screen also works */
static void pause_button(void)
{
	const float x = SCREEN_W - 52, y = 10;
	gfx_rrect(x, y, 42, 42, 21, HEXA(0x000000, 0x60));
	gfx_rect(x + 15, y + 12, 4, 18, HEXA(0xFFFFFF, 0xB0));
	gfx_rect(x + 23, y + 12, 4, 18, HEXA(0xFFFFFF, 0xB0));
}

void scr_play(App *a)
{
	if (a->machine) {
		float x, y, w, h;
		picture_rect(a, &x, &y, &w, &h);
		gfx_fb_draw(x, y, w, h, play_effective(a, a->play_cfg.filter, a->cfg.filter) == FILTER_SMOOTH, HEX(0xFFFFFF));
	}
	if (a->paused)
		pause_menu(a);
	else if (a->cfg.overlay)
		overlay(a);
	if (!a->paused && a->play_frames < 300)
		pause_button();
	if (a->toast[0] && plat_time_us() < a->toast_until)
		ui_toast(a->toast, a->toast_warning);
}

/* ------------------------------------------------------------- diagnostic --- */

static void card(float x, float y, const char *title)
{
	gfx_rrect(x, y, 291, 119, 14, C_PANEL);
	gfx_rrect_outline(x, y, 291, 119, 14, 1.5f, C_PANEL_LINE);
	gfx_text(FONT_MEDIUM, TS(14), x + 17, y + 14, C_MUTED, title);
}

static float big_value(float x, float y, const char *v, const char *unit)
{
	const int w = gfx_text(FONT_BOLD, 30, x, y, C_TEXT, v);
	gfx_text(FONT_BOLD, TS(20), x + w + 10, y + 9, C_MUTED, unit);
	return (float)w;
}

static void small_pair(float x, float y, const char *v, const char *unit)
{
	const int w = gfx_text(FONT_BOLD, TS(20), x, y, C_TEXT, v);
	gfx_text(FONT_SEMIBOLD, TS(14), x + w + 6, y + 6, C_MUTED, unit);
}

static int current_status(const App *a)
{
	const Game *g = a->machine ? &a->lib.games[a->play_game] : (a->cfg.last_game[0] ? lib_find(&a->lib, a->cfg.last_game) : NULL);
	return g ? g->status : COMPAT_UNTESTED;
}

static void export_diag(App *a)
{
	int y, mo, d, h, mi, s;
	plat_local_time(&y, &mo, &d, &h, &mi, &s);
	char path[200];
	snprintf(path, sizeof(path), "%s/diag-%04d%02d%02d-%02d%02d%02d.txt", DIR_LOGS, y, mo, d, h, mi, s);
	char txt[1400];
	PlatAudioStats as;
	plat_audio_stats(&as);
	snprintf(txt, sizeof(txt),
		"VitaPlugTV %s / core %s\nmachine %s\nARM %d MHz\nfps %.2f\nframe ms avg %.2f p95 %.2f p99 %.2f\nemulation ms avg %.2f\n"
		"cpu cycles/frame %u\naudio fill %d / %d frames, underruns %u, overflows %u, latency %.1f ms\nheap %u bytes, allocations/frame %.2f\n"
		"compatibility status %s\nlast game %s\n",
		APP_VERSION, VPTV_CORE_VERSION, a->machine_id[0] ? a->machine_id : "-", plat_cpu_mhz(), a->m.fps, a->m.avg_ms, a->m.p95_ms,
		a->m.p99_ms, a->m.emu_avg_ms, a->m.cycles, as.fill_frames, as.ring_frames, as.underruns, as.overflows, as.latency_ms,
		(unsigned)a->m.heap, a->m.allocs_per_frame, compat_label(current_status(a), 0), a->cfg.last_game);
	if (plat_write_file(path, txt, strlen(txt)) == 0)
		app_toast(a, 0, "%s %s", T("Export\xc3\xa9 :", "Exported:"), path + strlen(VPTV_DATA) + 1);
	else
		app_toast(a, 1, "%s", T("Export impossible", "Export failed"));
}

void scr_diag(App *a)
{
	if (a->keys & K_BACK) {
		app_pop(a);
		return;
	}
	if (a->keys & K_SQUARE)
		export_diag(a);
	if (a->keys & K_TRIANGLE) {
		a->cfg.overlay ^= 1;
		cfg_save(&a->cfg);
	}

	ui_background();
	ui_header_title(T("Diagnostic", "Diagnostics"), NULL, 2);
	const float tw = (float)gfx_text_width(FONT_BOLD, 28, T("Diagnostic", "Diagnostics"));
#ifndef VPTV_RELEASE
	gfx_rrect(68 + tw + 14, 21, 86, 26, 13, C_ORANGE);
	gfx_text_center(FONT_BOLD, 14, 68 + tw + 14 + 43, 25, C_INK, T("BUILD DEV", "DEV BUILD"));
#else
	(void)tw;
#endif
	const Metrics *m = &a->m;
	const char *state = !m->has_data ? T("En attente de la premi\xc3\xa8re frame\xe2\x80\xa6", "Waiting for the first frame\xe2\x80\xa6")
		: a->machine ? T("Session en cours", "Session running") : T("Derni\xc3\xa8re session", "Last session");
	const float sw = (float)gfx_text_width(FONT_MEDIUM, TS(16), state);
	gfx_circle(932 - sw - 14, 33, 5, m->has_data ? C_GREEN : C_YELLOW);
	gfx_text_right(FONT_MEDIUM, TS(16), 932, 23, C_TEXT2, state);

	char v[64], u[64];
	const float xs[3] = { 28, 334, 641 }, ys[2] = { 81, 215 };
	card(xs[0], ys[0], T("FPS \xc3\x89MULATION", "EMULATION FPS"));
	snprintf(v, sizeof(v), m->has_data ? "%.1f" : "\xe2\x80\x94", m->fps);
	big_value(xs[0] + 17, ys[0] + 40, v, "img/s");
	gfx_text(FONT_MEDIUM, TS(15), xs[0] + 17, ys[0] + 88, C_TEXT2, T("Images calcul\xc3\xa9" "es par seconde", "Frames computed per second"));

	card(xs[1], ys[0], T("TEMPS DE FRAME", "FRAME TIME"));
	const char *lab[3] = { T("moy", "avg"), "p95", "p99" };
	const float vals[3] = { m->avg_ms, m->p95_ms, m->p99_ms };
	float x = xs[1] + 17;
	for (int i = 0; i < 3; i++) {
		snprintf(v, sizeof(v), m->has_data ? "%.1f" : "\xe2\x80\x94", vals[i]);
		small_pair(x, ys[0] + 46, v, lab[i]);
		x += 92;
	}
	gfx_text(FONT_MEDIUM, TS(15), xs[1] + 17, ys[0] + 88, C_TEXT2, T("en millisecondes", "in milliseconds"));

	card(xs[2], ys[0], T("BUDGET CPU", "CPU BUDGET"));
	snprintf(v, sizeof(v), m->has_data ? "%u" : "\xe2\x80\x94", m->cycles);
	big_value(xs[2] + 17, ys[0] + 40, v, "cycles");
	snprintf(u, sizeof(u), m->has_data ? T("Cycles \xce\xbcnSP \xc2\xb7 %.2f ms d'\xc3\xa9mulation", "\xce\xbcnSP cycles \xc2\xb7 %.2f ms emulation") : T("Cycles \xce\xbcnSP et temps par frame", "\xce\xbcnSP cycles and time per frame"), m->emu_avg_ms);
	gfx_text(FONT_MEDIUM, gfx_fit_size(FONT_MEDIUM, TS(15), 260, u), xs[2] + 17, ys[0] + 88, C_TEXT2, u);

	PlatAudioStats as;
	plat_audio_stats(&as);
	card(xs[0], ys[1], "AUDIO");
	snprintf(v, sizeof(v), m->has_data ? "%d" : "\xe2\x80\x94", as.fill_frames);
	small_pair(xs[0] + 17, ys[1] + 46, v, "buffer");
	snprintf(v, sizeof(v), m->has_data ? "%u" : "\xe2\x80\x94", as.underruns);
	small_pair(xs[0] + 135, ys[1] + 46, v, "underruns");
	snprintf(u, sizeof(u), m->has_data ? T("Latence estim\xc3\xa9" "e : %.0f ms", "Estimated latency: %.0f ms") : T("Latence estim\xc3\xa9" "e : \xe2\x80\x94", "Estimated latency: \xe2\x80\x94"), as.latency_ms);
	gfx_text(FONT_MEDIUM, TS(15), xs[0] + 17, ys[1] + 88, C_TEXT2, u);

	card(xs[1], ys[1], T("M\xc3\x89MOIRE", "MEMORY"));
	snprintf(v, sizeof(v), m->has_data ? "%u Ko" : "\xe2\x80\x94", (unsigned)(m->heap / 1024));
	small_pair(xs[1] + 17, ys[1] + 46, v, "heap");
	snprintf(v, sizeof(v), m->has_data ? "%.1f" : "\xe2\x80\x94", m->allocs_per_frame);
	small_pair(xs[1] + 150, ys[1] + 46, v, "alloc/frame");
	gfx_text(FONT_MEDIUM, gfx_fit_size(FONT_MEDIUM, TS(15), 260, T("Objectif : z\xc3\xa9ro allocation en boucle", "Goal: zero allocation per frame")), xs[1] + 17, ys[1] + 88, C_TEXT2, T("Objectif : z\xc3\xa9ro allocation en boucle", "Goal: zero allocation per frame"));

	card(xs[2], ys[1], T("COMPATIBILIT\xc3\x89", "COMPATIBILITY"));
	const int st = current_status(a);
	const int steps[4] = { COMPAT_UNTESTED, COMPAT_IDENTIFIED, COMPAT_BOOT, COMPAT_PLAYABLE };
	x = xs[2] + 17;
	for (int i = 0; i < 4; i++) {
		const char *l = compat_label(steps[i], a->french);
		const float w = (float)gfx_text_width(FONT_BOLD, 13, l) + 14;
		if (steps[i] == st)
			gfx_rrect(x, ys[1] + 44, w, 24, 8, C_BLUE);
		else if (i == 0)
			gfx_rrect(x, ys[1] + 44, w, 24, 8, HEX(0x26346C));
		else
			gfx_rrect_outline(x, ys[1] + 44, w, 24, 8, 1.5f, C_TEXT2);
		gfx_text_center(FONT_BOLD, 13, x + w / 2, ys[1] + 48, C_TEXT, l);
		x += w + 5;
	}
	snprintf(u, sizeof(u), "%s %s", T("Statut actuel :", "Current status:"), compat_label(st, a->french));
	gfx_text(FONT_MEDIUM, TS(15), xs[2] + 17, ys[1] + 88, C_TEXT2, u);

	/* info bar */
	gfx_rrect(28, 349, 904, 57, 12, C_BG_DEEP);
	gfx_rrect_outline(28, 349, 904, 57, 12, 1.5f, C_PANEL_LINE);
	const char *keys[4] = { T("Version du core", "Core version"), "Machine", T("Fr\xc3\xa9quence CPU", "CPU clock"), T("Journal", "Log") };
	char mhz[48];
	const int f = plat_cpu_mhz();
	snprintf(mhz, sizeof(mhz), "%d MHz \xc2\xb7 %s", f, f > 333 ? T("\xc3\xa9lev\xc3\xa9" "e", "high") : "standard");
	VptvMachineDesc md;
	const int has_md = vptv_machine_describe(a->machine_id[0] ? a->machine_id : "jakks_gkr_mv_i2c", &md) == 0;
	const char *vals2[4] = { VPTV_CORE_VERSION, has_md ? md.short_name : "-", mhz, "logs/session.log" };
	for (int i = 0; i < 4; i++) {
		const float ix = 46 + i * 222;
		gfx_text(FONT_MEDIUM, TS(14), ix, 356, C_MUTED, keys[i]);
		gfx_text(i == 3 ? FONT_MONO : FONT_SEMIBOLD, TS(16), ix, 377, C_TEXT, vals2[i]);
	}

	const Hint hints[] = {
		{ GLYPH_SQUARE, T("Exporter dans logs/", "Export to logs/") },
		{ GLYPH_TRIANGLE, a->cfg.overlay ? T("Masquer la surimpression", "Hide the overlay") : T("Afficher en surimpression", "Show as overlay") },
		{ GLYPH_CIRCLE, T("Retour", "Back") }
	};
	ui_footer(hints, 3);
}
