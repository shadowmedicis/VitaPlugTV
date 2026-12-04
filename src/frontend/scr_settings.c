/*  VitaPlugTV frontend: global settings and per-game settings. GPL-3.0-or-later. */
#include "app.h"
#include "drivers.h"
#include "update.h"

#include <stdio.h>
#include <string.h>

#define ROW_X 28
#define ROW_Y 81
#define ROW_DY 46
#define ROW_H 40

static void row_frame(float x, float y, float w, int focused)
{
	if (focused) {
		gfx_rrect(x - 2, y - 2, w + 4, ROW_H + 4, 12, C_BLUE_LIGHT);
		gfx_rrect(x, y, w, ROW_H, 11, C_BLUE);
	} else {
		gfx_rrect(x, y, w, ROW_H, 11, C_ROW);
	}
}

static void arrows_value(float cx, float y, const char *v, int focused, int muted)
{
	const uint32_t ac = focused ? C_TEXT : C_MUTED;
	gfx_text_center(FONT_SEMIBOLD, TS(19), cx - 78, y + 8, ac, "\xe2\x80\xb9");
	gfx_text_center(FONT_SEMIBOLD, TS(19), cx + 77, y + 8, ac, "\xe2\x80\xba");
	const int s = gfx_fit_size(FONT_SEMIBOLD, TS(19), 140, v);
	gfx_text_center(FONT_SEMIBOLD, s, cx, y + ROW_H / 2 - s * 0.62f, muted ? C_MUTED : C_TEXT, v);
}

/* ---------------------------------------------------------------- global --- */

enum { G_LANG, G_RATIO, G_FILTER, G_VOLUME, G_MAPPING, G_ROMS, G_LOGS, G_TEXT, G_UPDATE, G_ROWS };

static int wrapi(int v, int n) { return (v % n + n) % n; }

static void change(App *a, int row, int dir)
{
	GlobalCfg *c = &a->cfg;
	switch (row) {
	case G_LANG: c->lang = wrapi(c->lang + dir, 3); app_apply_language(a); break;
	case G_RATIO: c->ratio = wrapi(c->ratio + dir, RATIO_COUNT); break;
	case G_FILTER: c->filter = wrapi(c->filter + dir, FILTER_COUNT); break;
	case G_VOLUME:
		c->volume += dir * 5;
		if (c->volume < 0) c->volume = 0;
		if (c->volume > 100) c->volume = 100;
		plat_audio_set_volume(c->volume);
		break;
	case G_MAPPING: c->mapping ^= 1; break;
	case G_ROMS: break;   /* fixed folder: OK opens the importer */
	case G_LOGS: c->log_level = wrapi(c->log_level + dir, 3); break;
	case G_TEXT: c->text_size ^= 1; app_apply_language(a); break;
	case G_UPDATE: c->update_auto ^= 1; break;
	}
}

static void reset_row(App *a, int row)
{
	GlobalCfg d;
	cfg_defaults(&d);
	GlobalCfg *c = &a->cfg;
	switch (row) {
	case G_LANG: c->lang = d.lang; app_apply_language(a); break;
	case G_RATIO: c->ratio = d.ratio; break;
	case G_FILTER: c->filter = d.filter; break;
	case G_VOLUME: c->volume = d.volume; plat_audio_set_volume(c->volume); break;
	case G_MAPPING: c->mapping = d.mapping; break;
	case G_LOGS: c->log_level = d.log_level; break;
	case G_TEXT: c->text_size = d.text_size; app_apply_language(a); break;
	case G_UPDATE: c->update_auto = d.update_auto; c->update_skip[0] = 0; break;
	}
}

