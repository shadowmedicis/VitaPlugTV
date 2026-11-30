/*  VitaPlugTV self-test mode (built only with -DVPTV_AUTOTEST=ON).
 *  Drives the UI with injected keys, dumps every screen to ux0:data/vitaplugtv/autotest/,
 *  launches the built-in test card through the library, then re-runs the test card
 *  headless and compares its video/audio CRCs with the desktop golden hashes
 *  (tests/golden/testcard.txt): same core, same bytes on x86-64 and ARM.
 *  Writes report.txt and exits. Works on Vita3K and on hardware. GPL-3.0-or-later.
 */
#ifdef VPTV_AUTOTEST
#include "app.h"
#include "gamemeta.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define OUT_DIR VPTV_DATA "/autotest"

typedef enum { A_SHOT, A_KEY, A_PAD, A_EXPECT, A_CHECK_SELFTEST, A_CHECK_HW, A_GOLDEN, A_CONFIG, A_BROWSE, A_CHECK_IMPORT, A_CHECK_FILE, A_MARK, A_CHECK_RESUMED, A_CHECK_META, A_SELECT, A_END } Act;
typedef struct { int wait; Act act; uint32_t arg; const char *name; } Step;

static const Step STEPS[] = {
	{ 40, A_SHOT, 0, "01-splash" },
	{ 120, A_EXPECT, SCR_HOME, "splash -> accueil" },
	{ 5, A_SHOT, 0, "02-home" },
	/* import a driver and a dump from another folder (prepared by scripts/autotest.sh) */
	{ 2, A_BROWSE, 0, "ux0:data/vptv_import_test" },
	{ 10, A_EXPECT, SCR_BROWSER, "explorateur" },
	{ 5, A_SHOT, 0, "11-browser" },
	{ 2, A_KEY, K_START, "importer le pack d'infos (dossier)" },
	{ 10, A_CHECK_FILE, 0, VPTV_DATA "/artwork/vptv_drvtest/info.ini" },
	{ 2, A_KEY, K_DOWN, "bas" }, { 2, A_KEY, K_DOWN, "bas (driver)" },
	{ 2, A_KEY, K_OK, "importer le driver" },
	{ 10, A_SHOT, 0, "11b-driver-installed" },
	{ 2, A_KEY, K_UP, "haut (dump)" },
	{ 2, A_KEY, K_OK, "importer le dump" },
	{ 15, A_EXPECT, SCR_GAME, "import -> fiche du jeu" },
	{ 2, A_CHECK_IMPORT, 0, "dump copi\xc3\xa9 dans roms/ et identifi\xc3\xa9 par le driver" },
	{ 5, A_SHOT, 0, "12-imported-game" },
	{ 2, A_CHECK_META, 0, "fiche : pack d'infos charg\xc3\xa9" },
	{ 2, A_KEY, K_R, "onglet Pr\xc3\xa9sentation" },
	{ 5, A_SHOT, 0, "12b-overview" },
	{ 2, A_KEY, K_R, "onglet Images" },
	{ 5, A_SHOT, 0, "12c-images" },
	{ 2, A_KEY, K_R, "onglet Fiche technique" },
	/* save state, quit, resume */
	{ 2, A_KEY, K_OK, "Lancer" },
	{ 10, A_EXPECT, SCR_PLAY, "fiche -> jeu" },
	{ 90, A_PAD, PAD_L | PAD_R | PAD_START, "L+R+START" },
	{ 10, A_KEY, K_DOWN, "bas" }, { 2, A_KEY, K_DOWN, "bas" },
	{ 2, A_KEY, K_OK, "Sauvegarder l'\xc3\xa9tat" },
	{ 10, A_CHECK_FILE, 0, VPTV_DATA "/saves/vptv_drvtest.state" },
	{ 2, A_SHOT, 0, "13-pause-saved" },
	{ 2, A_MARK, 0, "frames au moment de quitter" },
	{ 2, A_KEY, K_DOWN, "bas" }, { 2, A_KEY, K_DOWN, "bas" }, { 2, A_KEY, K_DOWN, "bas (quitter)" },
	{ 2, A_KEY, K_OK, "quitter vers la biblioth\xc3\xa8que" },
	{ 10, A_EXPECT, SCR_GAME, "pause -> fiche" },
	{ 2, A_CHECK_FILE, 0, VPTV_DATA "/saves/vptv_drvtest.resume" },
	{ 5, A_SHOT, 0, "14-game-resume" },
	{ 2, A_KEY, K_OK, "Reprendre" },
	{ 3, A_CHECK_RESUMED, 0, "la partie reprend o\xc3\xb9 elle \xc3\xa9tait" },
	{ 2, A_PAD, PAD_L | PAD_R | PAD_START, "L+R+START" },
	{ 10, A_KEY, K_UP, "haut (accueil)" }, { 2, A_KEY, K_UP, "haut (quitter)" },
	{ 2, A_KEY, K_OK, "quitter vers la biblioth\xc3\xa8que" },
	{ 10, A_EXPECT, SCR_GAME, "pause -> fiche" },
	{ 2, A_KEY, K_BACK, "retour" },
	{ 2, A_KEY, K_BACK, "retour" },
	{ 10, A_EXPECT, SCR_HOME, "-> accueil" },
	{ 5, A_KEY, K_OK, "Biblioth\xc3\xa8que" },
	{ 10, A_EXPECT, SCR_LIBRARY, "accueil -> biblioth\xc3\xa8que" },
	{ 5, A_SHOT, 0, "03-library" },
	{ 2, A_SELECT, 0, "vptv_testcard" },   /* by id: the library may hold other dumps */
	{ 2, A_KEY, K_SQUARE, "favori" },
	{ 5, A_SHOT, 0, "03b-library-favorite" },
	{ 2, A_KEY, K_OK, "fiche du jeu" },
	{ 10, A_EXPECT, SCR_GAME, "biblioth\xc3\xa8que -> fiche" },
	{ 5, A_SHOT, 0, "04-game" },
	{ 2, A_KEY, K_TRIANGLE, "param\xc3\xa8tres du jeu" },
	{ 10, A_EXPECT, SCR_GAME_SETTINGS, "fiche -> param\xc3\xa8tres du jeu" },
	{ 2, A_KEY, K_DOWN, "bas" },
	{ 5, A_SHOT, 0, "05-game-settings" },
	{ 2, A_KEY, K_TRIANGLE, "panneau mapping" },
	{ 2, A_KEY, K_DOWN, "bas" },
	{ 5, A_SHOT, 0, "05b-mapping" },
	{ 2, A_KEY, K_BACK, "fin mapping" },
	{ 2, A_KEY, K_BACK, "enregistrer" },
	{ 10, A_EXPECT, SCR_GAME, "retour fiche" },
	{ 2, A_KEY, K_OK, "Lancer" },
	{ 10, A_EXPECT, SCR_PLAY, "fiche -> jeu" },
	{ 330, A_CHECK_SELFTEST, 0, "test card: self test 0x600D" },
	{ 2, A_CHECK_FILE, 0, VPTV_DATA "/artwork/vptv_testcard/title.png" },
	{ 0, A_SHOT, 0, "06-play" },
	{ 2, A_PAD, PAD_L | PAD_R | PAD_START, "L+R+START" },
	{ 10, A_SHOT, 0, "07-pause" },
	{ 2, A_KEY, K_UP, "haut (accueil)" }, { 2, A_KEY, K_UP, "haut (quitter)" },
	{ 2, A_KEY, K_OK, "quitter vers la biblioth\xc3\xa8que" },
	{ 10, A_EXPECT, SCR_GAME, "pause -> fiche" },
	{ 2, A_KEY, K_BACK, "retour" },
	{ 10, A_EXPECT, SCR_LIBRARY, "fiche -> biblioth\xc3\xa8que" },
	{ 2, A_SELECT, 0, "vptv_hwtest" },
	{ 2, A_KEY, K_OK, "fiche du jeu" },
	{ 10, A_SHOT, 0, "04b-game-hwtest" },
	{ 2, A_KEY, K_OK, "Lancer" },
	{ 10, A_EXPECT, SCR_PLAY, "fiche -> jeu (hardware test)" },
	{ 64, A_CHECK_HW, 0, "hardware test" },
	{ 0, A_SHOT, 0, "06b-play-hwtest" },
	/* the shortcut back to the home screen */
	{ 2, A_PAD, PAD_START | PAD_SELECT, "START+SELECT" },
	{ 10, A_EXPECT, SCR_HOME, "START+SELECT -> accueil (dernier jeu)" },
	{ 2, A_CHECK_FILE, 0, VPTV_DATA "/saves/vptv_hwtest.resume" },
	{ 5, A_SHOT, 0, "02b-home-last-game" },
	{ 2, A_KEY, K_RIGHT, "tuile Biblioth\xc3\xa8que" }, { 2, A_KEY, K_RIGHT, "tuile Favoris" }, { 2, A_KEY, K_DOWN, "tuile Param\xc3\xa8tres" },
	{ 2, A_KEY, K_OK, "Param\xc3\xa8tres" },
	{ 10, A_EXPECT, SCR_SETTINGS, "accueil -> param\xc3\xa8tres" },
	{ 2, A_KEY, K_DOWN, "ratio" },
	{ 5, A_SHOT, 0, "08-settings" },
	{ 2, A_KEY, K_BACK, "enregistrer" },
	{ 10, A_EXPECT, SCR_HOME, "param\xc3\xa8tres -> accueil" },
	{ 2, A_KEY, K_LEFT, "tuile Importer" }, { 2, A_KEY, K_DOWN, "tuile Diagnostic" },
	{ 2, A_KEY, K_OK, "Diagnostic" },
	{ 10, A_EXPECT, SCR_DIAG, "accueil -> diagnostic" },
	{ 5, A_SHOT, 0, "09-diag" },
	{ 2, A_KEY, K_BACK, "retour" },
	{ 2, A_KEY, K_RIGHT, "tuile \xc3\x80 propos" },
	{ 2, A_KEY, K_OK, "\xc3\x80 propos" },
	{ 10, A_SHOT, 0, "10-about" },
	{ 2, A_KEY, K_BACK, "retour" },
	{ 5, A_GOLDEN, 0, "golden hashes" },
	{ 5, A_END, 0, NULL },
};

