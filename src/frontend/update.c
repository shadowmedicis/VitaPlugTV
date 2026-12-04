/*  VitaPlugTV frontend: updates from the GitHub releases - see update.h. GPL-3.0-or-later. */
#include "update.h"
#include "update_release.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define API_URL     "https://api.github.com/repos/" UPDATE_REPO "/releases/latest"
#define UPD_DIR     VPTV_DATA "/update"
#define USER_AGENT  "VitaPlugTV/" APP_VERSION   /* product only: nothing about the user */
/* test builds (-DVPTV_UPDATE_TEST_VERSION=0.9.0) pretend to be older to try the whole update */
#ifdef VPTV_UPDATE_TEST_VERSION
#define RUNNING_VERSION VPTV_UPDATE_TEST_VERSION
#else
#define RUNNING_VERSION APP_VERSION
#endif

typedef enum {
	U_IDLE = 0,
	U_CHECKING,      /* worker: release information */
	U_AVAILABLE,     /* window: new version, notes, Update / Later / Skip */
	U_LATEST,        /* window (manual check): up to date */
	U_DOWNLOADING,   /* worker: checksum + VPK */
	U_INSTALLING,    /* worker: verify, unpack, updater app */
	U_READY,         /* window: restarting */
	U_ERROR          /* window: message */
} UState;

enum { JOB_NONE, JOB_CHECK, JOB_DOWNLOAD };

static struct {
	UState state;
	int manual, shown;
	int focus;                 /* buttons of the window */
	int auto_done;             /* the automatic check ran this session */
	UpdateRelease rel;
	char sha256[65];
	float scroll, scroll_max;
	char error[200];
	uint64_t ready_at;
	/* worker */
	PlatWorker *w;
	PlatJob job;
	int job_kind;
	volatile int job_result;
	int job_running;
} U;

static int do_check(void)
{
	void *buf = NULL;
	size_t n = 0;
	const int r = plat_net_get(API_URL, USER_AGENT, NULL, &buf, &n, &U.job);
	if (r != 0)
		return -1;
	update_release_free(&U.rel);
	const int p = update_parse_release((const char *)buf, &U.rel);
	free(buf);
	if (p != 0)
		snprintf(U.job.error, sizeof(U.job.error), "%s", "no release information");
	return p;
}

static int do_download(void)
{
	if (!U.rel.vpk_url[0] || !U.rel.sha_url[0]) {
		snprintf(U.job.error, sizeof(U.job.error), "%s", "this release has no VPK and checksum to install");
		return -1;
	}
	/* checksum first ("<64 hex>  VitaPlugTV-x.y.z.vpk") */
	void *buf = NULL;
	size_t n = 0;
	if (plat_net_get(U.rel.sha_url, USER_AGENT, NULL, &buf, &n, &U.job) != 0)
		return -1;
	const int bad = update_parse_sha256((const char *)buf, n, U.sha256);
	free(buf);
	if (bad) {
		snprintf(U.job.error, sizeof(U.job.error), "%s", "unreadable checksum file");
		return -1;
	}
	plat_mkdir(UPD_DIR);
	char path[256];
	snprintf(path, sizeof(path), "%s/%s", UPD_DIR, U.rel.vpk_name);
	U.job.done = U.job.total = 0;
	if (plat_net_get(U.rel.vpk_url, USER_AGENT, path, NULL, NULL, &U.job) != 0)
		return -1;
	U.state = U_INSTALLING;   /* read by the UI thread: label only */
	U.job.done = U.job.total = 0;
	return plat_update_prepare(path, U.sha256, &U.job);
}

static void worker(void *arg)
{
	(void)arg;
	U.job_result = U.job_kind == JOB_CHECK ? do_check() : do_download();
}

static void start_job(int kind)
{
	if (!U.w)
		U.w = plat_worker_start_stack("vptv_update", 1, 256 * 1024, worker, NULL);   /* TLS needs a deep stack */
	if (!U.w) {
		U.state = U_ERROR;
		snprintf(U.error, sizeof(U.error), "%s", "cannot start the update thread");
		U.shown = 1;
		return;
	}
	memset(&U.job, 0, sizeof(U.job));
	U.job_kind = kind;
	U.job_running = 1;
	plat_worker_kick(U.w);
}

/* ------------------------------------------------------------------- API --- */

void update_init(App *a)
{
	char err[160];
	const int r = plat_update_cleanup(err, sizeof(err));
	if (r > 0)
		app_toast(a, 0, "%s %s", T("VitaPlugTV a \xc3\xa9t\xc3\xa9 mis \xc3\xa0 jour :", "VitaPlugTV was updated:"), APP_VERSION);
	else if (r < 0)
		app_toast(a, 1, "%s (%s)", T("La mise \xc3\xa0 jour n'a pas abouti", "The update did not complete"), err);
	if (r != 0)
		a->toast_until += 4000000;   /* still visible once the splash screen is over */
}

