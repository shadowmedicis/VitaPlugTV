/*  VitaPlugTV frontend: game database and dump scanning. GPL-3.0-or-later. */
#include "library.h"
#include "config.h"
#include "drivers.h"
#include "gamemeta.h"
#include "vptv.h"
#include "../../third_party/rebox/zip.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* Facts copied from MAME src/mame/tvgames/spg2xx_jakks_gkr.cpp (commit d2cacf08):
 * ROM_START(jak_spdm) / ROM_START(jak_sith) and their machine configurations.
 * The compatibility status only moves past "identified" after real tests (docs/COMPATIBILITY.md). */
const GameDbEntry gamedb[] = {
	{ "jak_spdm", "Spider-Man 5-in-1", "JAKKS Pacific \xc2\xb7 Game-Key Ready", "2004",
	  "SunPlus SPG243 (QL8041)", "SPG243", "SM5", HEX(0x1F6BFF), HEX(0xFFFFFF),
	  "jakksspidermangkr.bin", 0x200000, 0x1b2ee700u, "30ea69c489e1238b004f473f972b682e35573138",
	  "jakks_gkr_mv_i2c", COMPAT_IDENTIFIED, "Spider-Man (JAKKS Pacific TV Game, Game-Key Ready)" },
	{ "jak_sith", "Star Wars: Revenge of the Sith", "JAKKS Pacific \xc2\xb7 Game-Key Ready", "2005",
	  "SunPlus SPG24x (MAME jak_sith)", "SPG24x", "SW3", HEX(0x17245A), HEX(0x9DB4FF),
	  "jakksstarwarsgkr.bin", 0x200000, 0x932cde19u, "b88b748c235e9eeeda574e4d5b4077ae9da6fbd0",
	  "jakks_gkr_sw_i2c", COMPAT_IDENTIFIED, "Star Wars: Revenge of the Sith (JAKKS Pacific TV Game, Game-Key Ready)" },
};
const int gamedb_count = (int)(sizeof(gamedb) / sizeof(gamedb[0]));

static const GameDbEntry s_testcard = {
	"vptv_testcard", "VitaPlugTV Test Card", "VitaPlugTV", "2026",
	"SunPlus SPG24x (spg243)", "SPG243", "TEST", HEX(0x14204E), HEX(0xFF8A00),
	"testcard.bin", 0x20000, 0, "", "jakks_gkr_mv_i2c", COMPAT_TEST, "(original test program)"
};

static const GameDbEntry s_hwtest = {
	"vptv_hwtest", "VitaPlugTV Hardware Test", "VitaPlugTV", "2026",
	"SunPlus SPG24x (spg243)", "SPG243", "HW", HEX(0x14204E), HEX(0x6A97FF),
	"hwtest.bin", 0x40000, 0, "", "jakks_gkr_mv_i2c", COMPAT_TEST, "(original test program)"
};

const char *compat_label(int s, int fr)
{
	switch (s) {
	case COMPAT_UNIDENTIFIED: return fr ? "Non identifi\xc3\xa9" : "Unidentified";
	case COMPAT_IDENTIFIED: return fr ? "Identifi\xc3\xa9" : "Identified";
	case COMPAT_BOOT: return "Boot";
	case COMPAT_PLAYABLE: return fr ? "Jouable" : "Playable";
	case COMPAT_COMPLETE: return fr ? "Complet" : "Complete";
	case COMPAT_TEST: return fr ? "Test int\xc3\xa9gr\xc3\xa9" : "Built-in test";
	case COMPAT_UNSUPPORTED: return fr ? "Non \xc3\xa9mul\xc3\xa9" : "Not emulated";
	default: return fr ? "Non test\xc3\xa9" : "Untested";
	}
}

int compat_badge_style(int s)
{
	switch (s) {
	case COMPAT_UNIDENTIFIED: return 1;
	case COMPAT_UNTESTED: case COMPAT_UNSUPPORTED: return 2;
	case COMPAT_PLAYABLE: case COMPAT_COMPLETE: return 4;
	case COMPAT_TEST: return 3;
	default: return 0;
	}
}

/* unidentified dumps start on a generic Game-Key Ready board sized for the dump (the game
 * settings can pick another profile) instead of refusing to launch */
const char *game_auto_machine(const Game *g)
{
	return g->size > 0x200000 ? "jakks_gkr_2m_i2c" : "jakks_gkr_1m_i2c";
}