static void preview(App *a, int row)
{
	const float px = 612, py = 81, pw = 320, ph = 379;
	gfx_rrect(px, py, pw, ph, 14, C_PANEL);
	gfx_rrect_outline(px, py, pw, ph, 14, 1.5f, C_PANEL_LINE);
	gfx_text(FONT_MEDIUM, TS(14), px + 19, py + 20, C_MUTED, T("APER\xc3\x87U", "PREVIEW"));
	const float bx = px + 19, by = py + 46, bw = 282, bh = 150;
	gfx_rrect(bx, by, bw, bh, 8, HEX(0x050A1E));

	const char *title = "", *desc = "";
	int per_game = 0;
	char buf[160];
	switch (row) {
	case G_LANG:
		title = T("Langue", "Language");
		desc = T("Langue de l'interface. \xc2\xab Syst\xc3\xa8me \xc2\xbb suit la langue de la console.",
			"Interface language. \"System\" follows the console language.");
		gfx_text_center(FONT_BOLD, 26, bx + bw / 2, by + 44, C_TEXT, a->french ? "Bonjour !" : "Hello!");
		gfx_text_center(FONT_MEDIUM, 15, bx + bw / 2, by + 86, C_MUTED, a->french ? "Fran\xc3\xa7" "ais" : "English");
		break;
	case G_RATIO: {
		title = T("Ratio d'image", "Aspect ratio");
		desc = T("Conserve les proportions de l'\xc3\xa9" "cran TV d'origine. \xc2\xab Plein \xc3\xa9" "cran \xc2\xbb \xc3\xa9tire l'image en 16:9 sur l'\xc3\xa9" "cran de la Vita.",
			"Keeps the proportions of the original TV picture. \"Full screen\" stretches it to the Vita's 16:9 screen.");
		per_game = 1;
		float w = bw, x = bx;
		if (a->cfg.ratio == RATIO_43) { w = bh * 4 / 3; x = bx + (bw - w) / 2; }
		if (a->cfg.ratio == RATIO_PIXEL2) { w = bh * 320 / 272; x = bx + (bw - w) / 2; }
		gfx_rect(x, by, w, bh, HEX(0x16245A));
		if (w < bw) {
			gfx_rect(x - 2, by, 2, bh, C_ORANGE);
			gfx_rect(x + w, by, 2, bh, C_ORANGE);
		}
		snprintf(buf, sizeof(buf), "%s", a->cfg.ratio == RATIO_43 ? T("4:3 \xc2\xb7 bandes lat\xc3\xa9rales", "4:3 \xc2\xb7 side bars")
			: a->cfg.ratio == RATIO_FULL ? "16:9" : T("640\xc3\x97" "480 \xc2\xb7 pixels nets", "640\xc3\x97" "480 \xc2\xb7 sharp pixels"));
		gfx_text_center(FONT_MEDIUM, 15, bx + bw / 2, by + bh / 2 - 10, C_TEXT2, buf);
		break;
	}
	case G_FILTER:
		title = T("Filtre vid\xc3\xa9o", "Video filter");
		desc = T("\xc2\xab Aucun \xc2\xbb garde des pixels nets. \xc2\xab Liss\xc3\xa9 \xc2\xbb adoucit l'image agrandie (filtrage bilin\xc3\xa9" "aire).",
			"\"None\" keeps sharp pixels. \"Smooth\" softens the scaled picture (bilinear filtering).");
		per_game = 1;
		for (int yy = 0; yy < 6; yy++)
			for (int xx = 0; xx < 10; xx++)
				gfx_rect(bx + 41 + xx * 20, by + 15 + yy * 20, 20, 20, ((xx + yy) & 1) ? C_ORANGE : C_BLUE);
		if (a->cfg.filter == FILTER_SMOOTH)
			gfx_rect(bx + 41, by + 15, 200, 120, HEXA(0x0B1230, 0x60));
		break;
	case G_VOLUME:
		title = "Volume";
		desc = T("Volume de sortie du son \xc3\xa9mul\xc3\xa9 (s'ajoute au volume de la console).",
			"Output level of the emulated sound (on top of the console volume).");
		for (int i = 0; i < 10; i++) {
			const float h = 12 + i * 11;
			gfx_rrect(bx + 30 + i * 23, by + bh - 15 - h, 15, h, 3, i * 10 < a->cfg.volume ? C_ORANGE : HEX(0x1D2A5C));
		}
		break;
	case G_MAPPING:
		title = T("Mapping des boutons", "Button mapping");
		desc = T("Correspondance par d\xc3\xa9" "faut des touches Vita vers la console. Chaque jeu peut la modifier (\xe2\x96\xb3 dans les param\xc3\xa8tres du jeu).",
			"Default mapping from Vita buttons to the console. Each game can change it (\xe2\x96\xb3 in the game settings).");
		ui_glyph(GLYPH_CROSS, bx + 50, by + 50, 13, C_TEXT2);
		gfx_text(FONT_SEMIBOLD, 17, bx + 75, by + 39, C_TEXT, label_map(a, map_default(&a->cfg, VB_CROSS)));
		ui_glyph(GLYPH_CIRCLE, bx + 50, by + 100, 13, C_TEXT2);
		gfx_text(FONT_SEMIBOLD, 17, bx + 75, by + 89, C_TEXT, label_map(a, map_default(&a->cfg, VB_CIRCLE)));
		break;
	case G_ROMS:
		title = T("Dossier des dumps", "Dumps folder");
		desc = T("Dossier propre \xc3\xa0 l'application : la biblioth\xc3\xa8que lance les jeux qui s'y trouvent. \xe2\x9c\x95 ouvre l'importation (copie depuis ux0:, uma0:...).",
			"The app's own folder: the library launches the games stored there. \xe2\x9c\x95 opens the importer (copy from ux0:, uma0:...).");
		ui_icon_folder(bx + 20, by + 30, 44, C_ORANGE);
		gfx_text_wrap(FONT_MONO, 14, bx + 76, by + 36, bw - 90, 20, C_TEXT, DIR_ROMS "/", 1);
		snprintf(buf, sizeof(buf), "%d %s \xc2\xb7 %d driver(s)", a->lib.dumps, T("dump(s)", "dump(s)"), drivers_files());
		gfx_text(FONT_MEDIUM, 15, bx + 76, by + 96, C_TEXT2, buf);
		break;
	case G_LOGS:
		title = T("Journaux (logs)", "Logs");
		desc = T("\xc3\x89" "crits dans ux0:data/vitaplugtv/logs/session.log : lancements, imports, erreurs et un relev\xc3\xa9 de performances toutes les 10 s en jeu.",
			"Written to ux0:data/vitaplugtv/logs/session.log: launches, imports, errors and a performance line every 10 s in game.");
		gfx_text(FONT_MONO, 13, bx + 14, by + 20, C_MUTED, "[  0.412] INFO launch jak_spdm");
		gfx_text(FONT_MONO, 13, bx + 14, by + 42, a->cfg.log_level ? C_TEXT2 : C_DIM, "[  9.208] ERR  ...");
		break;
	case G_TEXT:
		title = T("Taille du texte", "Text size");
		desc = T("Agrandit les textes des listes et des fiches pour la lecture sur l'\xc3\xa9" "cran 5\".",
			"Enlarges list and sheet text for reading on the 5\" screen.");
		gfx_text_center(FONT_BOLD, a->cfg.text_size ? 44 : 34, bx + bw / 2, by + 42, C_TEXT, "Aa");
		break;
	case G_UPDATE:
		title = T("Mises \xc3\xa0 jour", "Updates");
		desc = T("\xc2\xab Automatiques \xc2\xbb : au lancement, si le Wi-Fi est actif, VitaPlugTV cherche une nouvelle version sur GitHub et propose de l'installer. \xe2\x9c\x95 cherche maintenant.",
			"\"Automatic\": at start, with Wi-Fi on, VitaPlugTV looks for a new version on GitHub and offers to install it. \xe2\x9c\x95 checks now.");
		ui_logo_icon(bx + 24, by + 30, 44, C_TEXT, 1);
		snprintf(buf, sizeof(buf), "%s %s", T("Version install\xc3\xa9" "e", "Installed version"), APP_VERSION);
		gfx_text(FONT_SEMIBOLD, 17, bx + 84, by + 34, C_TEXT, buf);
		gfx_text(FONT_MONO, 13, bx + 84, by + 64, C_MUTED, "github.com/" UPDATE_REPO);
		if (a->cfg.update_skip[0]) {
			snprintf(buf, sizeof(buf), "%s %s", T("Version ignor\xc3\xa9" "e :", "Skipped version:"), a->cfg.update_skip);
			gfx_text(FONT_MEDIUM, 14, bx + 84, by + 92, C_DIM, buf);
		}
		break;
	}
	gfx_text(FONT_BOLD, TS(20), px + 19, py + 210, C_TEXT, title);
	const int h = gfx_text_wrap(FONT_MEDIUM, TS(16), px + 19, py + 243, pw - 38, 23, C_TEXT2, desc, 1);
	if (per_game)
		gfx_text(FONT_MEDIUM, TS(14), px + 19, py + 243 + h + 8, C_MUTED, T("Modifiable aussi par jeu.", "Can also be set per game."));
}

