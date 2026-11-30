/*  VitaPlugTV frontend: file explorer to import dumps and drivers.
 *  Dumps (.bin / .zip) are copied into the app's own folder ux0:data/vitaplugtv/roms/,
 *  drivers (.ini) into ux0:data/vitaplugtv/drivers/. The library only lists and launches
 *  what is in the app's folder. GPL-3.0-or-later.
 */
#include "app.h"
#include "drivers.h"
#include "gamemeta.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const char *const s_devices[] = { "ux0:", "uma0:", "ur0:", "imc0:", "xmc0:", "grw0:" };
#define N_DEVICES 6
#define ROWS 8

enum { KIND_DIR, KIND_ROM, KIND_DRIVER, KIND_OTHER };

static int kind_of(const char *name, int is_dir)
{
	if (is_dir)
		return KIND_DIR;
	const size_t n = strlen(name);
	if ((n > 4 && !strcasecmp(name + n - 4, ".zip")) || dump_name(name))
		return KIND_ROM;
	if (n > 4 && !strcasecmp(name + n - 4, ".ini"))
		return KIND_DRIVER;
	return KIND_OTHER;
}

static int list_cb(void *user, const char *name, int is_dir)
{
	App *a = (App *)user;
	if (a->br_count >= 256)
		return 1;
	if (!a->br_show_all && kind_of(name, is_dir) == KIND_OTHER)
		return 0;
	snprintf(a->br_names[a->br_count], sizeof(a->br_names[0]), "%s", name);
	a->br_isdir[a->br_count] = (uint8_t)is_dir;
	a->br_count++;
	return 0;
}

static void sort_entries(App *a)
{
	/* folders first, then files, case-insensitive (insertion sort: <= 256 entries) */
	for (int i = 1; i < a->br_count; i++) {
		char name[96];
		const uint8_t d = a->br_isdir[i];
		memcpy(name, a->br_names[i], sizeof(name));
		int j = i - 1;
		while (j >= 0 && (a->br_isdir[j] < d || (a->br_isdir[j] == d && strcasecmp(a->br_names[j], name) > 0))) {
			memcpy(a->br_names[j + 1], a->br_names[j], sizeof(name));
			a->br_isdir[j + 1] = a->br_isdir[j];
			j--;
		}
		memcpy(a->br_names[j + 1], name, sizeof(name));
		a->br_isdir[j + 1] = d;
	}
}

void browser_open(App *a, const char *path)
{
	snprintf(a->br_path, sizeof(a->br_path), "%s", path ? path : "");
	a->br_count = 0;
	a->br_cursor = 0;
	a->br_scroll = 0;
	if (!a->br_path[0]) {
		for (int i = 0; i < N_DEVICES; i++)
			if (plat_list_dir(s_devices[i], NULL, NULL) >= 0) {
				snprintf(a->br_names[a->br_count], sizeof(a->br_names[0]), "%s", s_devices[i]);
				a->br_isdir[a->br_count++] = 1;
			}
		return;
	}
	if (plat_list_dir(a->br_path, list_cb, a) < 0)
		app_toast(a, 1, "%s", T("Dossier illisible", "Folder not readable"));
	sort_entries(a);
}

static void parent(App *a)
{
	char *slash = strrchr(a->br_path, '/');
	char p[256];
	if (slash) {
		snprintf(p, sizeof(p), "%.*s", (int)(slash - a->br_path), a->br_path);   /* "ux0:data" -> "ux0:" */
	} else {
		p[0] = 0;                      /* "ux0:" -> devices */
	}
	char from[96];
	snprintf(from, sizeof(from), "%s", slash ? slash + 1 : a->br_path);
	browser_open(a, p);
	for (int i = 0; i < a->br_count; i++)
		if (!strcmp(a->br_names[i], from))
			a->br_cursor = i;
}

void app_rescan(App *a)
{
	lib_scan(&a->lib, DIR_ROMS);
	lib_rebuild_view(a);
}

static void join(const App *a, const char *name, char *out, size_t n)
{
	const size_t l = strlen(a->br_path);
	snprintf(out, n, "%s%s%s", a->br_path, (l && a->br_path[l - 1] == ':') ? "" : "/", name);
}

