/*  VitaPlugTV platform-vita: HTTPS downloads (libcurl + OpenSSL, CA list shipped in the VPK)
 *  and self-update through the console's package installer (promote.c + the updater app).
 *  The head.bin template and its keyed digest come from VitaShell (TheFloW, GPL-3.0-or-later).
 *  GPL-3.0-or-later.
 */
#include "../platform.h"
#include "promote.h"
#include "../../../third_party/rebox/zip.h"

#include <curl/curl.h>
#include <openssl/evp.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/sysmodule.h>

#ifndef VPTV_TITLE_ID
#define VPTV_TITLE_ID "VPTV00001"
#endif
#define CA_FILE      "app0:assets/cacert.pem"
#define HEAD_TEMPLATE "app0:assets/update/head.bin"
#define UPD_DIR      VPTV_DATA "/update"
#define PENDING_FILE UPD_DIR "/pending.txt"
#define RESULT_FILE  UPD_DIR "/result.txt"
#define NET_MEM      (1024 * 1024)

static void fail(PlatJob *job, const char *fmt, const char *arg)
{
	if (job) {
		snprintf(job->error, sizeof(job->error), fmt, arg ? arg : "");
		plat_log(LOG_ERROR, "update: %s", job->error);
	}
}

/* ----------------------------------------------------------------- network --- */

/* inet_pton (newlib -> sceNetInetPton) said "yes" to host names in Vita3K, so libcurl took
 * "api.github.com" for an IP address and checked the certificate against an IP: refused.
 * Linked with --wrap=inet_pton: names are never addresses. */
int __real_inet_pton(int af, const char *src, void *dst);
int __wrap_inet_pton(int af, const char *src, void *dst)
{
	if (af == 2) {   /* AF_INET: strict dotted quad */
		uint8_t out[4];
		const char *p = src;
		for (int i = 0; i < 4; i++) {
			unsigned v = 0;
			int digits = 0;
			while (*p >= '0' && *p <= '9' && digits < 4) {
				v = v * 10 + (unsigned)(*p++ - '0');
				digits++;
			}
			if (!digits || v > 255 || (i < 3 && *p++ != '.'))
				return 0;
			out[i] = (uint8_t)v;
		}
		if (*p)
			return 0;
		memcpy(dst, out, 4);
		return 1;
	}
	if (!strchr(src, ':'))   /* AF_INET6 needs colons */
		return 0;
	return __real_inet_pton(af, src, dst);
}

static int s_net;

static int net_init(void)
{
	if (s_net)
		return s_net > 0 ? 0 : -1;
	s_net = -1;
	if (sceSysmoduleIsLoaded(SCE_SYSMODULE_NET) != SCE_SYSMODULE_LOADED)
		sceSysmoduleLoadModule(SCE_SYSMODULE_NET);
	static void *mem;
	if (!mem)
		mem = malloc(NET_MEM);
	SceNetInitParam p;
	p.memory = mem;
	p.size = NET_MEM;
	p.flags = 0;
	const int r = sceNetInit(&p);
	if (r < 0 && (unsigned)r != 0x80410110u) {   /* SCE_NET_ERROR_EBUSY: already initialised */
		plat_log(LOG_ERROR, "net: sceNetInit %08x", (unsigned)r);
		return -1;
	}
	sceNetCtlInit();
	if (curl_global_init(CURL_GLOBAL_ALL) != CURLE_OK)
		return -1;
	s_net = 1;
	return 0;
}

int plat_net_connected(void)
{
	if (net_init() != 0)
		return 0;
	int state = 0;
	return sceNetCtlInetGetState(&state) >= 0 && state == SCE_NETCTL_STATE_CONNECTED;
}

typedef struct {
	FILE *f;
	char *buf;
	size_t len, cap;
	PlatJob *job;
} Sink;

