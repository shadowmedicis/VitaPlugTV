/*  VitaPlugTV frontend: info packs. GPL-3.0-or-later. */
#include "gamemeta.h"
#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const s_keys[META_NIMG] = { "cover", "title_screen", "screenshot", "hardware_photo", "icon", "background" };
static const char *const s_default[META_NIMG] = { "cover.png", "title.png", "screenshot.png", "hardware.png", "icon.png", "background.png" };

static void set_str(char *dst, size_t n, const char *v) { snprintf(dst, n, "%s", v); }

GameMeta *meta_get(const char *id, GameMeta **slot)
{
	if (*slot)
		return *slot;
	GameMeta *m = (GameMeta *)calloc(1, sizeof(GameMeta));
	if (!m)
		return NULL;
	*slot = m;
	for (int i = 0; i < META_NIMG; i++)
		set_str(m->files[i], sizeof(m->files[i]), s_default[i]);
	char path[320];
	snprintf(path, sizeof(path), "%s/%s/info.ini", DIR_ARTWORK, id);
	FILE *f = fopen(path, "r");
	if (f) {
		m->has_pack = 1;
		char line[1200];
		while (fgets(line, sizeof(line), f)) {
			line[strcspn(line, "\r\n")] = 0;
			char *eq = strchr(line, '=');
			if (!eq || line[0] == ';' || line[0] == '[')
				continue;
			*eq = 0;
			const char *k = line, *v = eq + 1;
			if (!strcmp(k, "title")) set_str(m->title, sizeof(m->title), v);
			else if (!strcmp(k, "developer")) set_str(m->developer, sizeof(m->developer), v);
			else if (!strcmp(k, "publisher")) set_str(m->publisher, sizeof(m->publisher), v);
			else if (!strcmp(k, "year")) set_str(m->year, sizeof(m->year), v);
			else if (!strcmp(k, "genre")) set_str(m->genre, sizeof(m->genre), v);
			else if (!strcmp(k, "players")) set_str(m->players, sizeof(m->players), v);
			else if (!strcmp(k, "hardware")) set_str(m->hardware, sizeof(m->hardware), v);
			else if (!strcmp(k, "description")) set_str(m->description, sizeof(m->description), v);
			else if (!strcmp(k, "description_fr")) set_str(m->description_fr, sizeof(m->description_fr), v);
			else if (!strcmp(k, "wiki_series")) set_str(m->series, sizeof(m->series), v);
			else if (!strcmp(k, "hardware_caption")) set_str(m->hardware_caption, sizeof(m->hardware_caption), v);
			else if (!strcmp(k, "credits")) set_str(m->credits, sizeof(m->credits), v);
			else
				for (int i = 0; i < META_NIMG; i++)
					if (!strcmp(k, s_keys[i]) && v[0] && !strchr(v, '/'))
						set_str(m->files[i], sizeof(m->files[i]), v);
		}
		fclose(f);
		plat_log(LOG_INFO, "info pack %s: %s", id, m->title);
	}
	return m;
}

GfxImage *meta_image(const char *id, GameMeta *m, int which)
{
	if (!m || which < 0 || which >= META_NIMG)
		return NULL;
	if (!m->tried[which]) {
		m->tried[which] = 1;
		char path[320];
		snprintf(path, sizeof(path), "%s/%s/%s", DIR_ARTWORK, id, m->files[which]);
		if (plat_file_exists(path))
			m->img[which] = gfx_image_load(path);
		/* the older single-file layout: artwork/<id>.png is the cover */
		if (!m->img[which] && which == META_COVER) {
			snprintf(path, sizeof(path), "%s/%s.png", DIR_ARTWORK, id);
			if (plat_file_exists(path))
				m->img[which] = gfx_image_load(path);
		}
	}
	return m->img[which];
}

GfxImage *meta_face(const char *id, GameMeta *m)
{
	static const int order[3] = { META_COVER, META_TITLE, META_SHOT };
	for (int i = 0; i < 3; i++) {
		GfxImage *g = meta_image(id, m, order[i]);
		if (g)
			return g;
	}
	return NULL;
}

void meta_free(GameMeta **slot)
{
	GameMeta *m = *slot;
	if (!m)
		return;
	for (int i = 0; i < META_NIMG; i++)
		gfx_image_free(m->img[i]);
	free(m);
	*slot = NULL;
}

int meta_save_capture(const char *id, GameMeta **slot, int which, const void *rgba, int w, int h)
{
	char dir[300], path[340];
	snprintf(dir, sizeof(dir), "%s/%s", DIR_ARTWORK, id);
	plat_mkdir(dir);
	snprintf(path, sizeof(path), "%s/%s", dir, s_default[which]);
	const int r = plat_write_png(path, rgba, w, h);
	plat_log(r == 0 ? LOG_INFO : LOG_ERROR, "capture %s %s", path, r == 0 ? "written" : "failed");
	if (r == 0)
		meta_free(slot);   /* reloaded with the new picture next time */
	return r;
}
