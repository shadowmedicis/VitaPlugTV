/*  VitaPlugTV frontend: settings files. GPL-3.0-or-later. */
#include "../platform/platform.h"
#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void cfg_defaults(GlobalCfg *g)
{
	memset(g, 0, sizeof(*g));
	g->lang = LANG_AUTO;
	g->ratio = RATIO_43;
	g->filter = FILTER_NONE;
	g->volume = 80;
	g->log_level = 1;
	g->text_size = 1;
	g->frameskip = FSKIP_AUTO;
	g->update_auto = 1;
}

static int parse_kv(char *line, char **k, char **v)
{
	char *eq = strchr(line, '=');
	if (!eq || line[0] == '#')
		return 0;
	*eq = 0;
	*k = line;
	*v = eq + 1;
	char *e = *v + strlen(*v);
	while (e > *v && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' '))
		*--e = 0;
	return 1;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void cfg_load(GlobalCfg *g)
{
	cfg_defaults(g);
	FILE *f = fopen(DIR_CONFIG "/global.cfg", "r");
	if (!f)
		return;
	char line[256];
	int version = 1;
	while (fgets(line, sizeof(line), f)) {
		char *k, *v;
		if (!parse_kv(line, &k, &v))
			continue;
		const int n = atoi(v);
		if (!strcmp(k, "version")) version = n;
		else if (!strcmp(k, "language")) g->lang = clampi(n, 0, 2);
		else if (!strcmp(k, "ratio")) g->ratio = clampi(n, 0, RATIO_COUNT - 1);
		else if (!strcmp(k, "filter")) g->filter = clampi(n, 0, FILTER_COUNT - 1);
		else if (!strcmp(k, "volume")) g->volume = clampi(n, 0, 100);
		else if (!strcmp(k, "mapping")) g->mapping = clampi(n, 0, 1);
		else if (!strcmp(k, "logs")) g->log_level = clampi(n, 0, 2);
		else if (!strcmp(k, "text_size")) g->text_size = clampi(n, 0, 1);
		else if (!strcmp(k, "frameskip")) g->frameskip = clampi(n, 0, FSKIP_COUNT - 1);
		else if (!strcmp(k, "overlay")) g->overlay = clampi(n, 0, 1);
		else if (!strcmp(k, "last_game")) snprintf(g->last_game, sizeof(g->last_game), "%s", v);
		else if (!strcmp(k, "update_auto")) g->update_auto = clampi(n, 0, 1);
		else if (!strcmp(k, "update_skip")) snprintf(g->update_skip, sizeof(g->update_skip), "%s", v);
	}
	fclose(f);
	if (version < 2) {
		/* 0.2: automatic frame skip by default (0.1 saved "none" as its default) */
		if (g->frameskip == FSKIP_NONE)
			g->frameskip = FSKIP_AUTO;
	}
}

void cfg_save(const GlobalCfg *g)
{
	remove(DIR_CONFIG "/global.cfg");   /* Vita3K does not truncate on rewrite */
	FILE *f = fopen(DIR_CONFIG "/global.cfg", "w");
	if (!f) {
		plat_log(LOG_ERROR, "cannot write %s/global.cfg", DIR_CONFIG);
		return;
	}
	fprintf(f, "# VitaPlugTV global settings\nversion=2\nlanguage=%d\nratio=%d\nfilter=%d\nvolume=%d\nmapping=%d\nlogs=%d\n"
		"text_size=%d\nframeskip=%d\noverlay=%d\nlast_game=%s\nupdate_auto=%d\nupdate_skip=%s\n",
		g->lang, g->ratio, g->filter, g->volume, g->mapping, g->log_level, g->text_size, g->frameskip,
		g->overlay, g->last_game, g->update_auto, g->update_skip);
	fclose(f);
}

void game_cfg_defaults(GameCfg *c)
{
	memset(c, 0, sizeof(*c));
	c->ratio = c->filter = c->frameskip = c->pause_combo = c->cpu = -1;
	c->stick = 1;
	for (int i = 0; i < VB_COUNT; i++)
		c->map[i] = -1;
}

int game_cfg_is_default(const GameCfg *c)
{
	GameCfg d;
	game_cfg_defaults(&d);
	strcpy(d.machine, c->machine);
	return !memcmp(&d, c, sizeof(d));
}

void game_cfg_path(const char *id, char *out, int size)
{
	snprintf(out, (size_t)size, "%s/%s.cfg", DIR_CONFIG, id);
}

static const char *const s_vb_keys[VB_COUNT] = { "map_cross", "map_circle", "map_square", "map_triangle", "map_l", "map_r", "map_start", "map_select" };