void update_check(App *a, int manual)
{
	(void)a;
	if (U.job_running || U.state == U_DOWNLOADING || U.state == U_INSTALLING || U.state == U_READY)
		return;
	U.manual = manual;
	U.auto_done = 1;
	if (!plat_update_supported())
		return;
	if (!plat_net_connected()) {
		if (manual) {
			U.state = U_ERROR;
			snprintf(U.error, sizeof(U.error), "%s", T("Pas de connexion Wi-Fi.", "No Wi-Fi connection."));
			U.shown = 1;
		}
		return;
	}
	U.state = U_CHECKING;
	U.shown = manual;
	start_job(JOB_CHECK);
}

int update_modal(const App *a)
{
	return U.shown && a->screen != SCR_PLAY && a->screen != SCR_SPLASH;
}

void update_tick(App *a)
{
#ifndef VPTV_AUTOTEST   /* the self-test build never goes online */
	/* automatic check, once, when the home screen is up (never in game) */
	if (!U.auto_done && a->cfg.update_auto && a->screen == SCR_HOME && a->frame > 30)
		update_check(a, 0);
#endif

	if (!U.job_running || plat_worker_busy(U.w))
		return;
	plat_worker_wait(U.w);
	U.job_running = 0;
	const int r = U.job_result;
	if (U.job.cancel) {   /* cancelled from the window: close quietly */
		U.state = U_IDLE;
		U.shown = 0;
		return;
	}
	if (U.job_kind == JOB_CHECK) {
		if (r != 0) {
			plat_log(LOG_ERROR, "update check: %s", U.job.error);
			if (U.manual) {
				U.state = U_ERROR;
				snprintf(U.error, sizeof(U.error), "%s", U.job.error);
				U.shown = 1;
			} else {
				U.state = U_IDLE;
			}
			return;
		}
		const int newer = update_version_cmp(U.rel.version, RUNNING_VERSION) > 0;
		plat_log(LOG_INFO, "update check: latest %s, running %s", U.rel.version, RUNNING_VERSION);
		if (newer && (U.manual || strcmp(a->cfg.update_skip, U.rel.version) != 0)) {
			U.state = U_AVAILABLE;
			U.focus = 0;
			U.scroll = 0;
			U.shown = 1;
		} else if (U.manual) {
			U.state = U_LATEST;
			U.shown = 1;
		} else {
			U.state = U_IDLE;
		}
	} else {
		if (r != 0) {
			U.state = U_ERROR;
			snprintf(U.error, sizeof(U.error), "%s", U.job.error);
			U.shown = 1;
		} else {
			U.state = U_READY;
			U.ready_at = plat_time_us() + 2000000;
		}
	}
}

void update_shutdown(void)
{
	if (U.w) {
		U.job.cancel = 1;
		plat_worker_stop(U.w);
		U.w = NULL;
	}
	update_release_free(&U.rel);
}

/* ---------------------------------------------------------------- window --- */

#define WX 150
#define WY 62
#define WW 660
#define WH 420

static void bar(float x, float y, float w, uint64_t done, uint64_t total, uint32_t frame)
{
	gfx_rrect(x, y, w, 10, 5, HEX(0x26346C));
	if (total > 0) {
		const float f = done >= total ? 1.0f : (float)done / (float)total;
		gfx_rrect(x, y, w * f > 10 ? w * f : 10, 10, 5, C_ORANGE);
	} else {   /* size unknown: a moving segment */
		const float t = (float)(frame % 90) / 90.0f;
		gfx_rrect(x + (w - 80) * t, y, 80, 10, 5, C_ORANGE);
	}
}

static void mb(char *out, size_t n, uint64_t done, uint64_t total)
{
	if (total)
		snprintf(out, n, "%.1f / %.1f MB", done / 1048576.0, total / 1048576.0);
	else
		snprintf(out, n, "%.1f MB", done / 1048576.0);
}

static void finish_now(App *a)
{
	cfg_save(&a->cfg);
	plat_log(LOG_INFO, "update: restarting into %s", U.rel.version);
	if (plat_update_finish(&U.job) != 0) {   /* returns only on failure */
		U.state = U_ERROR;
		snprintf(U.error, sizeof(U.error), "%s", U.job.error);
	}
}