const char *game_machine(const Game *g, const char *cfg_machine)
{
	if (g->db)
		return strncmp(g->db->machine, "unsupported:", 12) ? g->db->machine : "";   /* known, other SoC */
	VptvMachineDesc d;
	if (cfg_machine && cfg_machine[0] && vptv_machine_describe(cfg_machine, &d) == 0)
		return cfg_machine;
	return game_auto_machine(g);
}

/* "spider_man-eyes.bin" -> "Spider Man Eyes" */
static void pretty_title(const char *file, char *out, size_t n)
{
	char stem[96];
	snprintf(stem, sizeof(stem), "%s", file);
	char *dot = strrchr(stem, '.');
	if (dot)
		*dot = 0;
	size_t k = 0;
	int word_start = 1;
	for (const char *p = stem; *p && k + 1 < n; p++) {
		char c = *p;
		if (c == '_' || c == '-' || c == '.')
			c = ' ';
		if (c == ' ') {
			if (k && out[k - 1] != ' ')
				out[k++] = ' ';
			word_start = 1;
			continue;
		}
		out[k++] = word_start ? (char)toupper((unsigned char)c) : c;
		word_start = 0;
	}
	while (k && out[k - 1] == ' ')
		k--;
	out[k] = 0;
}

/* ------------------------------------------------------------- CRC cache --- */
/* config/crc.cache: "size mtime crc name" per dump, so the library can be re-scanned each
 * time it is opened without reading every dump again */
#define CACHE_PATH DIR_CONFIG "/crc.cache"
typedef struct { char name[96]; uint32_t size, crc; long long mtime; } CrcEntry;
static CrcEntry s_cache[LIB_MAX];
static int s_cache_n, s_cache_dirty;

static void cache_load(void)
{
	s_cache_n = 0;
	s_cache_dirty = 0;
	FILE *f = fopen(CACHE_PATH, "r");
	if (!f)
		return;
	char line[200];
	while (s_cache_n < LIB_MAX && fgets(line, sizeof(line), f)) {
		CrcEntry *e = &s_cache[s_cache_n];
		unsigned sz, crc;
		long long mt;
		int pos = 0;
		if (sscanf(line, "%u %lld %x %n", &sz, &mt, &crc, &pos) != 3 || !pos)
			continue;
		char *nl = strchr(line + pos, '\n');
		if (nl)
			*nl = 0;
		snprintf(e->name, sizeof(e->name), "%s", line + pos);
		e->size = sz;
		e->crc = crc;
		e->mtime = mt;
		s_cache_n++;
	}
	fclose(f);
}

static void cache_save(const Library *lib)
{
	if (!s_cache_dirty)
		return;
	remove(CACHE_PATH);
	FILE *f = fopen(CACHE_PATH, "w");
	if (!f)
		return;
	for (int i = 0; i < lib->count; i++) {
		const Game *g = &lib->games[i];
		if (!g->builtin && !strchr(g->file, '\n'))
			fprintf(f, "%u %lld %08x %s\n", (unsigned)g->size, plat_file_mtime(g->path), (unsigned)g->crc, g->file);
	}
	fclose(f);
}

static int cache_find(const char *name, long size, long long mtime, uint32_t *crc)
{
	for (int i = 0; i < s_cache_n; i++)
		if (s_cache[i].size == (uint32_t)size && s_cache[i].mtime == mtime && !strcmp(s_cache[i].name, name)) {
			*crc = s_cache[i].crc;
			return 1;
		}
	return 0;
}

static int ends_with(const char *s, const char *ext)
{
	const size_t n = strlen(s), m = strlen(ext);
	if (n < m)
		return 0;
	for (size_t i = 0; i < m; i++)
		if (tolower((unsigned char)s[n - m + i]) != ext[i])
			return 0;
	return 1;
}

/* a plain dump: .bin, .rom or a MAME chip name (.u1 ... .u99) */
int dump_name(const char *name)
{
	if (ends_with(name, ".bin") || ends_with(name, ".rom"))
		return 1;
	const char *dot = strrchr(name, '.');
	if (!dot || (dot[1] != 'u' && dot[1] != 'U') || !isdigit((unsigned char)dot[2]))
		return 0;
	return !dot[3] || (isdigit((unsigned char)dot[3]) && !dot[4]);
}

