/*  VitaPlugTV frontend: splash, home and about screens. GPL-3.0-or-later. */
#include "app.h"
#include "update.h"
#include "drivers.h"
#include "gamemeta.h"

#include <stdio.h>
#include <string.h>

/* ------------------------------------------------------------------ splash --- */

#define SPLASH_US 1600000

static void splash_curves(void)
{
	gfx_quad_curve(-10, 528, 560, 532, 970, 340, 2.2f, HEX(0x1E43A6));
	gfx_quad_curve(220, 552, 690, 520, 970, 392, 3.0f, HEX(0xC46A00));
}

void scr_splash(App *a)
{
	const uint64_t el = plat_time_us() - a->splash_start;
	/* the work is spread over the first frames so the bar moves */
	if (a->splash_step == 0 && el > 150000) {
		int n = 0;
		vptv_machine_list(&n);
		plat_log(LOG_INFO, "core %s: %d machine profiles", VPTV_CORE_VERSION, n);
		a->splash_step = 1;
	} else if (a->splash_step == 1 && el > 500000) {
		app_rescan(a);
		a->splash_step = 2;
	}

	ui_backdrop(a->frame, 0x50);
	splash_curves();
	ui_logo_icon(416, 92, 112, C_TEXT, 1);
	const int ws = 62;
	const float ww = ui_wordmark_width(ws);
	ui_wordmark(480 - ww / 2, 236, ws);
	gfx_text_center(FONT_ITALIC, 21, 480, 316, C_TEXT2, "Plug & Play classics on PS Vita");
	gfx_text_center(FONT_MEDIUM, 16, 480, 346, C_MUTED, T("par " APP_DEVELOPER, "by " APP_DEVELOPER));

	float p = (float)el / SPLASH_US;
	if (p > 1) p = 1;
	gfx_rrect(320, 381, 320, 6, 3, HEX(0x1D2A5C));
	gfx_rrect(320, 381, 320 * p, 6, 3, C_ORANGE);
	const char *status = a->splash_step == 0 ? T("initialisation du core \xce\xbcnSP", "starting the \xce\xbcnSP core")
		: a->splash_step == 1 ? T("analyse des dumps", "scanning the dumps") : T("pr\xc3\xaat", "ready");
	char line[128];
	snprintf(line, sizeof(line), "%s %s", T("Chargement\xe2\x80\xa6", "Loading\xe2\x80\xa6"), status);
	gfx_text_center(FONT_MEDIUM, 15, 480, 400, C_MUTED, line);

	char v1[96];
	snprintf(v1, sizeof(v1), "v%s \xc2\xb7 %s", APP_VERSION, T(APP_BUILD_KIND, APP_BUILD_KIND_EN));
	gfx_text_right(FONT_MEDIUM, 15, 936, 482, C_MUTED, v1);
	gfx_text_right(FONT_MEDIUM, 15, 936, 503, C_MUTED, "core SPG243 \xc2\xb7 ux0:data/vitaplugtv/");

	if (a->lib.scanned && a->lib.artwork_files == 0)
		ui_toast(T("Dossier artwork/ vide : jaquettes g\xc3\xa9n\xc3\xa9riques utilis\xc3\xa9" "es",
			"artwork/ folder empty: generic covers in use"), 1);

	if (a->splash_step == 2 && el >= SPLASH_US + 600000)
		a->screen = SCR_HOME;
}

/* -------------------------------------------------------------------- home --- */

static const Game *last_game(const App *a)
{
	return a->cfg.last_game[0] ? lib_find(&a->lib, a->cfg.last_game) : NULL;
}

/* home backdrop: the pictogram pattern, with the real title screens of your games (captured by
 * the app from your own dumps, artwork/<id>/) floating behind it */