void game_cfg_load(const char *id, GameCfg *c)
{
	game_cfg_defaults(c);
	char path[256];
	game_cfg_path(id, path, sizeof(path));
	FILE *f = fopen(path, "r");
	if (!f)
		return;
	char line[256];
	while (fgets(line, sizeof(line), f)) {
		char *k, *v;
		if (!parse_kv(line, &k, &v))
			continue;
		const int n = atoi(v);
		if (!strcmp(k, "ratio")) c->ratio = clampi(n, -1, RATIO_COUNT - 1);
		else if (!strcmp(k, "filter")) c->filter = clampi(n, -1, FILTER_COUNT - 1);
		else if (!strcmp(k, "frameskip")) c->frameskip = clampi(n, -1, FSKIP_COUNT - 1);
		else if (!strcmp(k, "pause_combo")) c->pause_combo = clampi(n, -1, COMBO_COUNT - 1);
		else if (!strcmp(k, "cpu")) c->cpu = clampi(n, -1, CPU_COUNT - 1);
		else if (!strcmp(k, "stick")) c->stick = clampi(n, 0, 1);
		else if (!strcmp(k, "machine")) snprintf(c->machine, sizeof(c->machine), "%s", v);
		else
			for (int i = 0; i < VB_COUNT; i++)
				if (!strcmp(k, s_vb_keys[i]))
					c->map[i] = clampi(n, -1, MAP_COUNT - 1);
	}
	fclose(f);
}

void game_cfg_save(const char *id, const GameCfg *c)
{
	char path[256];
	game_cfg_path(id, path, sizeof(path));
	remove(path);
	FILE *f = fopen(path, "w");
	if (!f) {
		plat_log(LOG_ERROR, "cannot write %s", path);
		return;
	}
	fprintf(f, "# VitaPlugTV per-game settings (-1 = global value)\nratio=%d\nfilter=%d\nframeskip=%d\npause_combo=%d\ncpu=%d\nstick=%d\nmachine=%s\n",
		c->ratio, c->filter, c->frameskip, c->pause_combo, c->cpu, c->stick, c->machine);
	for (int i = 0; i < VB_COUNT; i++)
		fprintf(f, "%s=%d\n", s_vb_keys[i], c->map[i]);
	fclose(f);
}

int map_default(const GlobalCfg *g, int vb)
{
	switch (vb) {
	case VB_CROSS: return g->mapping ? MAP_B : MAP_A;
	case VB_CIRCLE: return g->mapping ? MAP_A : MAP_B;
	case VB_SQUARE: return MAP_C;
	case VB_TRIANGLE: return MAP_D;
	case VB_START: return MAP_MENU;
	case VB_L: return MAP_E;       /* 5th / 6th buttons (Mortal Kombat: block); unused by most games */
	case VB_R: return MAP_F;
	default: return MAP_NONE;
	}
}

/* ------------------------------------------------------------ favorites --- */

#define FAV_MAX 64
static char s_fav[FAV_MAX][64];
static int s_fav_n;

void fav_load(void)
{
	s_fav_n = 0;
	FILE *f = fopen(DIR_CONFIG "/favorites.cfg", "r");
	if (!f)
		return;
	char line[96];
	while (s_fav_n < FAV_MAX && fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\r\n")] = 0;
		if (line[0] && line[0] != '#')
			snprintf(s_fav[s_fav_n++], 64, "%s", line);
	}
	fclose(f);
}

static void fav_save(void)
{
	remove(DIR_CONFIG "/favorites.cfg");
	FILE *f = fopen(DIR_CONFIG "/favorites.cfg", "w");
	if (!f)
		return;
	fprintf(f, "# VitaPlugTV favorites (game ids)\n");
	for (int i = 0; i < s_fav_n; i++)
		fprintf(f, "%s\n", s_fav[i]);
	fclose(f);
}

int fav_is(const char *id)
{
	for (int i = 0; i < s_fav_n; i++)
		if (!strcmp(s_fav[i], id))
			return 1;
	return 0;
}

void fav_toggle(const char *id)
{
	for (int i = 0; i < s_fav_n; i++)
		if (!strcmp(s_fav[i], id)) {
			memmove(s_fav[i], s_fav[i + 1], (size_t)(s_fav_n - i - 1) * 64);
			s_fav_n--;
			fav_save();
			return;
		}
	if (s_fav_n < FAV_MAX) {
		snprintf(s_fav[s_fav_n++], 64, "%s", id);
		fav_save();
	}
}

int fav_count(void) { return s_fav_n; }

int lang_french(const GlobalCfg *g)
{
	if (g->lang == LANG_FR) return 1;
	if (g->lang == LANG_EN) return 0;
	return plat_language_is_french();
}