static int crc_of_file(const char *path, uint32_t *crc, uint32_t *size)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return -1;
	static uint8_t buf[64 * 1024];
	uint32_t c = 0, n = 0;
	size_t k;
	while ((k = fread(buf, 1, sizeof(buf), f)) > 0) {
		c = vptv_crc32(c, buf, k);
		n += (uint32_t)k;
	}
	fclose(f);
	*crc = c;
	*size = n;
	return 0;
}

static int crc_of_zip(const char *path, uint32_t *crc, uint32_t *size, char *inner, size_t inner_size)
{
	rbx_zip *z = rbx_zip_open(path);
	if (!z)
		return -1;
	int best = -1;
	uint32_t best_size = 0;
	for (int i = 0; i < rbx_zip_count(z); i++) {
		const rbx_zip_entry *e = rbx_zip_get(z, i);
		if (e && e->size > best_size) {
			best = i;
			best_size = e->size;
		}
	}
	if (best >= 0) {
		const rbx_zip_entry *e = rbx_zip_get(z, best);
		*crc = e->crc;
		*size = e->size;
		snprintf(inner, inner_size, "%s", e->name);
	}
	rbx_zip_close(z);
	return best >= 0 ? 0 : -1;
}

static void base_name(const char *file, char *out, size_t size)
{
	const char *slash = strrchr(file, '/');
	snprintf(out, size, "%s", slash ? slash + 1 : file);
	char *dot = strrchr(out, '.');
	if (dot)
		*dot = 0;
}

typedef struct { Library *lib; const char *sub; } ScanCtx;

static int scan_cb(void *user, const char *name, int is_dir)
{
	ScanCtx *ctx = (ScanCtx *)user;
	Library *lib = ctx->lib;
	if (lib->count >= LIB_MAX - 2)   /* room for the two built-in test programs */
		return 0;
	if (is_dir) {
		/* one level of folders (e.g. roms/<collection>/): their dumps are listed too */
		if (!ctx->sub && name[0] != '.') {
			char sub[300];
			snprintf(sub, sizeof(sub), "%s/%s", lib->dir, name);
			ScanCtx sc = { lib, name };
			plat_list_dir(sub, scan_cb, &sc);
		}
		return 0;
	}
	const int is_zip = ends_with(name, ".zip");
	if (!is_zip && !dump_name(name))
		return 0;
	Game *g = &lib->games[lib->count];
	memset(g, 0, sizeof(*g));
	snprintf(g->file, sizeof(g->file), "%s", name);
	if (ctx->sub)
		snprintf(g->path, sizeof(g->path), "%s/%s/%s", lib->dir, ctx->sub, name);
	else
		snprintf(g->path, sizeof(g->path), "%s/%s", lib->dir, name);
	char inner[128] = "";
	int r;
	const long fsize = plat_file_size(g->path);
	if (is_zip) {
		r = crc_of_zip(g->path, &g->crc, &g->size, inner, sizeof(inner));
	} else if (fsize > 0 && cache_find(name, fsize, plat_file_mtime(g->path), &g->crc)) {
		g->size = (uint32_t)fsize;
		r = 0;
	} else {
		r = crc_of_file(g->path, &g->crc, &g->size);
		s_cache_dirty = 1;
	}
	if (r != 0 || g->size < 0x20000 || g->size > 0x800000) {
		plat_log(LOG_INFO, "library: skipped %s (size %u)", name, (unsigned)g->size);
		return 0;
	}
	char stem[96];
	base_name(name, stem, sizeof(stem));
	/* built-in database first, then the installed drivers */
	const int total = gamedb_count + drivers_count();
	for (int i = 0; i < total && !g->db; i++) {
		const GameDbEntry *e = i < gamedb_count ? &gamedb[i] : drivers_get(i - gamedb_count);
		if (g->crc == e->crc && g->size == e->size)
			g->db = e;
		else if (!g->named && (!strcasecmp(stem, e->set) || !strcasecmp(name, e->file) || (inner[0] && !strcasecmp(inner, e->file))))
			g->named = e;
	}
	if (g->db) {
		snprintf(g->id, sizeof(g->id), "%s", g->db->set);
		snprintf(g->title, sizeof(g->title), "%s", g->db->title);
		g->status = g->db->compat;
		g->named = NULL;
	} else if (g->named) {
		snprintf(g->id, sizeof(g->id), "%s", stem);
		snprintf(g->title, sizeof(g->title), "%s", g->named->title);
		g->status = COMPAT_UNIDENTIFIED;
	} else {
		snprintf(g->id, sizeof(g->id), "%s", stem);
		pretty_title(name, g->title, sizeof(g->title));
		g->status = COMPAT_UNTESTED;
	}
	/* two dumps of the same set: keep ids unique */
	for (int i = 0; i < lib->count; i++)
		if (!strcmp(lib->games[i].id, g->id)) {
			snprintf(g->id, sizeof(g->id), "%s", stem);
			break;
		}
	plat_log(LOG_INFO, "library: %s size %u crc %08x -> %s (%s)", name, (unsigned)g->size, (unsigned)g->crc,
		g->db ? g->db->set : g->named ? "name only" : "unknown", g->id);
	lib->count++;
	lib->dumps++;
	return 0;
}