static void home_backdrop(App *a)
{
	ui_backdrop(a->frame, 0x70);
	int shown = 0;
	for (int i = 0; i < a->lib.count && shown < 6; i++) {
		Game *g = &a->lib.games[i];
		if (g->builtin)
			continue;
		GfxImage *img = meta_face(g->id, meta_get(g->id, &g->meta));
		if (!img)
			continue;
		static const float pos[6][2] = { { 470, 70 }, { 700, 120 }, { 560, 250 }, { 790, 300 }, { 480, 380 }, { 300, 410 } };
		const float w = 150, h = 112, bob = (float)((a->frame / 4 + shown * 37) % 120);
		const float dy = (bob < 60 ? bob : 120 - bob) * 0.15f;
		gfx_rrect(pos[shown][0] - 3, pos[shown][1] - 3 + dy, w + 6, h + 6, 10, HEXA(0x2A3A80, 0x60));
		gfx_image_draw(img, pos[shown][0], pos[shown][1] + dy, w, h, HEXA(0xFFFFFF, 0x50));
		shown++;
	}
	gfx_rect(0, 0, SCREEN_W, SCREEN_H, HEXA(0x0B1230, 0x60));
}

/* focus: 0..5 = tiles (2 columns x 3 rows), 6 = the "continue" card */
void scr_home(App *a)
{
	static uint64_t quit_armed;
	const Game *lg = last_game(a);

	int f = a->home_focus;
	if (f == 6) {
		if (a->keys & K_RIGHT) f = 0;
	} else {
		const int col = f % 2, row = f / 2;
		if (a->keys & K_LEFT) f = col ? f - 1 : 6;
		if (a->keys & K_RIGHT && !col) f = f + 1;
		if (a->keys & K_UP && row > 0) f -= 2;
		if (a->keys & K_DOWN && row < 2) f += 2;
	}
	a->home_focus = f;
	if (a->keys & K_OK) {
		switch (a->home_focus) {
		case 0: a->lib_filter = 0; app_rescan(a); app_push(a, SCR_LIBRARY); break;
		case 1: a->lib_filter = 1; app_rescan(a); app_push(a, SCR_LIBRARY); break;
		case 2: browser_open(a, a->br_path); app_push(a, SCR_BROWSER); break;
		case 3: a->set_backup = a->cfg; a->set_focus = 0; app_push(a, SCR_SETTINGS); break;
		case 4: app_push(a, SCR_DIAG); break;
		case 5: app_push(a, SCR_ABOUT); break;
		case 6:
			if (lg)
				play_start(a, (int)(lg - a->lib.games), play_has_state(a, (int)(lg - a->lib.games), 0));
			else {
				browser_open(a, a->br_path);
				app_push(a, SCR_BROWSER);
			}
			break;
		}
		if (a->screen != SCR_HOME)
			return;
	}
	if (a->keys & K_BACK) {
		const uint64_t now = plat_time_us();
		if (quit_armed && now - quit_armed < 2500000) {
			a->quit = 1;
		} else {
			quit_armed = now;
			app_toast(a, 0, "%s", T("Appuyez encore sur \xe2\x97\x8b pour quitter", "Press \xe2\x97\x8b again to quit"));
		}
	}

	home_backdrop(a);
	ui_header(NULL, NULL);
	gfx_text_right(FONT_ITALIC, TS(15), 932, 24, C_MUTED, "by " APP_DEVELOPER);

	/* continue card (left, big touch target) */
	const float cx = 28, cy = 84, cw = 412, ch = 336;
	const int cf = a->home_focus == 6;
	gfx_rrect(cx, cy, cw, ch, 20, HEXA(0x111B45, 0xF0));
	gfx_rrect_outline(cx, cy, cw, ch, 20, cf ? 3 : 1.5f, cf ? C_ORANGE : C_PANEL_LINE);
	if (lg) {
		Game *lgm = &a->lib.games[lg - a->lib.games];
		const GameDbEntry *e = lg->db ? lg->db : lg->named;
		GameMeta *mt = meta_get(lgm->id, &lgm->meta);
		GfxImage *pic = meta_face(lgm->id, mt);
		if (pic)
			gfx_image_draw(pic, cx + 16, cy + 16, cw - 32, 180, HEX(0xFFFFFF));
		else
			ui_cover(cx + 16, cy + 16, cw - 32, 180, 12, e ? e->cover_bg : C_PANEL_HI, e ? e->cover_fg : C_TEXT, e ? e->mono : "?", 80, NULL);
		gfx_text(FONT_MEDIUM, TS(13), cx + 20, cy + 206, C_MUTED, T("DERNIER JEU LANC\xc3\x89", "LAST GAME PLAYED"));
		gfx_text(FONT_BOLD, gfx_fit_size(FONT_BOLD, TS(22), cw - 40, lg->title), cx + 20, cy + 224, C_TEXT, lg->title);
		const int has_resume = play_has_state(a, (int)(lg - a->lib.games), 0);
		const float bx = cx + 20, by = cy + ch - 70, bw = cw - 40, bh = 54;
		gfx_rrect(bx, by, bw, bh, bh / 2, cf || ui_pressing(cx, cy, cw, ch) ? C_ORANGE : C_ORANGE_DK);
		ui_icon_play(bx + bw / 2 - 70, by + bh / 2, 9, C_INK);
		gfx_text(FONT_BOLD, TS(21), bx + bw / 2 - 52, by + bh / 2 - TS(21) * 0.65f, C_INK,
			has_resume ? T("Reprendre", "Resume") : T("Jouer", "Play"));
	} else {
		ui_tv_ghost(cx + cw / 2, cy + 120, 150, C_TV_GHOST);
		gfx_text_center(FONT_BOLD, TS(20), cx + cw / 2, cy + 214, C_TEXT, T("Aucun jeu lanc\xc3\xa9 pour l'instant", "No game played yet"));
		gfx_text_center(FONT_MEDIUM, TS(15), cx + cw / 2, cy + 244, C_MUTED, T("Importez votre dump pour commencer", "Import your dump to start"));
		const float bx = cx + 20, by = cy + ch - 70, bw = cw - 40, bh = 54;
		gfx_rrect(bx, by, bw, bh, bh / 2, cf ? C_ORANGE : C_ORANGE_DK);
		gfx_text_center(FONT_BOLD, TS(21), bx + bw / 2, by + bh / 2 - TS(21) * 0.65f, C_INK, T("Importer un jeu", "Import a game"));
	}
	if (ui_tap(cx, cy, cw, ch)) {
		a->home_focus = 6;
		app_inject(a, K_OK);
	}

	/* tiles */
	char nlib[48], nfav[48], ndrv[48];
	snprintf(nlib, sizeof(nlib), "%d %s", a->lib.dumps, a->lib.dumps > 1 ? T("jeux", "games") : T("jeu", "game"));
	snprintf(nfav, sizeof(nfav), "%d %s", fav_count(), T("favori(s)", "favorite(s)"));
	snprintf(ndrv, sizeof(ndrv), "%s", T("dumps, drivers, packs", "dumps, drivers, packs"));
	const char *labels[6] = {
		T("Biblioth\xc3\xa8que", "Library"), T("Favoris", "Favorites"), T("Importer", "Import"),
		T("Param\xc3\xa8tres", "Settings"), T("Diagnostic", "Diagnostics"), T("\xc3\x80 propos", "About")
	};
	const char *subs[6] = { nlib, nfav, ndrv, T("image, son, langue", "picture, sound, language"),
		T("fps, audio, journal", "fps, audio, log"), APP_DEVELOPER };
	for (int i = 0; i < 6; i++) {
		const float x = 460 + (i % 2) * 242, y = 84 + (i / 2) * 116;
		if (ui_tile(x, y, 230, 104, i, labels[i], subs[i], a->home_focus == i)) {
			a->home_focus = i;
			app_inject(a, K_OK);
		}
	}

	char strip[160];
	snprintf(strip, sizeof(strip), "%d %s \xc2\xb7 %d %s \xc2\xb7 v%s", a->lib.dumps, T("dump(s)", "dump(s)"), drivers_count(),
		T("jeux reconnus par les drivers", "games known to the drivers"), APP_VERSION);
	gfx_text(FONT_MEDIUM, TS(14), 30, 438, C_MUTED, strip);

	const Hint hints[] = { { GLYPH_DPAD, T("Choisir", "Move") }, { GLYPH_CROSS, T("Ouvrir", "Open") }, { GLYPH_CIRCLE, T("Quitter", "Quit") } };
	ui_footer(hints, 3);
}