void scr_settings(App *a)
{
	if (a->keys & K_UP) a->set_focus = wrapi(a->set_focus - 1, G_ROWS);
	if (a->keys & K_DOWN) a->set_focus = wrapi(a->set_focus + 1, G_ROWS);
	if (a->set_focus == G_ROMS && (a->keys & (K_OK | K_RIGHT))) {
		cfg_save(&a->cfg);
		browser_open(a, a->br_path);
		app_push(a, SCR_BROWSER);
		return;
	}
	if (a->set_focus == G_UPDATE && (a->keys & K_OK)) {
		cfg_save(&a->cfg);
		update_check(a, 1);
		return;
	}
	if (a->keys & K_LEFT) change(a, a->set_focus, -1);
	if (a->keys & (K_RIGHT | K_OK)) change(a, a->set_focus, +1);
	if (a->keys & K_SQUARE) reset_row(a, a->set_focus);
	if (a->keys & K_BACK) {
		cfg_save(&a->cfg);
		plat_log_level(app_log_level(&a->cfg));
		app_toast(a, 0, "%s", T("Param\xc3\xa8tres enregistr\xc3\xa9s", "Settings saved"));
		app_pop(a);
		return;
	}

	ui_background();
	ui_header_title(T("Param\xc3\xa8tres", "Settings"), T("globaux \xc2\xb7 appliqu\xc3\xa9s \xc3\xa0 tous les jeux", "global \xc2\xb7 applied to every game"), 1);

	const char *labels[G_ROWS] = {
		T("Langue", "Language"), T("Ratio d'image", "Aspect ratio"), T("Filtre vid\xc3\xa9o", "Video filter"), "Volume",
		T("Mapping des boutons", "Button mapping"), T("Dossier des dumps", "Dumps folder"), T("Journaux (logs)", "Logs"),
		T("Taille du texte", "Text size"), T("Mises \xc3\xa0 jour", "Updates")
	};
	for (int i = 0; i < G_ROWS; i++) {
		const float y = ROW_Y + i * ROW_DY;
		if (ui_tap(ROW_X, y - 3, 560, ROW_DY)) {   /* touch: focus, then the left / right half changes the value */
			if (a->set_focus == i)
				app_inject(a, ui_touch.tx < 492 && i != G_ROMS ? K_LEFT : K_RIGHT);
			a->set_focus = i;
		}
		const int f = a->set_focus == i;
		row_frame(ROW_X, y, 560, f);
		gfx_text(f ? FONT_SEMIBOLD : FONT_MEDIUM, TS(19), ROW_X + 17, y + ROW_H / 2 - TS(19) * 0.62f, C_TEXT, labels[i]);
		char v[96];
		switch (i) {
		case G_LANG:
			arrows_value(492, y, a->cfg.lang == LANG_AUTO ? T("Syst\xc3\xa8me", "System") : a->cfg.lang == LANG_FR ? "Fran\xc3\xa7" "ais" : "English", f, 0);
			break;
		case G_RATIO: arrows_value(492, y, label_ratio(a, a->cfg.ratio), f, 0); break;
		case G_FILTER: arrows_value(492, y, label_filter(a, a->cfg.filter), f, 0); break;
		case G_VOLUME:
			gfx_rrect(370, y + ROW_H / 2 - 3.5f, 150, 7, 3.5f, HEX(0x26346C));
			gfx_rrect(370, y + ROW_H / 2 - 3.5f, 150 * a->cfg.volume / 100.0f, 7, 3.5f, C_ORANGE);
			snprintf(v, sizeof(v), "%d", a->cfg.volume);
			gfx_text_right(FONT_SEMIBOLD, TS(19), 572, y + ROW_H / 2 - TS(19) * 0.62f, C_TEXT, v);
			break;
		case G_MAPPING:
			snprintf(v, sizeof(v), "%s  \xe2\x80\xba", a->cfg.mapping ? T("A / B invers\xc3\xa9s", "A / B swapped") : T("Par d\xc3\xa9" "faut", "Default"));
			gfx_text_right(FONT_MEDIUM, TS(17), 572, y + ROW_H / 2 - TS(17) * 0.62f, f ? C_TEXT : C_TEXT2, v);
			break;
		case G_ROMS: {
			snprintf(v, sizeof(v), "%s/  \xe2\x80\xba", DIR_ROMS);
			const int s = gfx_fit_size(FONT_MONO, TS(15), 300, v);
			gfx_text_right(FONT_MONO, s, 572, y + ROW_H / 2 - s * 0.62f, f ? C_TEXT : C_TEXT2, v);
			break;
		}
		case G_LOGS:
			arrows_value(492, y, a->cfg.log_level == 0 ? T("D\xc3\xa9sactiv\xc3\xa9s", "Off") : a->cfg.log_level == 1 ? T("Normaux", "Normal") : T("D\xc3\xa9taill\xc3\xa9s", "Detailed"), f, 0);
			break;
		case G_TEXT: arrows_value(492, y, a->cfg.text_size ? T("Grande", "Large") : T("Normale", "Normal"), f, 0); break;
		case G_UPDATE: arrows_value(492, y, a->cfg.update_auto ? T("Automatiques", "Automatic") : T("Manuelles", "Manual"), f, 0); break;
		}
	}
	preview(a, a->set_focus);

	const Hint hints[] = {
		{ GLYPH_DPAD, T("Changer", "Change") }, { GLYPH_SQUARE, T("R\xc3\xa9initialiser", "Reset") },
		{ GLYPH_CIRCLE, T("Enregistrer et retour", "Save and back") }
	};
	ui_footer(hints, 3);
}