static int count_cb(void *user, const char *name, int is_dir)
{
	if (is_dir || ends_with(name, ".png"))
		(*(int *)user)++;
	return 0;
}

static int cmp_games(const void *a, const void *b)
{
	const Game *x = (const Game *)a, *y = (const Game *)b;
	if (x->builtin != y->builtin)
		return x->builtin - y->builtin;
	return strcasecmp(x->title, y->title);
}

static int s_drivers_loaded;
void drivers_reload_next_scan(void) { s_drivers_loaded = 0; }

const char *game_cfg_machine(Game *g)
{
	if (!g->cfg_known) {
		GameCfg c;
		game_cfg_load(g->id, &c);
		snprintf(g->cfg_machine, sizeof(g->cfg_machine), "%s", c.machine);
		g->cfg_known = 1;
	}
	return g->cfg_machine;
}

void lib_scan(Library *lib, const char *dir)
{
	if (!s_drivers_loaded) {   /* 0.2.0 re-read every driver file on each scan: ~200 ms on the console */
		drivers_load();
		s_drivers_loaded = 1;
	}
	for (int i = 0; i < lib->count; i++)
		meta_free(&lib->games[i].meta);
	memset(lib, 0, sizeof(*lib));
	snprintf(lib->dir, sizeof(lib->dir), "%s", dir);
	ScanCtx ctx = { lib, NULL };
	const uint64_t t0 = plat_time_us();
	cache_load();
	if (plat_list_dir(dir, scan_cb, &ctx) < 0)
		plat_log(LOG_ERROR, "library: %s not readable", dir);
	cache_save(lib);

	/* the built-in test programs (original programs shipped in the VPK) */
	const GameDbEntry *const builtin[2] = { &s_testcard, &s_hwtest };
	for (int i = 0; i < 2; i++) {
		Game *t = &lib->games[lib->count++];
		memset(t, 0, sizeof(*t));
		t->db = builtin[i];
		t->builtin = 1;
		t->status = COMPAT_TEST;
		snprintf(t->id, sizeof(t->id), "%s", builtin[i]->set);
		snprintf(t->title, sizeof(t->title), "%s", builtin[i]->title);
		snprintf(t->file, sizeof(t->file), "%s", builtin[i]->file);
		snprintf(t->path, sizeof(t->path), "app0:assets/%s", builtin[i]->file);
		/* the VPK does not change while the app runs: read them once (0.2.1 re-read 384 KB per scan) */
		static uint32_t s_crc[2], s_size[2];
		static int s_done[2];
		if (!s_done[i]) {
			crc_of_file(t->path, &s_crc[i], &s_size[i]);
			s_done[i] = 1;
		}
		t->crc = s_crc[i];
		t->size = s_size[i];
	}

	qsort(lib->games, (size_t)lib->count, sizeof(Game), cmp_games);
	lib->artwork_files = 0;
	plat_list_dir(DIR_ARTWORK, count_cb, &lib->artwork_files);
	lib->scanned = 1;
	plat_log(LOG_INFO, "library: %d dumps in %s, %d drivers known, %d artwork files, scan %.0f ms", lib->dumps, dir, drivers_count(),
		lib->artwork_files, (plat_time_us() - t0) / 1000.0);
}

const Game *lib_find(const Library *lib, const char *id)
{
	for (int i = 0; i < lib->count; i++)
		if (!strcmp(lib->games[i].id, id))
			return &lib->games[i];
	return NULL;
}
