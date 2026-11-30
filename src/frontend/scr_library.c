/*  VitaPlugTV frontend: library grid and game sheet. GPL-3.0-or-later. */
#include "app.h"
#include "gamemeta.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

/* 4 x 2 cards fully visible (0.1 showed one row of 3: newly imported games sat off screen) */
#define COLS 4
#define CARD_W 212
#define CARD_H 172
#define CARD_X0 29
#define CARD_DX 230
#define GRID_Y 133
#define ROW_DY 186

static int contains_ci(const char *s, const char *needle)
{
	if (!needle[0])
		return 1;
	for (; *s; s++) {
		int i = 0;
		while (needle[i] && s[i] && tolower((unsigned char)s[i]) == tolower((unsigned char)needle[i]))
			i++;
		if (!needle[i])
			return 1;
	}
	return 0;
}

static int in_filter(const Game *g, int filter)
{
	switch (filter) {
	case 1: return fav_is(g->id);
	case 2: return g->status == COMPAT_PLAYABLE || g->status == COMPAT_COMPLETE;
	case 3: return g->status == COMPAT_UNTESTED;
	default: return 1;
	}
}

void lib_rebuild_view(App *a)
{
	a->view_n = 0;
	for (int i = 0; i < a->lib.count; i++)
		if (in_filter(&a->lib.games[i], a->lib_filter) && contains_ci(a->lib.games[i].title, a->search))
			a->view[a->view_n++] = i;
	if (a->lib_cursor >= a->view_n)
		a->lib_cursor = a->view_n ? a->view_n - 1 : 0;
}

static int filter_count(const App *a, int f)
{
	int n = 0;
	for (int i = 0; i < a->lib.count; i++)
		n += in_filter(&a->lib.games[i], f);
	return n;
}

static const GameDbEntry *entry_of(const Game *g) { return g->db ? g->db : g->named; }

static void hw_line(const App *a, const Game *g, char *out, size_t n)
{
	if (g->db) {
		snprintf(out, n, "%s", g->db->short_hw);
	} else if (g->named) {
		snprintf(out, n, "%s", T("Mat\xc3\xa9riel inconnu", "Unknown hardware"));
	} else {
		const char *cm = game_cfg_machine((Game *)g);
		VptvMachineDesc d;
		const int own = cm[0] && vptv_machine_describe(cm, &d) == 0;
		if (!own)
			vptv_machine_describe(game_auto_machine(g), &d);
		snprintf(out, n, "%s%s", own ? "" : "Auto \xc2\xb7 ", d.short_name);
	}
}

static void draw_image_fit(GfxImage *img, float x, float y, float w, float h, uint32_t tint)
{
	int iw, ih;
	gfx_image_size(img, &iw, &ih);
	const float s = ((float)w / iw < (float)h / ih) ? (float)w / iw : (float)h / ih;
	gfx_image_draw(img, x + (w - iw * s) / 2, y + (h - ih * s) / 2, iw * s, ih * s, tint);
}

static void draw_cover(App *a, Game *g, float x, float y, float w, float h, int big)
{
	GameMeta *m = meta_get(g->id, &g->meta);
	GfxImage *cover = meta_image(g->id, m, META_COVER);
	GfxImage *face = cover ? cover : meta_face(g->id, m);
	if (face) {
		gfx_rrect(x, y, w, h, 10, C_BG_DEEP);
		draw_image_fit(face, x, y, w, h, HEX(0xFFFFFF));
		if (!cover)
			gfx_text(FONT_MEDIUM, TS(13), x + 12, y + h - 24, HEXA(0xFFFFFF, 0xC0), T("Capture du jeu", "In-game capture"));
		return;
	}
	const GameDbEntry *e = entry_of(g);
	if (e) {
		const char *cap = big ? T("Jaquette g\xc3\xa9n\xc3\xa9rique \xc2\xb7 ajoutez la v\xc3\xb4tre dans artwork/",
			"Generic cover \xc2\xb7 add yours in artwork/") : T("Jaquette g\xc3\xa9n\xc3\xa9rique", "Generic cover");
		ui_cover(x, y, w, h, big ? 14 : 10, e->cover_bg, e->cover_fg, e->mono, big ? 92 : 80, cap);
	} else {
		gfx_rrect(x, y, w, h, 10, C_PANEL);
		gfx_rrect_dashed(x + 1, y + 1, w - 2, h - 2, 10, 2, 7, HEX(0x34437E));
		ui_logo_icon(x + w / 2 - 24, y + h / 2 - 38, 41, HEX(0x5D6FAE), 0);
		gfx_text_center(FONT_MEDIUM, TS(15), x + w / 2, y + h / 2 + 14, C_MUTED, T("Aucune jaquette", "No cover"));
	}
}