/* -------------------------------------------------------------- per game --- */

enum { GS_PROFILE = 0, GS_RATIO, GS_FILTER, GS_FSKIP, GS_COMBO, GS_RESET, GS_ROWS };   /* no clock option: stock clocks only */

static const int s_map_rows[] = { VB_CROSS, VB_CIRCLE, VB_SQUARE, VB_TRIANGLE, -1 /* d-pad */, -2 /* stick */, VB_L, VB_R, VB_START, VB_SELECT };
#define MAP_ROWS 10

static int cycle(int v, int max, int dir)
{
	/* -1 (global) -> 0 .. max-1 -> -1 */
	v += dir;
	if (v >= max) v = -1;
	if (v < -1) v = max - 1;
	return v;
}

static int profile_index(const char *id)
{
	int n;
	const VptvMachineDesc *d = vptv_machine_list(&n);
	for (int i = 0; i < n; i++)
		if (!strcmp(d[i].id, id))
			return i;
	return -1;
}

static void gs_change(App *a, const Game *g, int row, int dir)
{
	GameCfg *c = &a->gcfg;
	switch (row) {
	case GS_PROFILE: {
		if (g->db)
			break;   /* identified dumps use the profile of their manifest */
		int n;
		const VptvMachineDesc *d = vptv_machine_list(&n);
		int i = profile_index(c->machine) + dir;
		if (i < -1) i = n - 1;
		if (i >= n) i = -1;
		snprintf(c->machine, sizeof(c->machine), "%s", i < 0 ? "" : d[i].id);
		break;
	}
	case GS_RATIO: c->ratio = cycle(c->ratio, RATIO_COUNT, dir); break;
	case GS_FILTER: c->filter = cycle(c->filter, FILTER_COUNT, dir); break;
	case GS_FSKIP: c->frameskip = cycle(c->frameskip, FSKIP_COUNT, dir); break;
	case GS_COMBO: c->pause_combo = cycle(c->pause_combo, COMBO_COUNT, dir); break;
	case GS_RESET: {
		char keep[32];
		snprintf(keep, sizeof(keep), "%s", c->machine);
		game_cfg_defaults(c);
		snprintf(c->machine, sizeof(c->machine), "%s", keep);
		break;
	}
	}
}