static int copy_file(const char *src, const char *dst)
{
	if (!strcmp(src, dst))
		return 0;   /* already in place */
	FILE *in = fopen(src, "rb");
	if (!in)
		return -1;
	remove(dst);
	FILE *out = fopen(dst, "wb");
	if (!out) {
		fclose(in);
		return -1;
	}
	static uint8_t buf[64 * 1024];
	size_t k;
	int r = 0;
	while ((k = fread(buf, 1, sizeof(buf), in)) > 0)
		if (fwrite(buf, 1, k, out) != k) { r = -1; break; }
	fclose(in);
	fclose(out);
	if (r)
		remove(dst);
	return r;
}

static void do_import(App *a, const char *src)
{
	const char *name = strrchr(src, '/');
	name = name ? name + 1 : strchr(src, ':') + 1;
	char dst[384];
	if (kind_of(name, 0) == KIND_DRIVER) {
		char err[80];
		const int sets = driver_file_check(src, err, sizeof(err));
		if (sets <= 0) {
			app_toast(a, 1, "%s %s (%s)", T("Driver invalide :", "Invalid driver:"), name, err);
			plat_log(LOG_ERROR, "driver %s rejected: %s", src, err);
			return;
		}
		snprintf(dst, sizeof(dst), "%s/%s", DIR_DRIVERS, name);
		if (copy_file(src, dst) != 0) {
			app_toast(a, 1, "%s", T("Copie impossible dans drivers/", "Cannot copy into drivers/"));
			return;
		}
		drivers_reload_next_scan();
		app_rescan(a);
		plat_log(LOG_INFO, "driver installed: %s (%d sets)", dst, sets);
		app_toast(a, 0, "%s %s \xc2\xb7 %d %s", T("Driver install\xc3\xa9 :", "Driver installed:"), name, sets, T("jeux", "games"));
		return;
	}
	/* dump: size check, then copy into the app's ROM folder */
	const long size = plat_file_size(src);
	if (size <= 0 || size > 64L * 1024 * 1024) {
		app_toast(a, 1, "%s", T("Fichier vide ou trop gros", "Empty or too large file"));
		return;
	}
	snprintf(dst, sizeof(dst), "%s/%s", DIR_ROMS, name);
	if (copy_file(src, dst) != 0) {
		app_toast(a, 1, "%s", T("Copie impossible dans roms/", "Cannot copy into roms/"));
		plat_log(LOG_ERROR, "import %s -> %s failed", src, dst);
		return;
	}
	app_rescan(a);
	int idx = -1;
	for (int i = 0; i < a->lib.count; i++)
		if (!strcmp(a->lib.games[i].path, dst))
			idx = i;
	if (idx < 0) {
		remove(dst);
		app_toast(a, 1, "%s %s", name, T("n'est pas un dump utilisable (128 Kio \xc3\xa0 8 Mio)", "is not a usable dump (128 KiB to 8 MiB)"));
		app_rescan(a);
		return;
	}
	const Game *g = &a->lib.games[idx];
	plat_log(LOG_INFO, "imported %s -> %s crc %08x: %s", src, dst, (unsigned)g->crc, compat_label(g->status, 0));
	app_toast(a, g->db ? 0 : 1, "%s %s \xc2\xb7 %s", T("Import\xc3\xa9 :", "Imported:"), g->title, compat_label(g->status, a->french));
	/* show its game sheet, back goes to the library */
	a->screen = SCR_LIBRARY;
	a->lib_filter = 0;
	a->search[0] = 0;
	lib_rebuild_view(a);
	for (int i = 0; i < a->view_n; i++)
		if (a->view[i] == idx)
			a->lib_cursor = i;
	a->sel = idx;
	a->game_focus = 0;
	app_push(a, SCR_GAME);
}

static int copy_cb(void *user, const char *name, int is_dir)
{
	const char **dirs = (const char **)user;   /* [0] source dir, [1] destination dir, [2] result */
	if (is_dir)
		return 0;
	char s[400], d[400];
	snprintf(s, sizeof(s), "%s/%s", dirs[0], name);
	snprintf(d, sizeof(d), "%s/%s", dirs[1], name);
	if (copy_file(s, d) != 0)
		dirs[2] = "fail";
	return 0;
}

