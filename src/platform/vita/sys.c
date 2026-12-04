/*  VitaPlugTV platform-vita: pad, clock, language, power, memory counters, files,
 *  logs, IME keyboard and screenshots. GPL-3.0-or-later.
 */
#include "../platform.h"

#include <malloc.h>
#include <png.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <psp2/apputil.h>
#include <psp2/common_dialog.h>
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/ime_dialog.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <psp2/rtc.h>
#include <psp2/system_param.h>
#include <psp2/touch.h>

/* ------------------------------------------------------------------ pad --- */

static int s_pad_init;

void plat_pad_read(PlatPad *p)
{
	if (!s_pad_init) {
		sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
		sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
		s_pad_init = 1;
	}
	SceCtrlData c;
	memset(&c, 0, sizeof(c));
	sceCtrlPeekBufferPositive(0, &c, 1);
	uint32_t h = 0;
	if (c.buttons & SCE_CTRL_UP) h |= PAD_UP;
	if (c.buttons & SCE_CTRL_DOWN) h |= PAD_DOWN;
	if (c.buttons & SCE_CTRL_LEFT) h |= PAD_LEFT;
	if (c.buttons & SCE_CTRL_RIGHT) h |= PAD_RIGHT;
	if (c.buttons & SCE_CTRL_CROSS) h |= PAD_CROSS;
	if (c.buttons & SCE_CTRL_CIRCLE) h |= PAD_CIRCLE;
	if (c.buttons & SCE_CTRL_SQUARE) h |= PAD_SQUARE;
	if (c.buttons & SCE_CTRL_TRIANGLE) h |= PAD_TRIANGLE;
	if (c.buttons & SCE_CTRL_LTRIGGER) h |= PAD_L;
	if (c.buttons & SCE_CTRL_RTRIGGER) h |= PAD_R;
	if (c.buttons & SCE_CTRL_START) h |= PAD_START;
	if (c.buttons & SCE_CTRL_SELECT) h |= PAD_SELECT;
	p->lx = (int)c.lx - 128;
	p->ly = (int)c.ly - 128;
	const int dz = 48;
	if (p->ly < -dz) h |= PAD_LS_UP;
	if (p->ly > dz) h |= PAD_LS_DOWN;
	if (p->lx < -dz) h |= PAD_LS_LEFT;
	if (p->lx > dz) h |= PAD_LS_RIGHT;
	p->held = h;

	SceTouchData t;
	memset(&t, 0, sizeof(t));
	p->touch = 0;
	if (sceTouchPeek(SCE_TOUCH_PORT_FRONT, &t, 1) >= 0 && t.reportNum > 0) {
		p->touch = 1;
		p->tx = t.report[0].x / 2;
		p->ty = t.report[0].y / 2;
	}
}

/* ---------------------------------------------------------------- system --- */

uint64_t plat_time_us(void)
{
	return (uint64_t)sceKernelGetProcessTimeWide();
}

void plat_local_time(int *y, int *mo, int *d, int *h, int *mi, int *s)
{
	SceDateTime t;
	memset(&t, 0, sizeof(t));
	sceRtcGetCurrentClockLocalTime(&t);
	*y = t.year; *mo = t.month; *d = t.day; *h = t.hour; *mi = t.minute; *s = t.second;
}

static int s_apputil;

static void apputil_init(void)
{
	if (s_apputil)
		return;
	SceAppUtilInitParam init;
	SceAppUtilBootParam boot;
	memset(&init, 0, sizeof(init));
	memset(&boot, 0, sizeof(boot));
	sceAppUtilInit(&init, &boot);
	SceCommonDialogConfigParam cfg;
	sceCommonDialogConfigParamInit(&cfg);
	sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG, (int *)&cfg.language);
	sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_ENTER_BUTTON, (int *)&cfg.enterButtonAssign);
	sceCommonDialogSetConfigParam(&cfg);
	s_apputil = 1;
}

int plat_language_is_french(void)
{
	apputil_init();
	int lang = 0;
	if (sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG, &lang) < 0)
		return 0;
	return lang == SCE_SYSTEM_PARAM_LANG_FRENCH;
}

int plat_cpu_mhz(void)
{
	return scePowerGetArmClockFrequency();
}

/* VitaPlugTV never changes the console clocks (stock ARM 333 / GPU 111): kept for API compatibility */
void plat_set_cpu_mhz(int mhz)
{
	(void)mhz;
}

void plat_clock_info(char *out, size_t n)
{
	snprintf(out, n, "ARM %d / bus %d / GPU %d MHz", scePowerGetArmClockFrequency(), scePowerGetBusClockFrequency(),
		scePowerGetGpuClockFrequency());
}