static size_t on_data(char *data, size_t size, size_t n, void *user)
{
	Sink *s = (Sink *)user;
	const size_t len = size * n;
	if (s->f)
		return fwrite(data, 1, len, s->f);
	if (s->len + len + 1 > s->cap) {
		size_t cap = s->cap ? s->cap * 2 : 16384;
		while (cap < s->len + len + 1)
			cap *= 2;
		if (cap > 8u * 1024 * 1024)   /* API answers are small: refuse anything huge in memory */
			return 0;
		char *nb = (char *)realloc(s->buf, cap);
		if (!nb)
			return 0;
		s->buf = nb;
		s->cap = cap;
	}
	memcpy(s->buf + s->len, data, len);
	s->len += len;
	s->buf[s->len] = 0;
	return len;
}

static int on_progress(void *user, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow)
{
	PlatJob *job = (PlatJob *)user;
	(void)ultotal;
	(void)ulnow;
	if (job) {
		job->total = (uint64_t)dltotal;
		job->done = (uint64_t)dlnow;
		sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);   /* no sleep while downloading */
		return job->cancel ? 1 : 0;
	}
	return 0;
}

int plat_net_get(const char *url, const char *user_agent, const char *path, void **out, size_t *size, PlatJob *job)
{
	if (net_init() != 0) {
		fail(job, "%s", "network unavailable");
		return -1;
	}
	CURL *c = curl_easy_init();
	if (!c) {
		fail(job, "%s", "curl_easy_init");
		return -1;
	}
	Sink s;
	memset(&s, 0, sizeof(s));
	s.job = job;
	char part[300] = "";
	if (path) {
		snprintf(part, sizeof(part), "%s.part", path);
		sceIoRemove(part);
		s.f = fopen(part, "wb");
		if (!s.f) {
			curl_easy_cleanup(c);
			fail(job, "cannot write %s", part);
			return -1;
		}
	}
	char err[CURL_ERROR_SIZE] = "";
	struct curl_slist *hdr = NULL;
	if (strstr(url, "://api.github.com/"))
		hdr = curl_slist_append(hdr, "Accept: application/vnd.github+json");
	curl_easy_setopt(c, CURLOPT_URL, url);
	curl_easy_setopt(c, CURLOPT_USERAGENT, user_agent);
	curl_easy_setopt(c, CURLOPT_HTTPHEADER, hdr);
	curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "https");
	curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "https");
	curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(c, CURLOPT_MAXREDIRS, 5L);
	curl_easy_setopt(c, CURLOPT_CAINFO, CA_FILE);
	curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
	curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
	curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 20L);
	curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 64L);    /* stalled for 30 s: give up */
	curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 30L);
	curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, on_data);
	curl_easy_setopt(c, CURLOPT_WRITEDATA, &s);
	curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
	curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, on_progress);
	curl_easy_setopt(c, CURLOPT_XFERINFODATA, job);
	curl_easy_setopt(c, CURLOPT_ERRORBUFFER, err);
	const CURLcode r = curl_easy_perform(c);
	long status = 0;
	curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
	curl_slist_free_all(hdr);
	curl_easy_cleanup(c);
	if (s.f && fclose(s.f) != 0 && r == CURLE_OK) {
		sceIoRemove(part);
		free(s.buf);
		fail(job, "%s", "cannot write the file (memory card full?)");
		return -1;
	}
	if (r != CURLE_OK || status != 200) {
		if (path)
			sceIoRemove(part);
		free(s.buf);
		if (job && job->cancel)
			fail(job, "%s", "cancelled");
		else if (r != CURLE_OK)
			fail(job, "%s", err[0] ? err : curl_easy_strerror(r));
		else {
			char st[16];
			snprintf(st, sizeof(st), "%ld", status);
			fail(job, "HTTP %s", st);
		}
		return r != CURLE_OK ? -1 : -2;
	}
	if (path) {
		sceIoRemove(path);
		if (sceIoRename(part, path) < 0) {
			sceIoRemove(part);
			fail(job, "cannot write %s", path);
			return -1;
		}
	} else {
		if (!s.buf) {
			s.buf = (char *)calloc(1, 1);
			if (!s.buf) return -1;
		}
		*out = s.buf;
		if (size)
			*size = s.len;
	}
	return 0;
}

/* ----------------------------------------------------------------- files --- */