static void gs_leave(App *a, const Game *g)
{
	game_cfg_save(g->id, &a->gcfg);
	((Game *)g)->cfg_known = 0;
	if (a->gset_from_pause && a->machine) {
		a->play_cfg = a->gcfg;
		app_pop(a);
		return;
	}
	app_pop(a);
}

void scr_game_settings(App *a)
{
	const Game *g = &a->lib.games[a->gset_from_pause ? a->play_game : a->sel];
	GameCfg *c = &a->gcfg;

	if (a->gset_panel == 0) {
		if (a->keys & K_UP) a->gset_focus = wrapi(a->gset_focus - 1, GS_ROWS);
		if (a->keys & K_DOWN) a->gset_focus = wrapi(a->gset_focus + 1, GS_ROWS);
		if (a->keys & K_LEFT) gs_change(a, g, a->gset_focus, -1);
		if (a->keys & (K_RIGHT | K_OK)) gs_change(a, g, a->gset_focus, +1);
		if (a->keys & K_TRIANGLE) a->gset_panel = 1;
		if (a->keys & K_BACK) {
			gs_leave(a, g);
			return;
		}
	} else {
		if (a->keys & K_UP) a->gset_map_focus = wrapi(a->gset_map_focus - 1, MAP_ROWS);
		if (a->keys & K_DOWN) a->gset_map_focus = wrapi(a->gset_map_focus + 1, MAP_ROWS);
		const int vb = s_map_rows[a->gset_map_focus];
		const int dir = (a->keys & K_LEFT) ? -1 : (a->keys & (K_RIGHT | K_OK)) ? 1 : 0;
		if (dir) {
			if (vb == -2) {
				c->stick ^= 1;
			} else if (vb >= 0) {
				int cur = c->map[vb] >= 0 ? c->map[vb] : map_default(&a->cfg, vb);
				cur = wrapi(cur + dir, MAP_COUNT);
				c->map[vb] = cur == map_default(&a->cfg, vb) ? -1 : cur;
			}
		}
		if (a->keys & (K_BACK | K_TRIANGLE))
			a->gset_panel = 0;
	}

	ui_background();
	const GameDbEntry *e = g->db ? g->db : g->named;
	ui_cover(28, 12, 41, 41, 8, e ? e->cover_bg : C_PANEL_HI, e ? e->cover_fg : C_TEXT, e ? e->mono : "?", 16, NULL);
	gfx_text(FONT_BOLD, 25, 82, 8, C_TEXT, T("Param\xc3\xa8tres du jeu", "Game settings"));
	char sub[200];
	snprintf(sub, sizeof(sub), "%s \xc2\xb7 config/%s.cfg", g->title, g->id);
	gfx_text(FONT_MEDIUM, gfx_fit_size(FONT_MEDIUM, TS(15), 600, sub), 82, 38, C_MUTED, sub);
	gfx_rect(0, 64, SCREEN_W, 1, C_LINE);

	const float rw = 440;
	for (int i = 0; i < GS_RESET; i++) {
		const float y = ROW_Y + i * ROW_DY;
		if (ui_tap(ROW_X, y - 3, rw, ROW_DY)) {
			if (a->gset_panel == 0 && a->gset_focus == i)
				app_inject(a, ui_touch.tx < ROW_X + rw / 2 ? K_LEFT : K_RIGHT);
			a->gset_panel = 0;
			a->gset_focus = i;
		}
		const int f = a->gset_panel == 0 && a->gset_focus == i;
		row_frame(ROW_X, y, rw, f);
		const char *label = "";
		const char *val = "";
		int own = 0;
		char buf[64];
		switch (i) {
		case GS_PROFILE: {
			label = T("Profil machine", "Machine profile");
			const char *mid = game_machine(g, c->machine);
			static VptvMachineDesc dd;
			val = mid[0] && vptv_machine_describe(mid, &dd) == 0 ? dd.short_name : T("\xc3\x80 choisir", "To choose");
			own = !g->db && c->machine[0];
			break;
		}
		case GS_RATIO: label = T("Ratio d'image", "Aspect ratio"); own = c->ratio >= 0; val = own ? label_ratio(a, c->ratio) : "Global"; break;
		case GS_FILTER: label = T("Filtre vid\xc3\xa9o", "Video filter"); own = c->filter >= 0; val = own ? label_filter(a, c->filter) : "Global"; break;
		case GS_FSKIP: label = T("Saut d'images", "Frame skip"); own = c->frameskip >= 0; val = own ? label_frameskip(a, c->frameskip) : "Global"; break;
		case GS_COMBO:
			label = T("Ouvrir le menu pause", "Open the pause menu");
			own = c->pause_combo >= 0;
			snprintf(buf, sizeof(buf), "%s", label_combo(a, own ? c->pause_combo : COMBO_LR_START));
			val = buf;
			break;
		}
		gfx_text(f ? FONT_SEMIBOLD : FONT_MEDIUM, TS(19), ROW_X + 17, y + ROW_H / 2 - TS(19) * 0.62f, C_TEXT, label);
		const int vs = gfx_fit_size(FONT_SEMIBOLD, TS(19), 190, val);
		const int vw = gfx_text_right(FONT_SEMIBOLD, vs, ROW_X + rw - 34, y + ROW_H / 2 - vs * 0.62f, own || i == GS_COMBO ? C_TEXT : C_MUTED, val);
		gfx_text(FONT_SEMIBOLD, TS(19), ROW_X + rw - 24, y + ROW_H / 2 - TS(19) * 0.62f, f ? C_TEXT : C_MUTED, "\xe2\x80\xba");
		if (own)
			gfx_circle(ROW_X + rw - 34 - vw - 18, y + ROW_H / 2, 4.5f, C_ORANGE);
	}
	const float ny = ROW_Y + GS_RESET * ROW_DY + 4;
	gfx_circle(ROW_X + 7, ny + 9, 4.5f, C_ORANGE);
	gfx_text(FONT_MEDIUM, gfx_fit_size(FONT_MEDIUM, TS(15), 420, T("Valeur propre \xc3\xa0 ce jeu \xc2\xb7 les autres suivent les param\xc3\xa8tres globaux", "Value of this game \xc2\xb7 the others follow the global settings")),
		ROW_X + 20, ny, C_TEXT2, T("Valeur propre \xc3\xa0 ce jeu \xc2\xb7 les autres suivent les param\xc3\xa8tres globaux", "Value of this game \xc2\xb7 the others follow the global settings"));
	{
		const int f = a->gset_panel == 0 && a->gset_focus == GS_RESET;
		const char *t = T("Revenir aux param\xc3\xa8tres globaux", "Back to the global settings");
		const float bw = (float)gfx_text_width(FONT_SEMIBOLD, TS(16), t) + 44;
		const float by = ny + 30;
		if (ui_tap(ROW_X, by - 4, bw, 48)) {
			a->gset_panel = 0;
			a->gset_focus = GS_RESET;
			app_inject(a, K_OK);
		}
		gfx_rrect(ROW_X, by, bw, 40, 20, f ? C_BLUE : C_PANEL);
		gfx_rrect_outline(ROW_X, by, bw, 40, 20, 1.5f, f ? C_BLUE_LIGHT : C_PANEL_LINE);
		gfx_text_center(FONT_SEMIBOLD, TS(16), ROW_X + bw / 2, by + 10, C_TEXT, t);
	}

	/* mapping panel */
	const float px = 492, py = 81, pw = 440, ph = 392;
	gfx_rrect(px, py, pw, ph, 14, C_PANEL);
	gfx_rrect_outline(px, py, pw, ph, 14, 1.5f, a->gset_panel ? C_ORANGE : C_PANEL_LINE);
	gfx_text(FONT_MEDIUM, TS(14), px + 19, py + 16, C_MUTED, "PS VITA");
	gfx_text_right(FONT_MEDIUM, TS(14), px + pw - 19, py + 16, C_MUTED, "CONSOLE PLUG & PLAY");
	gfx_rect(px + 19, py + 40, pw - 38, 1, C_PANEL_LINE);
	for (int i = 0; i < MAP_ROWS; i++) {
		const float y = py + 48 + i * 34;
		const int vb = s_map_rows[i];
		if (ui_tap(px + 10, y - 2, pw - 20, 34)) {   /* touch: a tap on the focused row changes it */
			if (a->gset_panel && a->gset_map_focus == i)
				app_inject(a, K_RIGHT);
			a->gset_panel = 1;
			a->gset_map_focus = i;
		}
		const int f = a->gset_panel && a->gset_map_focus == i;
		if (f)
			gfx_rrect(px + 10, y - 2, pw - 20, 32, 8, HEXA(0x2167FF, 0x55));
		Glyph gl = GLYPH_CROSS;
		const char *name = "";
		switch (vb) {
		case VB_CROSS: gl = GLYPH_CROSS; break;
		case VB_CIRCLE: gl = GLYPH_CIRCLE; break;
		case VB_SQUARE: gl = GLYPH_SQUARE; break;
		case VB_TRIANGLE: gl = GLYPH_TRIANGLE; break;
		case VB_L: gl = GLYPH_L; break;
		case VB_R: gl = GLYPH_R; break;
		case VB_START: gl = GLYPH_START; break;
		case VB_SELECT: gl = GLYPH_SELECT; break;
		case -1: gl = GLYPH_DPAD; name = T("Croix directionnelle", "D-pad"); break;
		case -2: gl = GLYPH_STICK; name = T("Stick gauche", "Left stick"); break;
		}
		if (vb >= 0)
			name = label_vb(a, vb);
		int target;
		const char *tv;
		int unassigned = 0;
		if (vb == -1) tv = T("Directions", "Directions");
		else if (vb == -2) { tv = c->stick ? T("Directions", "Directions") : T("Non assign\xc3\xa9", "Unassigned"); unassigned = !c->stick; }
		else {
			target = c->map[vb] >= 0 ? c->map[vb] : map_default(&a->cfg, vb);
			tv = label_map(a, target);
			unassigned = target == MAP_NONE;
		}
		ui_glyph(gl, px + 33, y + 14, 10, unassigned ? C_DIM : C_TEXT2);
		gfx_text(FONT_MEDIUM, TS(16), px + 56, y + 4, unassigned ? C_MUTED : C_TEXT, name);
		const float tw = (float)gfx_text_width(FONT_SEMIBOLD, TS(15), tv) + 22;
		const float tx = px + pw - 19 - tw;
		if (unassigned)
			gfx_rrect_dashed(tx, y + 1, tw, 26, 6, 1.5f, 4, C_DIM);
		else
			gfx_rrect(tx, y + 1, tw, 26, 6, HEX(0x26346C));
		gfx_text_center(FONT_SEMIBOLD, TS(15), tx + tw / 2, y + 4, unassigned ? C_MUTED : C_TEXT, tv);
	}

	const Hint hints[] = {
		{ GLYPH_CROSS, T("Modifier", "Change") }, { GLYPH_TRIANGLE, T("Remapper une touche", "Remap a button") },
		{ GLYPH_CIRCLE, T("Enregistrer et retour", "Save and back") }
	};
	ui_footer(hints, 3);
}