static int g_step, g_wait = -1, g_pass, g_fail, g_hold;
static unsigned g_mark;
static FILE *g_log;

static void logf_(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	if (g_log) { vfprintf(g_log, fmt, ap); fflush(g_log); }
	va_end(ap);
}

static void check(int ok, const char *what)
{
	if (ok) g_pass++; else g_fail++;
	logf_("[%s] %s\n", ok ? "PASS" : "FAIL", what);
}

static void golden(App *a)
{
	VptvMachine *m = NULL;
	VptvConfig cfg = { "jakks_gkr_mv_i2c", "app0:assets/testcard.bin", 48000 };
	if (vptv_init(&m, &cfg) != VPTV_OK) {
		check(0, "test card load");
		vptv_destroy(m);
		return;
	}
	static int16_t buf[4096 * 2];
	const uint64_t t0 = plat_time_us();
	for (int f = 0; f < 120; f++) {
		vptv_set_input(m, 0, 0);
		vptv_run_frame(m);
		while (vptv_audio_read(m, buf, 4096) > 0) {}
	}
	const uint64_t t1 = plat_time_us();
	int w, h;
	const void *px = vptv_video_frame(m, &w, &h);   /* w, h set before they are used */
	const uint32_t vcrc = vptv_crc32(0, px, (size_t)w * h * 4);
	uint32_t acrc = 0;
	for (int f = 0; f < 30; f++) {
		vptv_set_input(m, 0, VPTV_BTN_A | VPTV_BTN_RIGHT);
		vptv_run_frame(m);
		size_t n;
		while ((n = vptv_audio_read(m, buf, 4096)) > 0)
			acrc = vptv_crc32(acrc, buf, n * 4);
	}
	char msg[160];
	snprintf(msg, sizeof(msg), "video frame 120: %08x (desktop golden %08x)", (unsigned)vcrc, (unsigned)VPTV_GOLDEN_VIDEO);
	check(vcrc == (uint32_t)VPTV_GOLDEN_VIDEO, msg);
	snprintf(msg, sizeof(msg), "audio A+RIGHT 30 frames: %08x (desktop golden %08x)", (unsigned)acrc, (unsigned)VPTV_GOLDEN_AUDIO);
	check(acrc == (uint32_t)VPTV_GOLDEN_AUDIO, msg);
	logf_("headless speed: 120 frames in %.1f ms = %.2f ms/frame at %d MHz (%s)\n", (t1 - t0) / 1000.0, (t1 - t0) / 120000.0,
		plat_cpu_mhz(), "Vita3K timings are not representative of the console");
	vptv_destroy(m);

	/* hardware test: 60 frames, video + audio */
	VptvConfig hc = { "jakks_gkr_mv_i2c", "app0:assets/hwtest.bin", 48000 };
	m = NULL;
	if (vptv_init(&m, &hc) != VPTV_OK) {
		check(0, "hardware test load");
		vptv_destroy(m);
		return;
	}
	acrc = 0;
	for (int f = 0; f < 60; f++) {
		vptv_run_frame(m);
		size_t n;
		while ((n = vptv_audio_read(m, buf, 4096)) > 0)
			acrc = vptv_crc32(acrc, buf, n * 4);
	}
	px = vptv_video_frame(m, &w, &h);
	const uint32_t hv = vptv_crc32(0, px, (size_t)w * h * 4);
	snprintf(msg, sizeof(msg), "hardware test video frame 60: %08x (desktop golden %08x)", (unsigned)hv, (unsigned)VPTV_GOLDEN_HW_VIDEO);
	check(hv == (uint32_t)VPTV_GOLDEN_HW_VIDEO, msg);
	snprintf(msg, sizeof(msg), "hardware test audio 60 frames: %08x (desktop golden %08x)", (unsigned)acrc, (unsigned)VPTV_GOLDEN_HW_AUDIO);
	check(acrc == (uint32_t)VPTV_GOLDEN_HW_AUDIO, msg);
	vptv_destroy(m);
	(void)a;
}

