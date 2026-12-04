/*  VitaPlugTV platform-vita: package installer helpers - see promote.h.
 *  Adapted from VitaShell (TheFloW, GPL-3.0-or-later). GPL-3.0-or-later.
 */
#include "promote.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <psp2/appmgr.h>
#include <psp2/promoterutil.h>
#include <psp2/sysmodule.h>

static int load_paf(void)
{
	static uint32_t argp[] = { 0x180000, -1, -1, 1, -1, -1 };
	int result = -1;
	SceSysmoduleOpt opt;
	opt.flags = sizeof(opt);
	opt.result = &result;
	opt.unused[0] = -1;
	opt.unused[1] = -1;
	return sceSysmoduleLoadModuleInternalWithArg(SCE_SYSMODULE_INTERNAL_PAF, sizeof(argp), argp, &opt);
}

static void unload_paf(void)
{
	SceSysmoduleOpt opt;
	memset(&opt, 0, sizeof(opt));
	sceSysmoduleUnloadModuleInternalWithArg(SCE_SYSMODULE_INTERNAL_PAF, 0, NULL, &opt);
}

static int promoter_begin(void)
{
	int r = load_paf();
	if (r < 0)
		return r;
	r = sceSysmoduleLoadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
	if (r < 0) {
		unload_paf();
		return r;
	}
	r = scePromoterUtilityInit();
	if (r < 0) {
		sceSysmoduleUnloadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
		unload_paf();
	}
	return r;
}

static void promoter_end(void)
{
	scePromoterUtilityExit();
	sceSysmoduleUnloadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
	unload_paf();
}

int promote_pkg(const char *dir)
{
	int r = promoter_begin();
	if (r < 0)
		return r;
	r = scePromoterUtilityPromotePkgWithRif(dir, 1);
	promoter_end();
	return r;
}

int promote_delete(const char *title_id)
{
	int r = promoter_begin();
	if (r < 0)
		return r;
	r = scePromoterUtilityDeletePkg(title_id);
	promoter_end();
	return r;
}

int promote_exists(const char *title_id)
{
	int r = promoter_begin();
	if (r < 0)
		return r;
	int res = -1;
	const int ret = scePromoterUtilityCheckExist(title_id, &res);
	promoter_end();
	return ret >= 0 ? 1 : 0;
}

/* param.sfo: "\0PSF" header, entries of 16 bytes (key offset, format, length, max, data offset) */
int sfo_string(const char *sfo_path, const char *key, char *out, size_t out_size)
{
	FILE *f = fopen(sfo_path, "rb");
	if (!f)
		return -1;
	uint8_t buf[4096];
	const size_t n = fread(buf, 1, sizeof(buf), f);
	fclose(f);
	if (n < 20 || memcmp(buf, "\0PSF", 4))
		return -1;
	const uint32_t keys = buf[8] | buf[9] << 8 | buf[10] << 16 | (uint32_t)buf[11] << 24;
	const uint32_t vals = buf[12] | buf[13] << 8 | buf[14] << 16 | (uint32_t)buf[15] << 24;
	const uint32_t count = buf[16] | buf[17] << 8 | buf[18] << 16 | (uint32_t)buf[19] << 24;
	for (uint32_t i = 0; i < count && 20 + i * 16 + 16 <= n; i++) {
		const uint8_t *e = buf + 20 + i * 16;
		const uint32_t koff = keys + (e[0] | e[1] << 8);
		const uint32_t len = e[4] | e[5] << 8 | e[6] << 16 | (uint32_t)e[7] << 24;
		const uint32_t doff = vals + (e[12] | e[13] << 8 | e[14] << 16 | (uint32_t)e[15] << 24);
		if (koff >= n || doff + len > n || len == 0)
			continue;
		if (strncmp((const char *)buf + koff, key, n - koff))
			continue;
		const size_t l = len < out_size ? len : out_size - 1;
		memcpy(out, buf + doff, l);
		out[l] = 0;
		return 0;
	}
	return -1;
}

int launch_app(const char *title_id)
{
	char uri[48];
	snprintf(uri, sizeof(uri), "psgm:play?titleid=%s", title_id);
	return sceAppMgrLaunchAppByUri(0xFFFFF, uri);
}
