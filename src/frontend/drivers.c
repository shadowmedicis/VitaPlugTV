/*  VitaPlugTV frontend: installed drivers. GPL-3.0-or-later. */
#include "drivers.h"
#include "config.h"
#include "vptv.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define DRV_MAX 256

typedef struct {
	char set[32], title[96], maker[80], year[8], file[96], machine[256], mono[8], hw[64];
	GameDbEntry e;
} Driver;

static Driver *s_drv;
static int s_count, s_files;

static void trim(char *s)
{
	char *e = s + strlen(s);
	while (e > s && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' ' || e[-1] == '\t'))
		*--e = 0;
}

static const uint32_t s_cover[6] = { 0x1F6BFF, 0x17245A, 0x6A2BB8, 0x0E7C6B, 0xB8412B, 0x2B4BB8 };

static void finish(Driver *d)
{
	/* monogram: initials of the first two words of the title, digit kept */
	int n = 0;
	const char *t = d->title;
	while (*t && n < 3) {
		while (*t && !isalnum((unsigned char)*t)) t++;
		if (*t) d->mono[n++] = (char)toupper((unsigned char)*t);
		while (*t && isalnum((unsigned char)*t)) t++;
		if (n == 2) break;
	}
	d->mono[n] = 0;
	VptvMachineDesc md;
	const int unsupported = !strncmp(d->machine, "unsupported:", 12);
	if (unsupported)
		snprintf(d->hw, sizeof(d->hw), "SunPlus %s", d->machine + 12);   /* the sheet adds "not emulated yet" */
	const int spg110 = !unsupported && strstr(d->machine, "soc=110") != NULL;
	if (!unsupported)
		snprintf(d->hw, sizeof(d->hw), "%s", vptv_machine_describe(d->machine, &md) != 0 ? "?"
			: spg110 ? "SunPlus SPG110 (driver)" : "SunPlus SPG24x (driver)");
	uint32_t h = 0;
	for (const char *p = d->set; *p; p++) h = h * 31 + (unsigned char)*p;
	GameDbEntry *e = &d->e;
	const uint32_t size = e->size, crc = e->crc;   /* parsed values survive the reset below */
	memset(e, 0, sizeof(*e));
	e->size = size;
	e->crc = crc;
	e->set = d->set;
	e->title = d->title;
	e->maker = d->maker;
	e->year = d->year;
	e->hardware = d->hw;
	e->short_hw = unsupported ? d->machine + 12 : spg110 ? "SPG110" : "SPG24x";
	e->mono = d->mono;
	e->cover_bg = HEX(s_cover[h % 6]);
	e->cover_fg = HEX(0xFFFFFF);
	e->file = d->file;
	e->machine = d->machine;
	e->compat = unsupported ? COMPAT_UNSUPPORTED : COMPAT_IDENTIFIED;
	e->mame_title = d->title;
	e->sha1 = "";
}

/* parses one file; appends valid sets to out (if out != NULL) */
static int parse(const char *path, Driver *out, int max, char *err, int err_size)
{
	FILE *f = fopen(path, "r");
	if (!f) {
		if (err) snprintf(err, (size_t)err_size, "unreadable");
		return -1;
	}
	char line[512];
	Driver cur;
	int have = 0, valid = 0, bad = 0;
	memset(&cur, 0, sizeof(cur));
	for (;;) {
		const int eof = !fgets(line, sizeof(line), f);
		if (!eof)
			trim(line);
		if (eof || line[0] == '[') {
			if (have) {
				VptvMachineDesc md;
				if (cur.file[0] && cur.e.size && (vptv_machine_describe(cur.machine, &md) == 0 || !strncmp(cur.machine, "unsupported:", 12))) {
					if (!cur.title[0])
						snprintf(cur.title, sizeof(cur.title), "%s", cur.set);
					if (out && valid < max) {
						out[valid] = cur;
						finish(&out[valid]);
					}
					valid++;
				} else {
					bad++;
				}
			}
			if (eof)
				break;
			memset(&cur, 0, sizeof(cur));
			char *end = strchr(line, ']');
			if (end) *end = 0;
			snprintf(cur.set, sizeof(cur.set), "%s", line + 1);
			have = 1;
			continue;
		}
		if (!have || line[0] == ';' || line[0] == '#' || !line[0])
			continue;
		char *eq = strchr(line, '=');
		if (!eq)
			continue;
		*eq = 0;
		const char *k = line, *v = eq + 1;
		if (!strcmp(k, "title")) snprintf(cur.title, sizeof(cur.title), "%s", v);
		else if (!strcmp(k, "maker")) snprintf(cur.maker, sizeof(cur.maker), "%s", v);
		else if (!strcmp(k, "year")) snprintf(cur.year, sizeof(cur.year), "%s", v);
		else if (!strcmp(k, "rom")) snprintf(cur.file, sizeof(cur.file), "%s", v);
		else if (!strcmp(k, "size")) cur.e.size = (uint32_t)strtoul(v, NULL, 0);
		else if (!strcmp(k, "crc")) cur.e.crc = (uint32_t)strtoul(v, NULL, 16);
		else if (!strcmp(k, "machine")) snprintf(cur.machine, sizeof(cur.machine), "%s", v);
	}
	fclose(f);
	if (err) snprintf(err, (size_t)err_size, "%d set(s), %d invalid", valid, bad);
	return valid;
}

int driver_file_check(const char *path, char *err, int err_size)
{
	return parse(path, NULL, 0, err, err_size);
}

typedef struct { int n; } Ctx;

/* drivers shipped in the VPK (generated from MAME, docs/DRIVERS.md), then the user's own */
#define DIR_DRIVERS_BUILTIN "app0:drivers"

static int list_cb(void *user, const char *name, int is_dir)
{
	const char *dir = (const char *)user;
	const size_t n = strlen(name);
	if (is_dir || n < 5 || strcasecmp(name + n - 4, ".ini"))
		return 0;
	char path[300];
	snprintf(path, sizeof(path), "%s/%s", dir, name);
	char err[64];
	const int k = parse(path, s_drv + s_count, DRV_MAX - s_count, err, sizeof(err));
	if (k > 0) {
		s_count += k < DRV_MAX - s_count ? k : DRV_MAX - s_count;
		s_files++;
	}
	plat_log(LOG_INFO, "driver %s: %s", path, err);
	return s_count >= DRV_MAX;
}

int drivers_load(void)
{
	if (!s_drv)
		s_drv = (Driver *)calloc(DRV_MAX, sizeof(Driver));
	if (!s_drv)
		return 0;
	s_count = 0;
	s_files = 0;
	plat_list_dir(DIR_DRIVERS_BUILTIN, list_cb, (void *)DIR_DRIVERS_BUILTIN);
	plat_list_dir(DIR_DRIVERS, list_cb, (void *)DIR_DRIVERS);
	/* the entries moved: refresh the GameDbEntry string pointers */
	for (int i = 0; i < s_count; i++)
		finish(&s_drv[i]);
	return s_count;
}

int drivers_count(void) { return s_count; }
int drivers_files(void) { return s_files; }
const GameDbEntry *drivers_get(int i) { return (i >= 0 && i < s_count) ? &s_drv[i].e : NULL; }