void update_draw(App *a)
{
	const uint32_t k = a->keys;
	gfx_rect(0, 0, SCREEN_W, SCREEN_H, HEXA(0x050A1E, 0xC8));
	gfx_rrect(WX, WY, WW, WH, 18, C_PANEL);
	gfx_rrect_outline(WX, WY, WW, WH, 18, 1.5f, C_PANEL_LINE);
	ui_logo_icon(WX + 26, WY + 24, 40, C_TEXT, 1);
	char line[200];
	const float tx = WX + 84;
	Hint hints[3];
	int nh = 0;

	switch (U.state) {
	case U_CHECKING:
		gfx_text(FONT_BOLD, TS(22), tx, WY + 26, C_TEXT, T("Recherche de mise \xc3\xa0 jour", "Checking for updates"));
		ui_spinner(WX + WW / 2, WY + WH / 2, 22, C_ORANGE, a->frame);
		gfx_text_center(FONT_MEDIUM, TS(16), WX + WW / 2, WY + WH / 2 + 40, C_TEXT2, "github.com/" UPDATE_REPO);
		if (k & K_BACK) {
			U.job.cancel = 1;
			U.shown = 0;
		}
		hints[nh++] = (Hint){ GLYPH_CIRCLE, T("Annuler", "Cancel") };
		break;

	case U_AVAILABLE: {
		gfx_text(FONT_BOLD, TS(22), tx, WY + 20, C_TEXT, T("Mise \xc3\xa0 jour disponible", "Update available"));
		snprintf(line, sizeof(line), "VitaPlugTV %s  \xc2\xb7  %s %s", U.rel.version, T("version install\xc3\xa9" "e", "installed version"), RUNNING_VERSION);
		gfx_text(FONT_MEDIUM, TS(16), tx, WY + 50, C_ORANGE, line);
		/* release notes, scrollable */
		const float nx = WX + 24, ny = WY + 86, nw = WW - 48, nhh = 236;
		gfx_rrect(nx, ny, nw, nhh, 10, HEX(0x0B1434));
		if (k & K_UP) U.scroll -= 46;
		if (k & K_DOWN) U.scroll += 46;
		if (ui_touch.dragging && ui_touch.x > nx && ui_touch.x < nx + nw && ui_touch.sy > ny && ui_touch.sy < ny + nhh)
			U.scroll -= ui_touch.dy;
		const char *notes = U.rel.notes && U.rel.notes[0] ? U.rel.notes : T("Pas de notes de version.", "No release notes.");
		const int th = gfx_text_wrap(FONT_MEDIUM, TS(15), 0, 0, nw - 32, 22, 0, notes, 0);
		U.scroll_max = th > nhh - 24 ? th - (nhh - 24) : 0;
		if (U.scroll > U.scroll_max) U.scroll = U.scroll_max;
		if (U.scroll < 0) U.scroll = 0;
		gfx_clip((int)nx, (int)ny + 6, (int)nw, (int)nhh - 12);
		gfx_text_wrap(FONT_MEDIUM, TS(15), nx + 16, ny + 12 - U.scroll, nw - 32, 22, C_TEXT2, notes, 1);
		gfx_clip_off();
		if (U.scroll_max > 0) {   /* scroll bar */
			const float vis = nhh / (float)(th + 24);
			const float bh = (nhh - 16) * (vis < 1 ? vis : 1);
			gfx_rrect(nx + nw - 8, ny + 8 + (nhh - 16 - bh) * (U.scroll / U.scroll_max), 4, bh, 2, C_DIM);
		}
		/* buttons */
		const char *labels[3] = { T("Mettre \xc3\xa0 jour", "Update"), T("Plus tard", "Later"), T("Ignorer cette version", "Skip this version") };
		const float by = WY + WH - 70, bw[3] = { 200, 160, 236 };
		float bx = WX + 24;
		if (k & K_LEFT) U.focus = (U.focus + 2) % 3;
		if (k & K_RIGHT) U.focus = (U.focus + 1) % 3;
		int chosen = (k & K_OK) ? U.focus : (k & K_BACK) ? 1 : -1;
		for (int i = 0; i < 3; i++) {
			if (ui_tap(bx, by, bw[i], 46))
				chosen = i;
			ui_button(bx, by, bw[i], 46, labels[i], i == 0, U.focus == i, 0);
			bx += bw[i] + 12;
		}
		if (chosen >= 0)
			plat_log(LOG_INFO, "update: choice %d for %s (keys %04x, touch %d)", chosen, U.rel.version, (unsigned)k, ui_touch.tap);
		if (chosen == 0) {
			U.state = U_DOWNLOADING;
			start_job(JOB_DOWNLOAD);
		} else if (chosen == 1) {
			U.shown = 0;
			U.state = U_IDLE;
		} else if (chosen == 2) {
			snprintf(a->cfg.update_skip, sizeof(a->cfg.update_skip), "%s", U.rel.version);
			cfg_save(&a->cfg);
			U.shown = 0;
			U.state = U_IDLE;
		}
		hints[nh++] = (Hint){ GLYPH_DPAD, T("Notes / choix", "Notes / choice") };
		hints[nh++] = (Hint){ GLYPH_CROSS, T("Valider", "Select") };
		hints[nh++] = (Hint){ GLYPH_CIRCLE, T("Plus tard", "Later") };
		break;
	}

	case U_DOWNLOADING:
	case U_INSTALLING: {
		const int dl = U.state == U_DOWNLOADING;
		gfx_text(FONT_BOLD, TS(22), tx, WY + 26, C_TEXT, dl ? T("T\xc3\xa9l\xc3\xa9" "chargement", "Downloading") : T("Installation", "Installing"));
		snprintf(line, sizeof(line), "VitaPlugTV %s", U.rel.version);
		gfx_text(FONT_MEDIUM, TS(16), tx, WY + 56, C_ORANGE, line);
		bar(WX + 60, WY + 200, WW - 120, U.job.done, U.job.total, a->frame);
		if (dl)
			mb(line, sizeof(line), U.job.done, U.job.total);
		else
			snprintf(line, sizeof(line), "%s", T("V\xc3\xa9rification et pr\xc3\xa9paration du paquet\xe2\x80\xa6", "Checking and preparing the package\xe2\x80\xa6"));
		gfx_text_center(FONT_MEDIUM, TS(16), WX + WW / 2, WY + 226, C_TEXT2, line);
		gfx_text_wrap(FONT_MEDIUM, TS(15), WX + 60, WY + 290, WW - 120, 22, C_MUTED,
			T("Ne quittez pas l'application. Vos jeux, sauvegardes et param\xc3\xa8tres sont conserv\xc3\xa9s.",
			  "Do not quit the app. Your games, saves and settings are kept."), 1);
		if (dl) {
			if (k & K_BACK)
				U.job.cancel = 1;
			hints[nh++] = (Hint){ GLYPH_CIRCLE, T("Annuler", "Cancel") };
		}
		break;
	}

	case U_READY:
		gfx_text(FONT_BOLD, TS(22), tx, WY + 26, C_TEXT, T("Mise \xc3\xa0 jour pr\xc3\xaate", "Update ready"));
		gfx_text_wrap(FONT_MEDIUM, TS(17), WX + 60, WY + 170, WW - 120, 26, C_TEXT2,
			T("VitaPlugTV va red\xc3\xa9marrer pour installer la nouvelle version.",
			  "VitaPlugTV will restart to install the new version."), 1);
		ui_spinner(WX + WW / 2, WY + 290, 18, C_ORANGE, a->frame);
		if ((k & K_OK) || plat_time_us() >= U.ready_at)
			finish_now(a);
		hints[nh++] = (Hint){ GLYPH_CROSS, T("Red\xc3\xa9marrer", "Restart") };
		break;

	case U_LATEST:
		gfx_text(FONT_BOLD, TS(22), tx, WY + 26, C_TEXT, T("Aucune mise \xc3\xa0 jour", "No update"));
		snprintf(line, sizeof(line), "%s (%s).", T("VitaPlugTV est \xc3\xa0 jour", "VitaPlugTV is up to date"), APP_VERSION);
		gfx_text_center(FONT_MEDIUM, TS(18), WX + WW / 2, WY + 190, C_TEXT2, line);
		if (k & (K_OK | K_BACK))
			U.shown = 0;
		hints[nh++] = (Hint){ GLYPH_CROSS, "OK" };
		break;

	case U_ERROR:
	default:
		gfx_text(FONT_BOLD, TS(22), tx, WY + 26, C_TEXT, T("Mise \xc3\xa0 jour impossible", "Update failed"));
		ui_icon_warning(WX + WW / 2, WY + 150, 26, C_YELLOW);
		gfx_text_wrap(FONT_MEDIUM, TS(16), WX + 60, WY + 200, WW - 120, 24, C_TEXT2, U.error[0] ? U.error : "?", 1);
		if (k & (K_OK | K_BACK)) {
			U.shown = 0;
			U.state = U_IDLE;
		}
		hints[nh++] = (Hint){ GLYPH_CROSS, "OK" };
		break;
	}
	gfx_rect(0, 500, SCREEN_W, SCREEN_H - 500, C_BG_DEEP);   /* the hints of the screen below must not show through */
	ui_footer(hints, nh);
}