static void draw_card(App *a, Game *g, float x, float y, int focused)
{
	const int pressed = ui_pressing(x, y, CARD_W, CARD_H);
	gfx_rrect(x, y, CARD_W, CARD_H, 14, pressed ? C_PANEL_HI : C_PANEL);
	if (focused) {
		gfx_rrect_outline(x - 4, y - 4, CARD_W + 8, CARD_H + 8, 17, 2, HEXA(0xFF8A00, 0x50));
		gfx_rrect_outline(x - 2, y - 2, CARD_W + 4, CARD_H + 4, 16, 3, C_ORANGE);
	}
	draw_cover(a, g, x + 10, y + 10, CARD_W - 20, 100, 0);
	if (fav_is(g->id))
		ui_icon_star(x + CARD_W - 26, y + 26, 10, C_YELLOW, 1);
	gfx_text(FONT_BOLD, gfx_fit_size(FONT_BOLD, TS(18), CARD_W - 22, g->title), x + 11, y + 116, C_TEXT, g->title);
	char hw[64];
	hw_line(a, g, hw, sizeof(hw));
	const char *badge = compat_label(g->status, a->french);
	const float bw = ui_badge_width(badge);
	gfx_text(FONT_MEDIUM, gfx_fit_size(FONT_MEDIUM, TS(14), CARD_W - 30 - bw, hw), x + 11, y + 146, C_TEXT2, hw);
	ui_badge(x + CARD_W - 10, y + 143, badge, compat_badge_style(g->status), 1);
}