static void rm_rf(const char *path)
{
	SceUID d = sceIoDopen(path);
	if (d >= 0) {
		SceIoDirent e;
		char sub[512];
		while (sceIoDread(d, &e) > 0) {
			if (!strcmp(e.d_name, ".") || !strcmp(e.d_name, ".."))
				continue;
			snprintf(sub, sizeof(sub), "%s/%s", path, e.d_name);
			rm_rf(sub);   /* tries it as a folder first: Vita3K leaves d_stat empty */
		}
		sceIoDclose(d);
		sceIoRmdir(path);
	} else {
		sceIoRemove(path);
	}
}

static int copy_file(const char *from, const char *to)
{
	size_t n = 0;
	void *data = plat_read_file(from, &n);
	if (!data)
		return -1;
	const int r = plat_write_file(to, data, n);
	free(data);
	return r;
}

/* mkdir -p for the parent folders of path */
static void make_parents(const char *path)
{
	char tmp[512];
	snprintf(tmp, sizeof(tmp), "%s", path);
	for (char *p = tmp + strlen(PROMOTE_PKG_DIR) + 1; *p; p++)
		if (*p == '/') {
			*p = 0;
			sceIoMkdir(tmp, 0777);
			*p = '/';
		}
}

/* --------------------------------------------------------------- digests --- */

static int sha256_file(const char *path, uint8_t out[32], PlatJob *job)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return -1;
	EVP_MD_CTX *ctx = EVP_MD_CTX_new();
	EVP_DigestInit_ex(ctx, EVP_sha256(), NULL);
	static uint8_t buf[65536];
	size_t n;
	if (job) {
		fseek(f, 0, SEEK_END);
		job->total = (uint64_t)ftell(f);
		job->done = 0;
		fseek(f, 0, SEEK_SET);
	}
	while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
		EVP_DigestUpdate(ctx, buf, n);
		if (job)
			job->done += n;
	}
	fclose(f);
	unsigned len = 32;
	EVP_DigestFinal_ex(ctx, out, &len);
	EVP_MD_CTX_free(ctx);
	return 0;
}

static void sha1(const uint8_t *data, size_t len, uint8_t out[20])
{
	unsigned n = 20;
	EVP_Digest(data, len, out, &n, EVP_sha1(), NULL);
}

/* VitaShell fpkg_hmac: the keyed digest of the fake package header */
static void fpkg_hmac(const uint8_t *data, unsigned len, uint8_t hmac[16])
{
	uint8_t s[20], buf[64];
	sha1(data, len, s);
	memset(buf, 0, sizeof(buf));
	memcpy(&buf[0], &s[4], 8);
	memcpy(&buf[8], &s[4], 8);
	memcpy(&buf[16], &s[12], 4);
	buf[20] = s[16];
	buf[21] = s[1];
	buf[22] = s[2];
	buf[23] = s[3];
	memcpy(&buf[24], &buf[16], 8);
	sha1(buf, 64, s);
	memcpy(hmac, s, 16);
}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

/* sce_sys/package/head.bin for the installer (VitaShell makeHeadBin) */
static int make_head_bin(PlatJob *job)
{
	char title[16] = "", content[48] = "";
	if (sfo_string(PROMOTE_PKG_DIR "/sce_sys/param.sfo", "TITLE_ID", title, sizeof(title)) != 0 || strlen(title) != 9) {
		fail(job, "%s", "invalid package (title id)");
		return -1;
	}
	sfo_string(PROMOTE_PKG_DIR "/sce_sys/param.sfo", "CONTENT_ID", content, sizeof(content));
	size_t n = 0;
	uint8_t *h = (uint8_t *)plat_read_file(HEAD_TEMPLATE, &n);
	if (!h || n < 0x100) {
		free(h);
		fail(job, "%s", "head.bin template missing");
		return -1;
	}
	char full[48];
	snprintf(full, sizeof(full), "EP9000-%s_00-0000000000000000", title);
	strncpy((char *)&h[0x30], content[0] ? content : full, 48);
	uint8_t mac[16];
	uint32_t len = be32(&h[0xD0]);
	fpkg_hmac(&h[0], len, mac);
	memcpy(&h[len], mac, 16);
	const uint32_t off = be32(&h[0x8]), ilen = be32(&h[0x10]), out = be32(&h[0xD4]);
	fpkg_hmac(&h[off], ilen - 64, mac);
	memcpy(&h[out], mac, 16);
	len = be32(&h[0xE8]);
	fpkg_hmac(&h[0], len, mac);
	memcpy(&h[len], mac, 16);
	sceIoMkdir(PROMOTE_PKG_DIR "/sce_sys/package", 0777);
	const int r = plat_write_file(PROMOTE_PKG_DIR "/sce_sys/package/head.bin", h, n);
	free(h);
	if (r != 0)
		fail(job, "%s", "cannot write head.bin");
	return r;
}

