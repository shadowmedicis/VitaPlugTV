/*  VitaPlugTV frontend: info packs (ux0:data/vitaplugtv/artwork/<game id>/info.ini + images),
 *  made by tools/metadata/vptv_meta.py or by the app itself (screenshots from your games).
 *  GPL-3.0-or-later.
 */
#ifndef VPTV_GAMEMETA_H
#define VPTV_GAMEMETA_H

#include "../platform/platform.h"

enum { META_COVER, META_TITLE, META_SHOT, META_HARDWARE, META_ICON, META_BACKGROUND, META_NIMG };

typedef struct GameMeta {
	int has_pack;
	char title[96], developer[96], publisher[96], year[8], genre[48], players[16], hardware[128];
	char description[1024], description_fr[1024], series[1024], hardware_caption[96], credits[512];
	char files[META_NIMG][64];
	GfxImage *img[META_NIMG];
	int tried[META_NIMG];
} GameMeta;

/* loads (once) the pack of a game; NULL never: an empty GameMeta when there is no pack */
GameMeta *meta_get(const char *game_id, GameMeta **slot);
GfxImage *meta_image(const char *game_id, GameMeta *m, int which);
/* best picture to stand for the game: cover, title screen, screenshot */
GfxImage *meta_face(const char *game_id, GameMeta *m);
void meta_free(GameMeta **slot);
/* the app's own screenshot (from the emulator framebuffer): artwork/<id>/screenshot.png, title.png */
int meta_save_capture(const char *game_id, GameMeta **slot, int which, const void *rgba, int w, int h);

#endif