void plat_sleep_us(unsigned us)
{
	sceKernelDelayThread(us);
}

int plat_battery_percent(void)
{
	return scePowerGetBatteryLifePercent();
}

void plat_exit(void)
{
	sceKernelExitProcess(0);
}

/* allocation counters: the link wraps malloc/calloc/realloc (-Wl,--wrap=...) */
static volatile uint32_t s_allocs;
void *__real_malloc(size_t n);
void *__real_calloc(size_t n, size_t m);
void *__real_realloc(void *p, size_t n);
void *__wrap_malloc(size_t n) { s_allocs++; return __real_malloc(n); }
void *__wrap_calloc(size_t n, size_t m) { s_allocs++; return __real_calloc(n, m); }
void *__wrap_realloc(void *p, size_t n) { s_allocs++; return __real_realloc(p, n); }

uint32_t plat_alloc_count(void) { return s_allocs; }

size_t plat_heap_used(void)
{
	struct mallinfo mi = mallinfo();
	return (size_t)mi.uordblks;
}

/* ----------------------------------------------------------------- files --- */

int plat_mkdir(const char *path)
{
	const int r = sceIoMkdir(path, 0777);
	return (r >= 0 || r == (int)0x80010011) ? 0 : r;   /* SCE_ERROR_ERRNO_EEXIST */
}

int plat_file_exists(const char *path)
{
	SceIoStat st;
	return sceIoGetstat(path, &st) >= 0;
}

long long plat_file_mtime(const char *path)
{
	SceIoStat st;
	if (sceIoGetstat(path, &st) < 0)
		return -1;
	const SceDateTime *t = &st.st_mtime;
	return ((((((long long)t->year * 12 + t->month) * 31 + t->day) * 24 + t->hour) * 60 + t->minute) * 60 + t->second) * 1000000LL + t->microsecond;
}

long plat_file_size(const char *path)
{
	SceIoStat st;
	if (sceIoGetstat(path, &st) < 0)
		return -1;
	return (long)st.st_size;
}

int plat_list_dir(const char *path, int (*cb)(void *user, const char *name, int is_dir), void *user)
{
	const SceUID d = sceIoDopen(path);
	if (d < 0)
		return -1;
	int n = 0;
	SceIoDirent e;
	for (;;) {
		memset(&e, 0, sizeof(e));
		if (sceIoDread(d, &e) <= 0)
			break;
		if (e.d_name[0] == '.')
			continue;
		n++;
		if (cb && cb(user, e.d_name, SCE_S_ISDIR(e.d_stat.st_mode)))
			break;
	}
	sceIoDclose(d);
	return n;
}

void *plat_read_file(const char *path, size_t *size)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	const long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (n < 0) {
		fclose(f);
		return NULL;
	}
	char *buf = (char *)malloc((size_t)n + 1);
	if (buf && fread(buf, 1, (size_t)n, f) != (size_t)n) {
		free(buf);
		buf = NULL;
	}
	fclose(f);
	if (buf) {
		buf[n] = 0;
		if (size)
			*size = (size_t)n;
	}
	return buf;
}

int plat_write_file(const char *path, const void *data, size_t size)
{
	sceIoRemove(path);   /* Vita3K does not truncate an existing file opened for writing */
	FILE *f = fopen(path, "wb");
	if (!f)
		return -1;
	const size_t w = fwrite(data, 1, size, f);
	fclose(f);
	return w == size ? 0 : -1;
}