/* ------------------------------------------------------------------- about --- */

void scr_about(App *a)
{
	if (a->keys & (K_BACK | K_OK))
		app_pop(a);
	if (a->keys & K_TRIANGLE)
		update_check(a, 1);
	ui_background();
	ui_header(T("\xc3\x80 propos", "About"), NULL);

	ui_logo_icon(40, 92, 64, C_TEXT, 1);
	ui_wordmark(130, 92, 40);
	char v[128];
	snprintf(v, sizeof(v), "v%s \xc2\xb7 core %s \xc2\xb7 %s", APP_VERSION, VPTV_CORE_VERSION, T(APP_BUILD_KIND, APP_BUILD_KIND_EN));
	gfx_text(FONT_MEDIUM, TS(16), 132, 142, C_TEXT2, v);
	gfx_text(FONT_SEMIBOLD, TS(17), 132, 164, C_ORANGE, T("D\xc3\xa9velopp\xc3\xa9 par " APP_DEVELOPER, "Developed by " APP_DEVELOPER));

	const char *lines_fr[] = {
		"Logiciel libre sous licence GPL-3.0-or-later. Aucune ROM, aucun BIOS, aucune jaquette commerciale n'est fourni.",
		"C\xc5\x93ur \xce\xbcnSP : port C du c\xc5\x93ur MAME (GPL-2.0+, Segher Boessenkool, Ryan Holtz, David Haywood).",
		"P\xc3\xa9riph\xc3\xa9riques SPG2xx, vid\xc3\xa9o, audio, I2C : port C de MAME (BSD-3-Clause, Ryan Holtz, David Haywood, smf).",
		"Lecteur zip : ReBOX (GPL-2.0+). Polices Exo 2 et JetBrains Mono (SIL OFL 1.1). Mises \xc3\xa0 jour : libcurl, OpenSSL, VitaShell (GPL-3.0+).",
		"R\xc3\xa9" "f\xc3\xa9rences : MAME d2cacf08, ReBOX ad8fc757. Les noms de jeux sont des marques de leurs d\xc3\xa9tenteurs.",
		"Compatibilit\xc3\xa9 : seul un essai r\xc3\xa9" "el fait passer un jeu au-del\xc3\xa0 de \xc2\xab identifi\xc3\xa9 \xc2\xbb.",
	};
	const char *lines_en[] = {
		"Free software, GPL-3.0-or-later. No ROM, BIOS or commercial artwork is included.",
		"\xce\xbcnSP core: C port of MAME's core (GPL-2.0+, Segher Boessenkool, Ryan Holtz, David Haywood).",
		"SPG2xx peripherals, video, audio, I2C: C port of MAME (BSD-3-Clause, Ryan Holtz, David Haywood, smf).",
		"Zip reader: ReBOX (GPL-2.0+). Fonts Exo 2 and JetBrains Mono (SIL OFL 1.1). Updates: libcurl, OpenSSL, VitaShell (GPL-3.0+).",
		"References: MAME d2cacf08, ReBOX ad8fc757. Game names are trademarks of their owners.",
		"Compatibility: only a real test moves a game past \"identified\".",
	};
	float y = 198;
	for (int i = 0; i < 6; i++)
		y += gfx_text_wrap(FONT_MEDIUM, TS(15), 40, y, 880, 22, C_TEXT2, a->french ? lines_fr[i] : lines_en[i], 1) + 8;

	char dir[300];
	snprintf(dir, sizeof(dir), "%s : %s", T("Dumps", "Dumps"), a->lib.dir);
	gfx_text(FONT_MONO, TS(14), 40, 452, C_MUTED, dir);
	const Hint hints[] = { { GLYPH_TRIANGLE, T("Rechercher une mise \xc3\xa0 jour", "Check for updates") }, { GLYPH_CIRCLE, T("Retour", "Back") } };
	ui_footer(hints, 2);
}