void scr_library(App *a)
{
	const int cols = COLS;
	static float drag;
	/* ---- input ---- */
	if (a->lib_row_focus == 1) {
		if (a->keys & K_LEFT && a->lib_filter > 0) { a->lib_filter--; lib_rebuild_view(a); }
		if (a->keys & K_RIGHT && a->lib_filter < 3) { a->lib_filter++; lib_rebuild_view(a); }
		if (a->keys & (K_DOWN | K_OK) && a->view_n) a->lib_row_focus = 0;
	} else {
		if (a->keys & K_LEFT && a->lib_cursor > 0) a->lib_cursor--;
		if (a->keys & K_RIGHT && a->lib_cursor + 1 < a->view_n) a->lib_cursor++;
		if (a->keys & K_DOWN && a->lib_cursor + cols < a->view_n) a->lib_cursor += cols;
		else if (a->keys & K_DOWN && a->lib_cursor / cols < (a->view_n - 1) / cols) a->lib_cursor = a->view_n - 1;
		if (a->keys & K_UP) {
			if (a->lib_cursor >= cols) a->lib_cursor -= cols;
			else a->lib_row_focus = 1;
		}
		if (a->keys & K_OK && a->view_n) {
			a->sel = a->view[a->lib_cursor];
			a->game_focus = 0;
			app_push(a, SCR_GAME);
		}
		if (a->keys & K_SQUARE && a->view_n) {
			fav_toggle(a->lib.games[a->view[a->lib_cursor]].id);
			if (a->lib_filter == 1)
				lib_rebuild_view(a);
		}
	}
	if (a->keys & K_L && a->lib_filter > 0) { a->lib_filter--; lib_rebuild_view(a); }
	if (a->keys & K_R && a->lib_filter < 3) { a->lib_filter++; lib_rebuild_view(a); }
	if (a->keys & K_START) {
		browser_open(a, a->br_path);
		app_push(a, SCR_BROWSER);
		return;
	}
	if (a->keys & K_TRIANGLE) {
		if (plat_ime_begin(T("Rechercher un jeu", "Search a game"), a->search) == 0)
			a->ime_target = 1;
	}
	if (a->keys & K_BACK) {
		if (a->search[0]) {
			a->search[0] = 0;
			lib_rebuild_view(a);
		} else {
			app_pop(a);
			return;
		}
	}
	const int row = a->lib_cursor / cols, rows = (a->view_n + cols - 1) / cols;
	if (row < a->lib_scroll_row) a->lib_scroll_row = row;
	if (row > a->lib_scroll_row + 1) a->lib_scroll_row = row - 1;
	/* touch: drag the grid */
	if (ui_touch.dragging && ui_touch.sy > 126 && ui_touch.sy < 499) {
		drag += ui_touch.dy;
		while (drag < -ROW_DY / 2 && a->lib_scroll_row + 2 < rows) { a->lib_scroll_row++; drag += ROW_DY; }
		while (drag > ROW_DY / 2 && a->lib_scroll_row > 0) { a->lib_scroll_row--; drag -= ROW_DY; }
		if (a->lib_cursor / cols < a->lib_scroll_row) a->lib_cursor = a->lib_scroll_row * cols;
		if (a->lib_cursor / cols > a->lib_scroll_row + 1) a->lib_cursor = (a->lib_scroll_row + 1) * cols;
	} else {
		drag = 0;
	}

	/* ---- draw ---- */
	ui_background();
	ui_header(T("Biblioth\xc3\xa8que", "Library"), NULL);

	/* search box */
	gfx_rrect(692, 13, 240, 38, 19, HEX(0x0E1740));
	gfx_rrect_outline(692, 13, 240, 38, 19, 1.5f, C_PANEL_LINE);
	ui_icon_search(717, 32, 10, C_MUTED);
	if (ui_tap(692, 8, 240, 48))
		app_inject(a, K_TRIANGLE);
	if (a->search[0])
		gfx_text(FONT_MEDIUM, TS(16), 738, 21, C_TEXT, a->search);
	else
		gfx_text(FONT_MEDIUM, TS(16), 738, 21, C_MUTED, T("Rechercher un jeu", "Search a game"));

	/* filter chips */
	const char *names[4] = { T("Tous", "All"), T("Favoris", "Favorites"), T("Jouables", "Playable"), T("Non test\xc3\xa9s", "Untested") };
	float cx = 28;
	for (int i = 0; i < 4; i++) {
		char label[48];
		snprintf(label, sizeof(label), "%s \xc2\xb7 %d", names[i], filter_count(a, i));
		float w;
		ui_chip(cx, 83, 34, label, a->lib_filter == i, a->lib_row_focus == 1 && a->lib_filter == i, &w);
		if (ui_tap(cx, 77, w, 46) && a->lib_filter != i) {
			a->lib_filter = i;
			a->lib_cursor = 0;
			a->lib_scroll_row = 0;
			lib_rebuild_view(a);
		}
		cx += w + 11;
	}
	char found[160];
	const char *dir_short = strrchr(a->lib.dir, '/');
	snprintf(found, sizeof(found), "%s/ \xc2\xb7 %d %s", dir_short ? dir_short + 1 : a->lib.dir, a->lib.dumps,
		a->lib.dumps > 1 ? T("dumps d\xc3\xa9tect\xc3\xa9s", "dumps found") : T("dump d\xc3\xa9tect\xc3\xa9", "dump found"));
	gfx_text_right(FONT_MEDIUM, gfx_fit_size(FONT_MEDIUM, TS(16), 200, found), 932, 91, C_MUTED, found);

	gfx_clip(0, 126, SCREEN_W, 499 - 126);
	if (!a->view_n) {
		gfx_text_center(FONT_SEMIBOLD, TS(19), 480, 250, C_TEXT2, a->search[0] ? T("Aucun r\xc3\xa9sultat", "No match") : T("Aucun jeu dans ce filtre", "No game in this filter"));
		char hint[300];
		snprintf(hint, sizeof(hint), "%s", T("START : importer un dump dans ux0:data/vitaplugtv/roms/", "START: import a dump into ux0:data/vitaplugtv/roms/"));
		gfx_text_center(FONT_MONO, TS(14), 480, 284, C_MUTED, hint);
	}
	for (int i = 0; i < a->view_n; i++) {
		const int r = i / cols - a->lib_scroll_row;
		if (r < 0 || r > 1)
			continue;
		const float x = CARD_X0 + (i % cols) * CARD_DX;
		const float y = GRID_Y + r * ROW_DY;
		draw_card(a, &a->lib.games[a->view[i]], x, y, a->lib_row_focus == 0 && i == a->lib_cursor);
		if (ui_tap(x, y, CARD_W, CARD_H)) {   /* touch: open the game sheet */
			a->lib_cursor = i;
			a->lib_row_focus = 0;
			app_inject(a, K_OK);
		}
	}
	gfx_clip_off();
	if (rows > 2) {   /* scroll bar */
		const float h = 2 * ROW_DY - 14, th = h * 2 / rows;
		gfx_rrect(948, GRID_Y, 4, h, 2, C_PANEL);
		gfx_rrect(948, GRID_Y + (h - th) * a->lib_scroll_row / (rows - 2), 4, th, 2, C_MUTED);
	}

	const Hint hints[] = {
		{ GLYPH_CROSS, T("Fiche du jeu", "Game sheet") }, { GLYPH_SQUARE, T("Favori", "Favorite") },
		{ GLYPH_TRIANGLE, T("Rechercher", "Search") }, { GLYPH_START, T("Importer", "Import") }, { GLYPH_CIRCLE, T("Retour", "Back") }
	};
	ui_footer(hints, 5);
}