int plat_write_png(const char *path, const void *rgba, int w, int h)
{
	sceIoRemove(path);
	FILE *f = fopen(path, "wb");
	if (!f)
		return -1;
	png_structp p = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
	png_infop info = p ? png_create_info_struct(p) : NULL;
	if (!p || !info || setjmp(png_jmpbuf(p))) {
		png_destroy_write_struct(&p, &info);
		fclose(f);
		sceIoRemove(path);
		return -1;
	}
	png_init_io(p, f);
	png_set_IHDR(p, info, (png_uint_32)w, (png_uint_32)h, 8, PNG_COLOR_TYPE_RGBA, PNG_INTERLACE_NONE,
		PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
	png_write_info(p, info);
	const uint8_t *row = (const uint8_t *)rgba;
	for (int y = 0; y < h; y++)
		png_write_row(p, (png_const_bytep)(row + (size_t)y * w * 4));
	png_write_end(p, NULL);
	png_destroy_write_struct(&p, &info);
	fclose(f);
	return 0;
}

/* ------------------------------------------------------------------ logs --- */

static FILE *s_log;
static int s_log_level = LOG_ERROR;

void plat_log_open(const char *path)
{
	if (s_log)
		fclose(s_log);
	sceIoRemove(path);
	s_log = fopen(path, "w");
}

void plat_log_level(int level) { s_log_level = level; }

void plat_log(int level, const char *fmt, ...)
{
	if (!s_log || level > s_log_level)
		return;
	const uint64_t us = plat_time_us();
	fprintf(s_log, "[%7.3f] %s ", (double)us / 1e6, level == LOG_ERROR ? "ERR " : level == LOG_INFO ? "INFO" : "DBG ");
	va_list ap;
	va_start(ap, fmt);
	vfprintf(s_log, fmt, ap);
	va_end(ap);
	fputc('\n', s_log);
	fflush(s_log);
}

/* -------------------------------------------------------------------- IME --- */

static int s_ime_open;
static uint16_t s_ime_title[64];
static uint16_t s_ime_initial[128];
static uint16_t s_ime_text[SCE_IME_DIALOG_MAX_TEXT_LENGTH + 1];

int plat_ime_active(void) { return s_ime_open; }

static void utf8_to_utf16(const char *s, uint16_t *out, size_t max)
{
	size_t n = 0;
	const unsigned char *u = (const unsigned char *)s;
	while (*u && n + 1 < max) {
		unsigned cp;
		if (u[0] < 0x80) { cp = u[0]; u += 1; }
		else if ((u[0] & 0xe0) == 0xc0 && u[1]) { cp = ((u[0] & 0x1f) << 6) | (u[1] & 0x3f); u += 2; }
		else if ((u[0] & 0xf0) == 0xe0 && u[1] && u[2]) { cp = ((u[0] & 0x0f) << 12) | ((u[1] & 0x3f) << 6) | (u[2] & 0x3f); u += 3; }
		else { cp = '?'; u += 1; }
		out[n++] = (uint16_t)cp;
	}
	out[n] = 0;
}

static void utf16_to_utf8(const uint16_t *s, char *out, size_t max)
{
	size_t n = 0;
	for (; *s && n + 4 < max; s++) {
		const unsigned c = *s;
		if (c < 0x80) out[n++] = (char)c;
		else if (c < 0x800) { out[n++] = (char)(0xc0 | (c >> 6)); out[n++] = (char)(0x80 | (c & 0x3f)); }
		else { out[n++] = (char)(0xe0 | (c >> 12)); out[n++] = (char)(0x80 | ((c >> 6) & 0x3f)); out[n++] = (char)(0x80 | (c & 0x3f)); }
	}
	out[n] = 0;
}

int plat_ime_begin(const char *title, const char *initial)
{
	apputil_init();
	if (s_ime_open)
		return -1;
	utf8_to_utf16(title, s_ime_title, 64);
	utf8_to_utf16(initial ? initial : "", s_ime_initial, 128);
	memset(s_ime_text, 0, sizeof(s_ime_text));
	SceImeDialogParam p;
	sceImeDialogParamInit(&p);
	p.supportedLanguages = 0;
	p.languagesForced = SCE_FALSE;
	p.type = SCE_IME_TYPE_DEFAULT;
	p.option = 0;
	p.textBoxMode = SCE_IME_DIALOG_TEXTBOX_MODE_DEFAULT;
	p.title = s_ime_title;
	p.maxTextLength = 40;
	p.initialText = s_ime_initial;
	p.inputTextBuffer = s_ime_text;
	if (sceImeDialogInit(&p) < 0)
		return -1;
	s_ime_open = 1;
	return 0;
}

int plat_ime_poll(char *out, size_t out_size)
{
	if (!s_ime_open)
		return -1;
	if (sceImeDialogGetStatus() != SCE_COMMON_DIALOG_STATUS_FINISHED)
		return 0;
	SceImeDialogResult r;
	memset(&r, 0, sizeof(r));
	sceImeDialogGetResult(&r);
	sceImeDialogTerm();
	s_ime_open = 0;
	if (r.button == SCE_IME_DIALOG_BUTTON_ENTER) {
		utf16_to_utf8(s_ime_text, out, out_size);
		return 1;
	}
	return -1;
}

/* ------------------------------------------------------------ screenshot --- */

/* writes the displayed framebuffer as a 24-bit BMP (autotest) */
int plat_screenshot(const char *path)
{
	SceDisplayFrameBuf fb;
	memset(&fb, 0, sizeof(fb));
	fb.size = sizeof(fb);
	if (sceDisplayGetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME) < 0 || !fb.base)
		return -1;
	FILE *f = fopen(path, "wb");
	if (!f)
		return -1;
	const int w = fb.width, h = fb.height, row = w * 3, pad = (4 - row % 4) % 4;
	const unsigned size = 54 + (unsigned)(row + pad) * h;
	unsigned char hd[54] = { 'B', 'M' };
	#define LE32(o, v) do { hd[o] = (v) & 0xff; hd[o+1] = ((v) >> 8) & 0xff; hd[o+2] = ((v) >> 16) & 0xff; hd[o+3] = ((v) >> 24) & 0xff; } while (0)
	LE32(2, size); LE32(10, 54); LE32(14, 40); LE32(18, w); LE32(22, h);
	hd[26] = 1; hd[28] = 24; LE32(34, (unsigned)(row + pad) * h);
	fwrite(hd, 1, 54, f);
	static unsigned char line[960 * 3 + 4];
	const uint32_t *px = (const uint32_t *)fb.base;
	for (int y = h - 1; y >= 0; y--) {
		for (int x = 0; x < w; x++) {
			const uint32_t p = px[y * fb.pitch + x];
			line[x * 3 + 0] = (p >> 16) & 0xff;
			line[x * 3 + 1] = (p >> 8) & 0xff;
			line[x * 3 + 2] = p & 0xff;
		}
		memset(line + row, 0, (size_t)pad);
		fwrite(line, 1, (size_t)(row + pad), f);
	}
	fclose(f);
	return 0;
}

