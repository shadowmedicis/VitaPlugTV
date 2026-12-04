/*  VitaPlugTV frontend: settings (config/global.cfg, config/<game>.cfg, config/favorites.cfg).
 *  Plain "key=value" text files. GPL-3.0-or-later.
 */
#ifndef VPTV_CONFIG_H
#define VPTV_CONFIG_H

/* the app's own ROM folder: the library only lists and launches dumps stored here */
#define DIR_ROMS         VPTV_DATA "/roms"
#define DIR_DRIVERS      VPTV_DATA "/drivers"
#define DIR_ARTWORK      VPTV_DATA "/artwork"
#define DIR_SAVES        VPTV_DATA "/saves"
#define DIR_CONFIG       VPTV_DATA "/config"
#define DIR_LOGS         VPTV_DATA "/logs"
#define DIR_BIOS         VPTV_DATA "/bios"

enum { LANG_AUTO = 0, LANG_FR, LANG_EN };
enum { RATIO_43 = 0, RATIO_FULL, RATIO_PIXEL2, RATIO_COUNT };
enum { FILTER_NONE = 0, FILTER_SMOOTH, FILTER_COUNT };
enum { FSKIP_NONE = 0, FSKIP_1, FSKIP_2, FSKIP_AUTO, FSKIP_COUNT };   /* auto: skip drawing when behind */
enum { COMBO_LR_START = 0, COMBO_SELECT_START, COMBO_LR_SELECT, COMBO_COUNT };
enum { CPU_STANDARD = 0, CPU_HIGH, CPU_COUNT };
enum { MAP_NONE = 0, MAP_A, MAP_B, MAP_C, MAP_D, MAP_MENU, MAP_E, MAP_F, MAP_COUNT };
enum { VB_CROSS = 0, VB_CIRCLE, VB_SQUARE, VB_TRIANGLE, VB_L, VB_R, VB_START, VB_SELECT, VB_COUNT };


typedef struct {
	int lang;
	int ratio;
	int filter;
	int volume;
	int mapping;          /* 0 default, 1 A/B swapped */
	int log_level;        /* 0 off, 1 normal (errors + session/performance summary), 2 detailed */
	int text_size;        /* 0 normal, 1 large */
	int frameskip;
	int overlay;          /* diagnostic overlay in game */
	char last_game[64];
	int update_auto;      /* look for a new release on GitHub at start (1, default) */
	char update_skip[16]; /* version the user chose to skip ("" = none) */
} GlobalCfg;

/* per game: -1 = follow the global value */
typedef struct {
	int ratio, filter, frameskip;
	int pause_combo;      /* -1 = L+R+START */
	int cpu;              /* -1 = standard */
	int stick;            /* left stick drives the directions: 1 (default) / 0 */
	int map[VB_COUNT];    /* -1 = default mapping */
	char machine[32];     /* machine profile chosen for an unidentified dump ("" = none) */
} GameCfg;

void cfg_defaults(GlobalCfg *g);
void cfg_load(GlobalCfg *g);
void cfg_save(const GlobalCfg *g);

void game_cfg_defaults(GameCfg *c);
void game_cfg_load(const char *game_id, GameCfg *c);
void game_cfg_save(const char *game_id, const GameCfg *c);
int  game_cfg_is_default(const GameCfg *c);
void game_cfg_path(const char *game_id, char *out, int size);

/* default mapping of a Vita button (after the global A/B swap option) */
int  map_default(const GlobalCfg *g, int vb);

/* favorites: a list of game ids */
int  fav_is(const char *id);
void fav_toggle(const char *id);
void fav_load(void);
int  fav_count(void);

int lang_french(const GlobalCfg *g);

#endif