/* ---------------------------------------------------------------- unpack --- */

typedef struct { FILE *f; PlatJob *job; } Unpack;

static int unpack_chunk(void *user, const uint8_t *data, uint32_t len)
{
	Unpack *u = (Unpack *)user;
	if (fwrite(data, 1, len, u->f) != len)
		return 1;
	u->job->done += len;
	return u->job->cancel ? 1 : 0;
}

static int safe_name(const char *name)
{
	return name[0] && name[0] != '/' && !strstr(name, "..") && !strchr(name, ':') && !strchr(name, '\\');
}

static int unpack_vpk(const char *vpk, PlatJob *job)
{
	rbx_zip *z = rbx_zip_open(vpk);
	if (!z) {
		fail(job, "%s", "the downloaded file is not a VPK");
		return -1;
	}
	const int count = rbx_zip_count(z);
	uint64_t total = 0;
	for (int i = 0; i < count; i++)
		total += rbx_zip_entry_size(z, i);
	job->total = total;
	job->done = 0;
	int r = 0;
	for (int i = 0; i < count && r == 0; i++) {
		const char *name = rbx_zip_entry_path(z, i);
		const size_t l = strlen(name);
		if (!safe_name(name)) {
			fail(job, "unsafe path in the VPK: %s", name);
			r = -1;
			break;
		}
		char dst[512];
		snprintf(dst, sizeof(dst), "%s/%s", PROMOTE_PKG_DIR, name);
		make_parents(dst);
		if (name[l - 1] == '/') {
			dst[strlen(dst) - 1] = 0;
			sceIoMkdir(dst, 0777);
			continue;
		}
		Unpack u = { fopen(dst, "wb"), job };
		if (!u.f) {
			fail(job, "cannot write %s", dst);
			r = -1;
			break;
		}
		const int rr = rbx_zip_read_cb(z, i, unpack_chunk, &u);
		if (fclose(u.f) != 0 || rr != 0) {
			fail(job, "%s", job->cancel ? "cancelled" : "cannot unpack the VPK (memory card full?)");
			r = -1;
		}
		sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
	}
	rbx_zip_close(z);
	return r;
}

/* ---------------------------------------------------------------- update --- */

int plat_update_supported(void) { return 1; }

/* the new version could not be prepared: nothing must stay behind (unpacked files, helper app) */
static int abandon(void)
{
	rm_rf(PROMOTE_PKG_DIR);
	if (promote_exists(UPDATER_TITLE_ID) == 1)
		promote_delete(UPDATER_TITLE_ID);
	return -1;
}