/* ---------------------------------------------------------------- worker --- */

struct PlatWorker {
	SceUID thread, go, done;
	void (*fn)(void *arg);
	void *arg;
	volatile int busy, quit;
	int pending;               /* main thread: kicked, completion not consumed yet */
};

static int worker_main(SceSize args, void *argp)
{
	PlatWorker *w = *(PlatWorker **)argp;
	(void)args;
	for (;;) {
		sceKernelWaitSema(w->go, 1, NULL);
		if (w->quit)
			break;
		w->fn(w->arg);
		__atomic_store_n(&w->busy, 0, __ATOMIC_RELEASE);
		sceKernelSignalSema(w->done, 1);
	}
	return 0;
}

PlatWorker *plat_worker_start_stack(const char *name, int core, int stack, void (*fn)(void *arg), void *arg)
{
	PlatWorker *w = (PlatWorker *)calloc(1, sizeof(PlatWorker));
	if (!w)
		return NULL;
	w->fn = fn;
	w->arg = arg;
	w->go = sceKernelCreateSema("vptv_go", 0, 0, 1, NULL);
	w->done = sceKernelCreateSema("vptv_done", 0, 0, 1, NULL);
	/* the main thread (emulation + display) stays on core 0 */
	w->thread = sceKernelCreateThread(name, worker_main, core == 0 ? 0x10000110 : 0x10000100, stack, 0,
		core == 0 ? SCE_KERNEL_CPU_MASK_USER_0 : core == 2 ? SCE_KERNEL_CPU_MASK_USER_2 : SCE_KERNEL_CPU_MASK_USER_1, NULL);
	if (w->go < 0 || w->done < 0 || w->thread < 0) {
		plat_log(LOG_ERROR, "worker %s: cannot start (%08x)", name, (unsigned)w->thread);
		free(w);
		return NULL;
	}
	sceKernelStartThread(w->thread, sizeof(w), &w);
	plat_log(LOG_INFO, "worker %s started on core %d", name, core);
	return w;
}

PlatWorker *plat_worker_start(const char *name, int core, void (*fn)(void *arg), void *arg)
{
	return plat_worker_start_stack(name, core, 0x10000, fn, arg);
}

void plat_worker_kick(PlatWorker *w)
{
	__atomic_store_n(&w->busy, 1, __ATOMIC_RELEASE);
	w->pending = 1;
	sceKernelSignalSema(w->go, 1);
}

int plat_worker_busy(const PlatWorker *w) { return __atomic_load_n(&w->busy, __ATOMIC_ACQUIRE); }

void plat_worker_wait(PlatWorker *w)
{
	if (w->pending) {   /* exactly one completion per kick */
		sceKernelWaitSema(w->done, 1, NULL);
		w->pending = 0;
	}
}

void plat_worker_stop(PlatWorker *w)
{
	if (!w)
		return;
	plat_worker_wait(w);
	w->quit = 1;
	sceKernelSignalSema(w->go, 1);
	sceKernelWaitThreadEnd(w->thread, NULL, NULL);
	sceKernelDeleteThread(w->thread);
	sceKernelDeleteSema(w->go);
	sceKernelDeleteSema(w->done);
	free(w);
}