/* a folder made by tools/metadata/vptv_meta.py: <set>/info.ini + images -> artwork/<set>/ */
static void import_pack(App *a, const char *src, const char *name)
{
	char ini[400], dst[300];
	snprintf(ini, sizeof(ini), "%s/info.ini", src);
	if (!plat_file_exists(ini)) {
		app_toast(a, 1, "%s", T("Pas un pack d'infos (info.ini absent)", "Not an info pack (no info.ini)"));
		return;
	}
	snprintf(dst, sizeof(dst), "%s/%s", DIR_ARTWORK, name);
	plat_mkdir(DIR_ARTWORK);
	plat_mkdir(dst);
	const char *dirs[3] = { src, dst, NULL };
	plat_list_dir(src, copy_cb, (void *)dirs);
	for (int i = 0; i < a->lib.count; i++)
		if (!strcmp(a->lib.games[i].id, name))
			meta_free(&a->lib.games[i].meta);
	plat_log(LOG_INFO, "info pack %s -> %s%s", src, dst, dirs[2] ? " (some files failed)" : "");
	app_toast(a, dirs[2] != NULL, "%s %s", T("Pack d'infos install\xc3\xa9 :", "Info pack installed:"), name);
}

void scr_browser(App *a)
{
	if (a->br_pending[0]) {   /* "Importing..." was drawn last frame */
		char src[384];
		snprintf(src, sizeof(src), "%s", a->br_pending);
		a->br_pending[0] = 0;
		do_import(a, src);
		if (a->screen != SCR_BROWSER)
			return;
	}
	if (a->keys & K_UP && a->br_cursor > 0) a->br_cursor--;
	if (a->keys & K_DOWN && a->br_cursor + 1 < a->br_count) a->br_cursor++;
	if (a->keys & K_L) a->br_cursor = a->br_cursor > ROWS ? a->br_cursor - ROWS : 0;
	if (a->keys & K_R) a->br_cursor = a->br_cursor + ROWS < a->br_count ? a->br_cursor + ROWS : (a->br_count ? a->br_count - 1 : 0);
	if (a->keys & K_TRIANGLE) {
		a->br_show_all ^= 1;
		char keep[256];
		snprintf(keep, sizeof(keep), "%s", a->br_path);
		browser_open(a, keep);
	}
	if (a->keys & K_SQUARE)
		browser_open(a, DIR_ROMS);
	if (a->keys & K_START && a->br_count && a->br_isdir[a->br_cursor] && a->br_path[0]) {
		char path[384];
		join(a, a->br_names[a->br_cursor], path, sizeof(path));
		import_pack(a, path, a->br_names[a->br_cursor]);
	}
	if (a->keys & K_OK && a->br_count) {
		const char *name = a->br_names[a->br_cursor];
		char path[384];
		if (!a->br_path[0])
			snprintf(path, sizeof(path), "%s", name);
		else
			join(a, name, path, sizeof(path));
		if (a->br_isdir[a->br_cursor]) {
			browser_open(a, path);
		} else if (kind_of(name, 0) == KIND_OTHER) {
			app_toast(a, 1, "%s", T("Seuls les dumps (.bin, .zip, .u1...) et les drivers (.ini) s'importent", "Only dumps (.bin, .zip, .u1...) and drivers (.ini) can be imported"));
		} else {
			snprintf(a->br_pending, sizeof(a->br_pending), "%s", path);
		}
	}
	if (a->keys & K_BACK) {
		if (!a->br_path[0]) {
			app_pop(a);
			return;
		}
		parent(a);
	}
	if (a->br_cursor < a->br_scroll) a->br_scroll = a->br_cursor;
	if (a->br_cursor >= a->br_scroll + ROWS) a->br_scroll = a->br_cursor - ROWS + 1;
	/* touch: drag the list */
	static float drag;
	if (ui_touch.dragging && ui_touch.sy > 110 && ui_touch.sy < 499) {
		drag += ui_touch.dy;
		while (drag < -46 && a->br_scroll + ROWS < a->br_count) { a->br_scroll++; drag += 46; }
		while (drag > 46 && a->br_scroll > 0) { a->br_scroll--; drag -= 46; }
		if (a->br_cursor < a->br_scroll) a->br_cursor = a->br_scroll;
		if (a->br_cursor >= a->br_scroll + ROWS) a->br_cursor = a->br_scroll + ROWS - 1;
	} else {
		drag = 0;
	}

	ui_background();
	ui_header(T("Importer", "Import"), NULL);
	ui_icon_folder(28, 78, 24, C_ORANGE);
	const char *shown = a->br_path[0] ? a->br_path : T("Stockage", "Storage");
	gfx_text(FONT_MONO, gfx_fit_size(FONT_MONO, TS(16), 560, shown), 62, 80, C_TEXT, shown);
	gfx_text_right(FONT_MEDIUM, TS(14), 932, 82, C_MUTED, T("copie vers ux0:data/vitaplugtv/roms/", "copied to ux0:data/vitaplugtv/roms/"));

	if (!a->br_count)
		gfx_text_center(FONT_SEMIBOLD, TS(18), 480, 250, C_TEXT2,
			a->br_show_all ? T("Dossier vide", "Empty folder") : T("Aucun dossier ni fichier compatible (\xe2\x96\xb3 : tout afficher)", "No folder or compatible file (\xe2\x96\xb3: show all)"));
	for (int r = 0; r < ROWS; r++) {
		const int i = a->br_scroll + r;
		if (i >= a->br_count)
			break;
		const float y = 116 + r * 46;
		/* touch: a folder opens at once, a file is selected then imported on a second tap */
		if (!a->br_pending[0] && ui_tap(28, y - 3, 904, 46)) {
			if (i == a->br_cursor || a->br_isdir[i])
				app_inject(a, K_OK);
			a->br_cursor = i;
		}
		const int f = i == a->br_cursor;
		if (f) {
			gfx_rrect(26, y - 2, 908, 44, 11, C_BLUE_LIGHT);
			gfx_rrect(28, y, 904, 40, 10, C_BLUE);
		} else {
			gfx_rrect(28, y, 904, 40, 10, C_ROW);
		}
		const char *name = a->br_names[i];
		const int k = kind_of(name, a->br_isdir[i]);
		if (k == KIND_DIR)
			ui_icon_folder(44, y + 8, 24, f ? C_TEXT : C_ORANGE);
		else
			ui_badge(38, y + 9, k == KIND_ROM ? "ROM" : k == KIND_DRIVER ? "DRV" : "\xc2\xb7\xc2\xb7\xc2\xb7", k == KIND_ROM ? 0 : k == KIND_DRIVER ? 3 : 2, 0);
		gfx_text(FONT_SEMIBOLD, gfx_fit_size(FONT_SEMIBOLD, TS(18), 650, name), 96, y + 8, k == KIND_OTHER ? C_MUTED : C_TEXT, name);
		if (!a->br_isdir[i] && a->br_path[0]) {
			char path[384], sz[32];
			join(a, name, path, sizeof(path));
			const long s = plat_file_size(path);
			if (s >= 1048576) snprintf(sz, sizeof(sz), "%.1f Mio", s / 1048576.0);
			else snprintf(sz, sizeof(sz), "%ld Kio", s / 1024);
			gfx_text_right(FONT_MEDIUM, TS(15), 914, y + 10, f ? C_TEXT : C_MUTED, sz);
		}
	}
	if (a->br_count > ROWS) {
		const float h = 46.0f * ROWS - 6, th = h * ROWS / a->br_count;
		gfx_rrect(940, 116, 4, h, 2, C_PANEL);
		gfx_rrect(940, 116 + (h - th) * a->br_scroll / (a->br_count - ROWS), 4, th, 2, C_MUTED);
	}

	if (a->br_pending[0]) {
		gfx_rect(0, 0, SCREEN_W, SCREEN_H, HEXA(0x000000, 0x90));
		gfx_rrect(330, 222, 300, 100, 16, C_PANEL);
		gfx_rrect_outline(330, 222, 300, 100, 16, 1.5f, C_ORANGE);
		ui_spinner(372, 272, 14, C_ORANGE, a->frame);
		gfx_text(FONT_BOLD, TS(19), 402, 259, C_TEXT, T("Importation\xe2\x80\xa6", "Importing\xe2\x80\xa6"));
	}

	const int cur_dir = a->br_count && a->br_isdir[a->br_cursor];
	const Hint hints[] = {
		{ GLYPH_CROSS, cur_dir ? T("Ouvrir", "Open") : T("Importer", "Import") },
		{ GLYPH_START, T("Pack d'infos", "Info pack") },
		{ GLYPH_SQUARE, T("Dossier roms/", "roms/ folder") },
		{ GLYPH_TRIANGLE, a->br_show_all ? T("Fichiers compatibles", "Compatible files") : T("Tous les fichiers", "All files") },
		{ GLYPH_CIRCLE, a->br_path[0] ? T("Dossier parent", "Parent folder") : T("Retour", "Back") }
	};
	ui_footer(hints, 5);
}
