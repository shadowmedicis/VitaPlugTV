/*  VitaPlugTV frontend: game database (facts from MAME's driver), dump scanning and
 *  identification. No ROM data here: only names, sizes and checksums. GPL-3.0-or-later.
 */
#ifndef VPTV_LIBRARY_H
#define VPTV_LIBRARY_H

#include <stdint.h>
#include "../platform/platform.h"

/* compatibility status (docs/COMPATIBILITY.md) */
enum { COMPAT_UNTESTED = 0, COMPAT_UNIDENTIFIED, COMPAT_IDENTIFIED, COMPAT_BOOT, COMPAT_PLAYABLE, COMPAT_COMPLETE, COMPAT_TEST, COMPAT_UNSUPPORTED };

typedef struct {
	const char *set;          /* MAME set name */
	const char *title;
	const char *maker;
	const char *year;
	const char *hardware;     /* shown on the game sheet */
	const char *short_hw;     /* shown on the cards */
	const char *mono;         /* generic cover monogram */
	uint32_t cover_bg, cover_fg;
	const char *file;         /* ROM file name in the MAME set */
	uint32_t size, crc;
	const char *sha1;
	const char *machine;      /* VitaPlugTV machine profile */
	int compat;               /* tested status (only real tests change it) */
	const char *mame_title;
} GameDbEntry;

extern const GameDbEntry gamedb[];
extern const int gamedb_count;

typedef struct {
	char id[64];              /* config key: MAME set name, or the file name for unknown dumps */
	char title[96];
	char file[96];
	char path[256];
	uint32_t size, crc;
	const GameDbEntry *db;    /* matched by CRC (identified) */
	const GameDbEntry *named; /* matched by file name only (CRC differs): not identified */
	int status;
	int builtin;              /* the test card shipped in the VPK */
	struct GameMeta *meta;    /* info pack, loaded on first use (gamemeta.h) */
	/* caches, so the menus do not read the memory card every frame */
	int8_t state_known[2];    /* [0] resume point, [1] manual slot: 0 unknown, 1 absent, 2 present */
	int8_t cfg_known;
	char cfg_machine[32];     /* machine profile chosen in the game settings ("" = none) */
} Game;

#define LIB_MAX 128
typedef struct {
	Game games[LIB_MAX];
	int count;
	int dumps;                /* user dumps found (excludes the test card) */
	int artwork_files;
	char dir[256];
	int scanned;
} Library;

void lib_scan(Library *lib, const char *dir);
int dump_name(const char *name);       /* .bin, .rom, .u1 ... .u99 (plain dumps; .zip handled apart) */
void drivers_reload_next_scan(void);   /* a driver was installed: re-read drivers/ on the next scan */
const char *game_cfg_machine(Game *g);  /* cached config/<id>.cfg machine= */
const Game *lib_find(const Library *lib, const char *id);
const char *compat_label(int status, int french);
int compat_badge_style(int status);
/* machine profile to use: the database entry, else the per-game choice ("" = none) */
const char *game_machine(const Game *g, const char *cfg_machine);
const char *game_auto_machine(const Game *g);   /* generic profile for an unidentified dump */

#endif