void autotest_start(App *a)
{
	/* reproducible run: no favorites, no per-game settings, default global settings */
	remove(DIR_CONFIG "/favorites.cfg");
	remove(DIR_CONFIG "/vptv_testcard.cfg");
	remove(DIR_CONFIG "/global.cfg");
	remove(DIR_CONFIG "/crc.cache");
	remove(DIR_ARTWORK "/vptv_testcard/title.png");
	remove(DIR_SAVES "/vptv_drvtest.state");
	remove(DIR_SAVES "/vptv_drvtest.resume");
	remove(DIR_SAVES "/vptv_testcard.resume");
	remove(DIR_SAVES "/vptv_hwtest.resume");
	cfg_load(&a->cfg);
	fav_load();
	app_apply_language(a);
	plat_mkdir(OUT_DIR);
	remove(OUT_DIR "/shot.txt");
	g_log = fopen(OUT_DIR "/report.txt", "w");
	logf_("VitaPlugTV %s autotest (core %s)\n", APP_VERSION, VPTV_CORE_VERSION);
	char clocks[64];
	plat_clock_info(clocks, sizeof(clocks));
	logf_("language french=%d, %s, dumps found %d in %s\n", a->french, clocks, a->lib.dumps, DIR_ROMS);
	g_wait = STEPS[0].wait;
}

