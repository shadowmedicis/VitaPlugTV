/*  VitaPlugTV frontend: GitHub release information (no platform calls: unit-tested on the
 *  desktop, tests/frontend/test_update_release.c). GPL-3.0-or-later.
 */
#include "update_release.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int update_version_cmp(const char *x, const char *y)
{
	if (*x == 'v' || *x == 'V') x++;
	if (*y == 'v' || *y == 'V') y++;
	for (int i = 0; i < 4; i++) {
		const long a = strtol(x, (char **)&x, 10), b = strtol(y, (char **)&y, 10);
		if (a != b)
			return a < b ? -1 : 1;
		if (*x == '.') x++;
		if (*y == '.') y++;
		if (!isdigit((unsigned char)*x) && !isdigit((unsigned char)*y))
			break;
	}
	return 0;
}

/* 4 hex digits at p (stops at the terminating NUL: never reads past it) */
static int hex4(const char *p, unsigned *out)
{
	unsigned v = 0;
	for (int i = 0; i < 4; i++) {
		const char c = p[i];
		if (!isxdigit((unsigned char)c))
			return 0;
		v = v << 4 | (unsigned)(c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10);
	}
	*out = v;
	return 1;
}

static void put_utf8(char **o, char *end, unsigned cp)
{
	char b[4];
	int n;
	if (cp < 0x80) { b[0] = (char)cp; n = 1; }
	else if (cp < 0x800) { b[0] = (char)(0xc0 | cp >> 6); b[1] = (char)(0x80 | (cp & 0x3f)); n = 2; }
	else if (cp < 0x10000) { b[0] = (char)(0xe0 | cp >> 12); b[1] = (char)(0x80 | ((cp >> 6) & 0x3f)); b[2] = (char)(0x80 | (cp & 0x3f)); n = 3; }
	else { b[0] = (char)(0xf0 | cp >> 18); b[1] = (char)(0x80 | ((cp >> 12) & 0x3f)); b[2] = (char)(0x80 | ((cp >> 6) & 0x3f)); b[3] = (char)(0x80 | (cp & 0x3f)); n = 4; }
	if (*o + n < end) {
		memcpy(*o, b, (size_t)n);
		*o += n;
	}
}

/* JSON string value of "key" found from p (the first one): unescaped into out. Returns the
 * position after the value, NULL when absent. */
static const char *json_string(const char *p, const char *key, char *out, size_t n)
{
	char pat[48];
	snprintf(pat, sizeof(pat), "\"%s\"", key);
	for (const char *k = strstr(p, pat); k; k = strstr(k + 1, pat)) {
		const char *s = k + strlen(pat);
		while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
		if (*s != ':') continue;
		s++;
		while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
		if (*s != '"') continue;   /* null, number... */
		s++;
		char *o = out, *end = out + n - 1;
		while (*s && *s != '"') {
			if (*s == '\\' && s[1]) {
				s++;
				unsigned cp = 0;
				switch (*s) {
				case 'n': cp = '\n'; break;
				case 't': cp = '\t'; break;
				case 'r': cp = '\r'; break;
				case 'b': case 'f': cp = ' '; break;
				case 'u': {
					if (!hex4(s + 1, &cp)) {   /* cut short: stop at the end of the text */
						cp = '?';
						break;
					}
					s += 4;
					unsigned lo;
					if (cp >= 0xd800 && cp < 0xdc00 && s[1] == '\\' && s[2] == 'u' && hex4(s + 3, &lo)
					    && lo >= 0xdc00 && lo < 0xe000) {   /* surrogate pair */
						cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00);
						s += 6;
					} else if (cp >= 0xd800 && cp < 0xe000) {
						cp = 0xfffd;   /* lone surrogate */
					}
					break;
				}
				default: cp = (unsigned char)*s; break;   /* \" \\ \/ */
				}
				put_utf8(&o, end, cp);
				s++;
			} else {
				if (o < end) *o++ = *s;
				s++;
			}
		}
		*o = 0;
		return *s ? s + 1 : s;
	}
	return NULL;
}

/* release notes (GitHub markdown) -> plain text for the window (malloc'ed): one line per heading,
 * bullet or paragraph; markdown's soft line breaks (wrapped source lines) are joined with a space */
static char *notes_from_markdown(const char *md)
{
	char *notes = (char *)malloc(UPDATE_NOTES_MAX);
	if (!notes)
		return NULL;
	char *o = notes, *end = notes + UPDATE_NOTES_MAX - 8;
	int open = 0;   /* the last output line continues on the next source line */
	const char *p = md;
	while (*p && o < end) {
		const char *eol = strchr(p, '\n');
		const size_t len = eol ? (size_t)(eol - p) : strlen(p);
		const char *l = p, *le = p + len;
		p = eol ? eol + 1 : p + len;
		while (le > l && (le[-1] == '\r' || le[-1] == ' ' || le[-1] == '\t')) le--;
		while (l < le && (*l == ' ' || *l == '\t')) l++;
		if (l == le) {   /* blank line: end of paragraph */
			open = 0;
			continue;
		}
		const int heading = *l == '#';
		const int bullet = (le - l) >= 2 && (*l == '-' || *l == '*' || *l == '+') && l[1] == ' ';
		if (open && !heading && !bullet) {
			*o++ = ' ';
		} else if (o > notes) {
			*o++ = '\n';
		}
		if (heading) {
			while (l < le && *l == '#') l++;
			while (l < le && *l == ' ') l++;
		} else if (bullet) {
			memcpy(o, "\xe2\x80\xa2 ", 4);
			o += 4;
			l += 2;
		}
		for (; l < le && o < end; l++) {
			if (*l == '*' || *l == '`')
				continue;   /* emphasis and code marks */
			*o++ = *l;
		}
		open = !heading;
	}
	*o = 0;
	return notes;
}

int update_parse_release(const char *js, UpdateRelease *r)
{
	memset(r, 0, sizeof(*r));
	char tag[64];
	if (!js || !json_string(js, "tag_name", tag, sizeof(tag)))
		return -1;
	snprintf(r->version, sizeof(r->version), "%.23s", tag[0] == 'v' || tag[0] == 'V' ? tag + 1 : tag);
	char url[320];
	for (const char *p = js; (p = json_string(p, "browser_download_url", url, sizeof(url))) != NULL;) {
		const size_t l = strlen(url);
		if (l > 4 && !strcmp(url + l - 4, ".vpk"))
			snprintf(r->vpk_url, sizeof(r->vpk_url), "%s", url);
		else if (l > 11 && !strcmp(url + l - 11, ".vpk.sha256"))
			snprintf(r->sha_url, sizeof(r->sha_url), "%s", url);
	}
	const char *slash = strrchr(r->vpk_url, '/');
	snprintf(r->vpk_name, sizeof(r->vpk_name), "%s", slash ? slash + 1 : "VitaPlugTV.vpk");
	char *body = (char *)malloc(UPDATE_NOTES_MAX);
	if (body) {
		if (!json_string(js, "body", body, UPDATE_NOTES_MAX))
			body[0] = 0;
		r->notes = notes_from_markdown(body);
		free(body);
	}
	return 0;
}

void update_release_free(UpdateRelease *r)
{
	free(r->notes);
	r->notes = NULL;
}

int update_parse_sha256(const char *text, size_t n, char out[65])
{
	if (!text || n < 64)
		return -1;
	for (int i = 0; i < 64; i++)
		if (!isxdigit((unsigned char)text[i]))
			return -1;
	if (n > 64 && !isspace((unsigned char)text[64]))
		return -1;
	memcpy(out, text, 64);
	out[64] = 0;
	return 0;
}