int plat_update_prepare(const char *vpk_path, const char *sha256_hex, PlatJob *job)
{
	/* 1. the file is the one published with the release */
	uint8_t d[32];
	if (sha256_file(vpk_path, d, job) != 0) {
		fail(job, "%s", "cannot read the downloaded file");
		return -1;
	}
	char hex[65];
	for (int i = 0; i < 32; i++)
		snprintf(hex + i * 2, 3, "%02x", d[i]);
	if (!sha256_hex || strncasecmp(hex, sha256_hex, 64) != 0) {
		fail(job, "%s", "SHA-256 mismatch: the download is damaged, try again");
		sceIoRemove(vpk_path);
		return -1;
	}
	if (job->cancel) {
		fail(job, "%s", "cancelled");
		return -1;
	}

	/* 2. install the updater app (it installs the new version once this app has quit) */
	rm_rf(PROMOTE_PKG_DIR);
	sceIoMkdir(PROMOTE_PKG_DIR, 0777);
	sceIoMkdir(PROMOTE_PKG_DIR "/sce_sys", 0777);
	if (copy_file("app0:updater/eboot.bin", PROMOTE_PKG_DIR "/eboot.bin") != 0
	    || copy_file("app0:updater/param.sfo", PROMOTE_PKG_DIR "/sce_sys/param.sfo") != 0) {
		fail(job, "%s", "updater files missing in this version");
		return -1;
	}
	if (make_head_bin(job) != 0)
		return -1;
	int r = promote_pkg(PROMOTE_PKG_DIR);
	if (r < 0) {
		char code[16];
		snprintf(code, sizeof(code), "%08x", (unsigned)r);
		fail(job, "cannot install the updater (%s): enable unsafe homebrew in HENkaku settings", code);
		rm_rf(PROMOTE_PKG_DIR);
		return -1;
	}

	/* 3. the new version, unpacked for the installer */
	rm_rf(PROMOTE_PKG_DIR);
	sceIoMkdir(PROMOTE_PKG_DIR, 0777);
	if (unpack_vpk(vpk_path, job) != 0)
		return abandon();
	char title[16] = "";
	SceIoStat st;
	if (sfo_string(PROMOTE_PKG_DIR "/sce_sys/param.sfo", "TITLE_ID", title, sizeof(title)) != 0
	    || strcmp(title, VPTV_TITLE_ID) != 0 || sceIoGetstat(PROMOTE_PKG_DIR "/eboot.bin", &st) < 0) {
		fail(job, "%s", "this VPK is not VitaPlugTV");
		return abandon();
	}
	if (make_head_bin(job) != 0)
		return abandon();
	return 0;
}

int plat_update_finish(PlatJob *job)
{
	sceIoRemove(RESULT_FILE);
	plat_write_file(PENDING_FILE, "pending\n", 8);
	const int r = launch_app(UPDATER_TITLE_ID);
	if (r < 0) {
		char code[16];
		snprintf(code, sizeof(code), "%08x", (unsigned)r);
		fail(job, "cannot start the updater (%s)", code);
		sceIoRemove(PENDING_FILE);
		return abandon();
	}
	plat_log(LOG_INFO, "update: handing over to %s", UPDATER_TITLE_ID);
	sceKernelExitProcess(0);
	return 0;
}

int plat_update_cleanup(char *error, size_t error_size)
{
	if (error && error_size)
		error[0] = 0;
	/* opened, not stat'ed: Vita3K's sceIoGetstat succeeds for a file in a missing folder */
	size_t n = 0;
	char *pend = (char *)plat_read_file(PENDING_FILE, &n);
	const int pending = pend != NULL;
	free(pend);
	char *res = (char *)plat_read_file(RESULT_FILE, &n);
	if (!pending && !res)
		return 0;   /* nothing was attempted: no module loading at start */
	int updated = 0;
	if (res && !strncmp(res, "ok", 2)) {
		updated = 1;
	} else if (error && error_size) {
		snprintf(error, error_size, "%s", res ? res : "the updater did not run");
		char *nl = strchr(error, '\n');
		if (nl)
			*nl = 0;
	}
	free(res);
	sceIoRemove(RESULT_FILE);
	sceIoRemove(PENDING_FILE);
	rm_rf(PROMOTE_PKG_DIR);
	rm_rf(UPD_DIR);
	sceIoMkdir(UPD_DIR, 0777);
	if (promote_exists(UPDATER_TITLE_ID) == 1) {
		const int r = promote_delete(UPDATER_TITLE_ID);
		plat_log(r < 0 ? LOG_ERROR : LOG_INFO, "update: removing the updater app: %08x", (unsigned)r);
	}
	plat_log(LOG_INFO, "update: %s", updated ? "installed" : error && error[0] ? error : "not installed");
	return updated ? 1 : -1;
}