static void next(void)
{
	g_step++;
	g_wait = STEPS[g_step].wait;
}

void autotest_before_frame(App *a)
{
	if (g_wait < 0 || g_hold > 0)
		return;
	if (g_wait > 0) {
		g_wait--;
		return;
	}
	const Step *s = &STEPS[g_step];
	char msg[160];
	switch (s->act) {
	case A_KEY:
		logf_("[KEY]  %s (screen %d)\n", s->name, a->screen);
		a->keys = s->arg;
		next();
		break;
	case A_PAD:
		logf_("[PAD]  %s\n", s->name);
		a->pad.held = s->arg;
		next();
		break;
	case A_EXPECT:
		snprintf(msg, sizeof(msg), "%s (attendu %d, obtenu %d)", s->name, (int)s->arg, a->screen);
		check(a->screen == (ScreenId)s->arg, msg);
		next();
		break;
	case A_CHECK_SELFTEST: {
		const uint16_t v = a->machine ? vptv_peek(a->machine, 0x0008) : 0;
		const uint16_t frames = a->machine ? vptv_peek(a->machine, 0x0000) : 0;
		snprintf(msg, sizeof(msg), "%s: %04x, vblank IRQs %u, %.1f fps", s->name, v, frames, a->m.fps);
		check(v == 0x600d && frames > 100, msg);
		next();
		break;
	}
	case A_CHECK_HW: {
		VptvMachine *mm = a->machine;
		const unsigned ta = mm ? vptv_peek(mm, 0x01) : 0, tb = mm ? vptv_peek(mm, 0x02) : 0, tmb = mm ? vptv_peek(mm, 0x03) : 0;
		const unsigned fiq = mm ? vptv_peek(mm, 0x04) : 0, beat = mm ? vptv_peek(mm, 0x05) : 0, fr = mm ? vptv_peek(mm, 0x00) : 1;
		snprintf(msg, sizeof(msg), "%s: %u frames, timer A %u, timer B %u, TMB1 %u, beat %u, FIQ %u (per second)", s->name, fr,
			ta * 60 / fr, tb * 60 / fr, tmb * 60 / fr, beat * 60 / fr, fiq * 60 / fr);
		check(fr > 30 && ta * 60 / fr >= 245 && ta * 60 / fr <= 262 && tb * 60 / fr >= 120 && tb * 60 / fr <= 132 &&
			fiq * 60 / fr > 4200 && fiq * 60 / fr < 4500, msg);
		snprintf(msg, sizeof(msg), "hardware test: DMA %04x, far call %04x, DS %04x, EEPROM %04x", vptv_peek(mm, 0x06),
			vptv_peek(mm, 0x08), vptv_peek(mm, 0x09), vptv_peek(mm, 0x0a));
		check(mm && vptv_peek(mm, 0x06) == 0x0210 && vptv_peek(mm, 0x08) == 0x5e61 && vptv_peek(mm, 0x09) == 0xd5d5 && vptv_peek(mm, 0x0a) == 0xa5, msg);
		next();
		break;
	}
	case A_BROWSE:
		browser_open(a, s->name);
		app_push(a, SCR_BROWSER);
		logf_("[BROWSE] %s: %d entries\n", s->name, a->br_count);
		next();
		break;
	case A_CHECK_IMPORT: {
		const Game *gm = &a->lib.games[a->sel];
		snprintf(msg, sizeof(msg), "%s: %s (%s, %s)", s->name, gm->title, gm->path, gm->db ? gm->db->set : "non identifi\xc3\xa9");
		check(gm->db && !strcmp(gm->db->set, "vptv_drvtest") && !strncmp(gm->path, VPTV_DATA "/roms/", strlen(VPTV_DATA "/roms/")), msg);
		next();
		break;
	}
	case A_CHECK_FILE:
		snprintf(msg, sizeof(msg), "fichier \xc3\xa9" "crit : %s", s->name);
		check(plat_file_exists(s->name), msg);
		next();
		break;
	case A_CHECK_META: {
		Game *gm = &a->lib.games[a->sel];
		GameMeta *mt = meta_get(gm->id, &gm->meta);
		snprintf(msg, sizeof(msg), "%s: \"%s\", %s, image(s) %s%s%s", s->name, mt->title, mt->publisher,
			meta_image(gm->id, mt, META_TITLE) ? "titre " : "", meta_image(gm->id, mt, META_SHOT) ? "capture " : "",
			meta_image(gm->id, mt, META_HARDWARE) ? "mat\xc3\xa9riel" : "");
		check(mt->has_pack && meta_image(gm->id, mt, META_SHOT) != NULL, msg);
		next();
		break;
	}
	case A_MARK:
		g_mark = a->machine ? vptv_peek(a->machine, 0x0000) : 0;
		logf_("[MARK] %s: %u\n", s->name, g_mark);
		next();
		break;
	case A_CHECK_RESUMED: {
		const unsigned fr = a->machine ? vptv_peek(a->machine, 0x0000) : 0;
		snprintf(msg, sizeof(msg), "%s: compteur %u (sauvegard\xc3\xa9 %u)", s->name, fr, g_mark);
		check(a->screen == SCR_PLAY && g_mark > 60 && fr >= g_mark, msg);
		next();
		break;
	}
	case A_SELECT: {
		int found = -1;
		for (int i = 0; i < a->view_n; i++)
			if (!strcmp(a->lib.games[a->view[i]].id, s->name))
				found = i;
		if (found >= 0) {
			a->lib_cursor = found;
			a->lib_row_focus = 0;
		}
		snprintf(msg, sizeof(msg), "biblioth\xc3\xa8que : %s visible (%d jeux)", s->name, a->view_n);
		check(found >= 0, msg);
		next();
		break;
	}
	case A_GOLDEN:
		golden(a);
		next();
		break;
	case A_END:
		logf_("RESULT: %d pass, %d fail\n", g_pass, g_fail);
		if (g_log)
			fclose(g_log);
		g_log = NULL;
		a->quit = 1;
		g_wait = -1;
		break;
	default:
		break; /* shots happen after the frame is drawn */
	}
}

/* A shot: the framebuffer is dumped as BMP (works on the console; Vita3K's Vulkan backend
 * does not write guest memory back) and the name goes to shot.txt, which scripts/autotest.sh
 * polls to capture the Vita3K window from macOS. The screen is held for SHOT_HOLD frames. */
#define SHOT_HOLD 50

void autotest_after_frame(App *a)
{
	if (g_hold > 0) {
		if (--g_hold == 0)
			next();
		return;
	}
	if (g_wait != 0 || STEPS[g_step].act != A_SHOT)
		return;
	char path[160];
	snprintf(path, sizeof(path), OUT_DIR "/%s.bmp", STEPS[g_step].name);
	const int r = plat_screenshot(path);
	plat_write_file(OUT_DIR "/shot.txt", STEPS[g_step].name, strlen(STEPS[g_step].name));
	logf_("[SHOT] %s (screen %d)%s\n", STEPS[g_step].name, a->screen, r ? " (no framebuffer)" : "");
	g_hold = SHOT_HOLD;
}
#endif
