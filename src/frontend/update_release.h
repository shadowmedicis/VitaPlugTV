/*  VitaPlugTV frontend: GitHub release information for the updates. GPL-3.0-or-later. */
#ifndef VPTV_UPDATE_RELEASE_H
#define VPTV_UPDATE_RELEASE_H

#include <stddef.h>

#define UPDATE_NOTES_MAX 12000

typedef struct {
	char version[24];                 /* tag without its 'v' */
	char vpk_url[320], sha_url[320];  /* release assets *.vpk and *.vpk.sha256 ("" if absent) */
	char vpk_name[96];
	char *notes;                      /* release notes as plain text (malloc'ed, may be NULL) */
} UpdateRelease;

/* GitHub "releases/latest" answer -> release. 0 = ok */
int  update_parse_release(const char *json, UpdateRelease *r);
void update_release_free(UpdateRelease *r);
/* "<64 hex>  name" (sha256sum output) -> out. 0 = ok */
int  update_parse_sha256(const char *text, size_t n, char out[65]);
/* "1.10.2" > "1.9" ...: -1, 0, 1 (a leading 'v' is ignored) */
int  update_version_cmp(const char *x, const char *y);

#endif