/* -------------------------------------------------------------- game sheet --- */

static void info_row(const App *a, float y, const char *label, const char *value, FontId vf, const char *note, uint32_t note_c)
{
	(void)a;
	gfx_text(FONT_MEDIUM, TS(16), 330, y, C_MUTED, label);
	const int vs = gfx_fit_size(vf, TS(vf == FONT_MONO ? 15 : 16), 430, value);
	const int w = gfx_text(vf, vs, 491, y + (vf == FONT_MONO ? 1 : 0), C_TEXT, value);
	if (note)
		gfx_text(FONT_MEDIUM, gfx_fit_size(FONT_MEDIUM, TS(14), 410 - w, note), 491 + w + 10, y + 2, note_c, note);
}

void scr_game(App *a)
{
	Game *g = &a->lib.games[a->sel];
	/* buttons: launch/resume, [restart], settings, favorite */
	const int resume = play_has_state(a, a->sel, 0);
	enum { B_PLAY, B_RESTART, B_SETTINGS, B_FAV };
	int order[4], nb = 0;
	order[nb++] = B_PLAY;
	if (resume) order[nb++] = B_RESTART;
	order[nb++] = B_SETTINGS;
	order[nb++] = B_FAV;
	if (a->game_focus >= nb) a->game_focus = 0;
	if (a->keys & K_LEFT && a->game_focus > 0) a->game_focus--;
	if (a->keys & K_RIGHT && a->game_focus < nb - 1) a->game_focus++;
	const int btn = order[a->game_focus];
	if (a->keys & K_SQUARE) fav_toggle(g->id);
	if (a->keys & K_L) a->game_tab = (a->game_tab + 2) % 3;
	if (a->keys & K_R) a->game_tab = (a->game_tab + 1) % 3;
	if (a->keys & K_TRIANGLE || (a->keys & K_OK && btn == B_SETTINGS)) {
		game_cfg_load(g->id, &a->gcfg);
		a->gset_focus = 0;
		a->gset_panel = 0;
		a->gset_map_focus = 0;
		a->gset_from_pause = 0;
		app_push(a, SCR_GAME_SETTINGS);
		return;
	}
	if (a->keys & K_OK) {
		if (btn == B_PLAY)
			play_start(a, a->sel, resume);
		else if (btn == B_RESTART)
			play_start(a, a->sel, 0);
		else if (btn == B_FAV)
			fav_toggle(g->id);
		if (a->screen != SCR_GAME)
			return;
	}
	if (a->keys & K_BACK) {
		if (a->lib_filter == 1)
			lib_rebuild_view(a);
		app_pop(a);
		return;
	}

	GameMeta *meta = meta_get(g->id, &g->meta);
	ui_background();
	GfxImage *bg = meta_image(g->id, meta, META_BACKGROUND);
	if (bg) {   /* dimmed backdrop from the info pack */
		gfx_image_draw(bg, 0, 0, SCREEN_W, SCREEN_H, HEXA(0xFFFFFF, 0x38));
		gfx_rect(0, 0, SCREEN_W, SCREEN_H, HEXA(0x0B1230, 0x90));
	}
	ui_header(T("Biblioth\xc3\xa8que", "Library"), T("Fiche jeu", "Game sheet"));
	draw_cover(a, g, 28, 89, 250, 330, 1);

	const char *title = meta->title[0] ? meta->title : g->title;
	const int ts = gfx_fit_size(FONT_BOLD, 32, 470, title);
	const int tw = gfx_text(FONT_BOLD, ts, 310, 84, C_TEXT, title);
	ui_badge(310 + tw + 14, 95, compat_label(g->status, a->french), compat_badge_style(g->status), 0);
	const GameDbEntry *e = entry_of(g);

	/* tabs */
	const char *tabs[3] = { T("Fiche technique", "Specs"), T("Pr\xc3\xa9sentation", "Overview"), "Images" };
	float cx = 310;
	for (int i = 0; i < 3; i++) {
		float w;
		ui_chip(cx, 126, 30, tabs[i], a->game_tab == i, 0, &w);
		if (ui_tap(cx, 118, w, 46))
			a->game_tab = i;
		cx += w + 8;
	}
	gfx_text(FONT_MEDIUM, TS(14), cx + 6, 133, C_MUTED, "L / R");

	gfx_rrect(310, 165, 622, 164, 14, C_PANEL);
	gfx_rrect_outline(310, 165, 622, 164, 14, 1.5f, C_PANEL_LINE);
	const char *mid = game_machine(g, game_cfg_machine(g));
	VptvMachineDesc dd;
	const VptvMachineDesc *d = mid[0] && vptv_machine_describe(mid, &dd) == 0 ? &dd : NULL;

	if (a->game_tab == 0) {
		char hw[96], size[64], crc[32], prof[96], note[96];
		if (g->db && g->status == COMPAT_UNSUPPORTED)
			snprintf(hw, sizeof(hw), "%s \xc2\xb7 %s", g->db->hardware, T("pas encore \xc3\xa9mul\xc3\xa9", "not emulated yet"));
		else if (g->db)
			snprintf(hw, sizeof(hw), "%s", g->db->hardware);
		else if (g->named)
			snprintf(hw, sizeof(hw), "%s", T("Mat\xc3\xa9riel inconnu (CRC diff\xc3\xa9rent)", "Unknown hardware (CRC differs)"));
		else
			snprintf(hw, sizeof(hw), "%s", d ? d->soc : T("\xc3\x80 choisir dans les param\xc3\xa8tres du jeu", "To pick in the game settings"));
		info_row(a, 178, T("Mat\xc3\xa9riel requis", "Hardware"), hw, FONT_MEDIUM, NULL, 0);
		info_row(a, 206, T("Chemin du dump", "Dump path"), g->path, FONT_MONO, NULL, 0);
		snprintf(size, sizeof(size), "%u %s (%.1f %s)", (unsigned)g->size, T("octets", "bytes"), g->size / 1048576.0, T("Mio", "MiB"));
		info_row(a, 234, T("Taille", "Size"), size, FONT_MEDIUM, NULL, 0);
		snprintf(crc, sizeof(crc), "%08x", (unsigned)g->crc);
		if (g->builtin)
			info_row(a, 262, "CRC32", crc, FONT_MONO, T("programme de test VitaPlugTV", "VitaPlugTV test program"), C_MUTED);
		else if (g->db) {
			snprintf(note, sizeof(note), "%s %s", !strncmp(g->db->machine, "gkr:", 4) ? T("conforme au driver", "matches the driver") : T("conforme \xc3\xa0 MAME", "matches MAME"), g->db->set);
			info_row(a, 262, "CRC32", crc, FONT_MONO, note, C_GREEN);
		} else if (g->named) {
			snprintf(note, sizeof(note), "%s %08x (MAME %s)", T("attendu", "expected"), (unsigned)g->named->crc, g->named->set);
			info_row(a, 262, "CRC32", crc, FONT_MONO, note, C_ORANGE);
		} else
			info_row(a, 262, "CRC32", crc, FONT_MONO, T("r\xc3\xa9" "f\xc3\xa9rence attendue absente du manifeste", "no reference in the manifest"), C_ORANGE);
		if (d)
			snprintf(prof, sizeof(prof), "%s \xc2\xb7 %s", d->short_name, !g->db ? T("param\xc3\xa8tres du jeu", "game settings")
				: !strncmp(g->db->machine, "gkr:", 4) ? T("driver install\xc3\xa9", "installed driver") : T("manifeste du jeu", "game manifest"));
		else
			snprintf(prof, sizeof(prof), "%s", T("aucun (\xe2\x96\xb3 Param\xc3\xa8tres du jeu)", "none (\xe2\x96\xb3 Game settings)"));
		info_row(a, 290, T("Profil machine", "Machine profile"), prof, FONT_MEDIUM, NULL, 0);
	} else if (a->game_tab == 1) {
		/* who, when, what: the info pack, else the facts of the driver */
		char who[300];
		const char *pub = meta->publisher[0] ? meta->publisher : (e ? e->maker : "");
		snprintf(who, sizeof(who), "%s%s%s%s%s%s%s",
			pub, meta->developer[0] ? " \xc2\xb7 " : "", meta->developer,
			(meta->year[0] || (e && e->year)) ? " \xc2\xb7 " : "", meta->year[0] ? meta->year : (e ? e->year : ""),
			meta->genre[0] ? " \xc2\xb7 " : "", meta->genre);
		gfx_text(FONT_SEMIBOLD, gfx_fit_size(FONT_SEMIBOLD, TS(16), 590, who), 328, 176, C_TEXT, who[0] ? who : T("Dump non r\xc3\xa9" "f\xc3\xa9renc\xc3\xa9", "Unlisted dump"));
		const char *desc = (a->french && meta->description_fr[0]) ? meta->description_fr : meta->description[0] ? meta->description : meta->series;
		if (desc[0]) {
			gfx_clip(318, 200, 606, meta->credits[0] ? 88 : 124);
			gfx_text_wrap(FONT_MEDIUM, TS(15), 328, 202, 586, 20, C_TEXT2, desc, 1);
			gfx_clip_off();
		}
		else
			gfx_text_wrap(FONT_MEDIUM, TS(15), 328, 202, 586, 20, C_MUTED,
				T("Aucun pack d'infos. Cr\xc3\xa9" "ez-le avec tools/metadata/vptv_meta.py puis importez le dossier (START dans l'explorateur). Les captures se font en jouant.",
				  "No info pack. Build one with tools/metadata/vptv_meta.py and import the folder (START in the explorer). Captures are taken while playing."), 1);
		if (meta->credits[0])
			gfx_text_wrap(FONT_MEDIUM, 12, 328, 290, 586, 15, C_DIM, meta->credits, 1);
	} else {
		static const int which[3] = { META_TITLE, META_SHOT, META_HARDWARE };
		const char *caps[3] = { T("\xc3\x89" "cran titre", "Title screen"), T("En jeu", "In game"),
			meta->hardware_caption[0] ? meta->hardware_caption : T("Mat\xc3\xa9riel", "Hardware") };
		int shown = 0;
		for (int i = 0; i < 3; i++) {
			GfxImage *img = meta_image(g->id, meta, which[i]);
			const float x = 324 + i * 202, y = 175;
			gfx_rrect(x, y, 190, 122, 8, C_BG_DEEP);
			if (img) {
				draw_image_fit(img, x, y, 190, 122, HEX(0xFFFFFF));
				shown++;
			} else {
				gfx_text_center(FONT_MEDIUM, TS(13), x + 95, y + 52, C_DIM, T("aucune image", "no picture"));
			}
			gfx_text_center(FONT_MEDIUM, gfx_fit_size(FONT_MEDIUM, TS(13), 186, caps[i]), x + 95, y + 128, C_TEXT2, caps[i]);
		}
		(void)shown;
	}

	float bx = 310;
	int k = 0;   /* index in order[] of the button being drawn (touch: focus it and confirm) */
	const float pw = resume ? 172 : 152;
	ui_button(bx, 347, pw, 52, resume ? T("Reprendre", "Resume") : T("Lancer", "Launch"), 1, btn == B_PLAY, 1);
	if (ui_tap(bx - 6, 341, pw + 12, 64)) { a->game_focus = k; app_inject(a, K_OK); }
	k++;
	bx += pw + 14;
	if (resume) {
		ui_button(bx, 347, 160, 52, T("Recommencer", "Restart"), 0, btn == B_RESTART, 0);
		if (ui_tap(bx - 6, 341, 172, 64)) { a->game_focus = k; app_inject(a, K_OK); }
		k++;
		bx += 174;
	}
	ui_button(bx, 347, 189, 52, T("Param\xc3\xa8tres du jeu", "Game settings"), 0, btn == B_SETTINGS, 0);
	if (ui_tap(bx - 6, 341, 201, 64)) { a->game_focus = k; app_inject(a, K_OK); }
	k++;
	bx += 203;
	const float sx = bx, sy = 347;
	if (ui_tap(sx - 6, sy - 6, 64, 64)) { a->game_focus = k; app_inject(a, K_OK); }
	gfx_rrect(sx, sy, 52, 52, 26, C_PANEL_HI);
	gfx_rrect_outline(sx, sy, 52, 52, 26, 1.5f, btn == B_FAV ? C_ORANGE : C_PANEL_LINE);
	if (btn == B_FAV)
		gfx_rrect_outline(sx - 5, sy - 5, 62, 62, 31, 2.5f, C_ORANGE);
	ui_icon_star(sx + 26, sy + 26, 12, fav_is(g->id) ? C_YELLOW : C_MUTED, fav_is(g->id));
	if (resume)
		gfx_text(FONT_MEDIUM, TS(15), 310, 414, C_TEXT2, T("Partie suspendue : \xc2\xab Reprendre \xc2\xbb continue l\xc3\xa0 o\xc3\xb9 vous l'avez laiss\xc3\xa9" "e.",
			"Game suspended: \"Resume\" continues where you left it."));

	const Hint hints[] = {
		{ GLYPH_R, T("Onglets", "Tabs") },
		{ GLYPH_CROSS, resume ? T("Reprendre", "Resume") : T("Lancer", "Launch") }, { GLYPH_TRIANGLE, T("Param\xc3\xa8tres du jeu", "Game settings") },
		{ GLYPH_CIRCLE, T("Retour", "Back") }
	};
	ui_footer(hints, 4);
}
