/* Update check: GitHub "releases/latest" parsing, checksum file, version order.
 *   test_update_release [answer.json]   (optional: a real answer saved from the API)
 * Part of VitaPlugTV, GPL-3.0-or-later. */
#include "../../src/frontend/update_release.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* same layout as the API answer: nested author / uploader objects, assets, escapes */
static const char *k_json =
	"{\"url\":\"https://api.github.com/repos/o/r/releases/1\",\"author\":{\"login\":\"x\",\"type\":\"User\"},"
	"\"tag_name\":\"v1.2.0\",\"name\":\"VitaPlugTV 1.2.0\",\"draft\":false,\"prerelease\":false,"
	"\"assets\":[{\"name\":\"VitaPlugTV-1.2.0.vpk\",\"uploader\":{\"login\":\"github-actions[bot]\"},\"size\":3343355,"
	"\"browser_download_url\":\"https://github.com/o/r/releases/download/v1.2.0/VitaPlugTV-1.2.0.vpk\"},"
	"{\"name\":\"VitaPlugTV-1.2.0.vpk.sha256\",\"size\":87,"
	"\"browser_download_url\":\"https://github.com/o/r/releases/download/v1.2.0/VitaPlugTV-1.2.0.vpk.sha256\"}],"
	"\"body\":\"## 1.2.0\\r\\n- **Mises \\u00e0 jour** depuis\\r\\n  GitHub\\n- `eeprom=66` \\\"93C66\\\" \\ud83c\\udfae\\n\\nCopy the VPK\\nwith VitaShell.\\n\"}";

int main(int argc, char **argv)
{
	UpdateRelease r;
	CHECK(update_parse_release(k_json, &r) == 0, "parse");
	CHECK(!strcmp(r.version, "1.2.0"), "version %s", r.version);
	CHECK(!strcmp(r.vpk_url, "https://github.com/o/r/releases/download/v1.2.0/VitaPlugTV-1.2.0.vpk"), "vpk %s", r.vpk_url);
	CHECK(!strcmp(r.sha_url, "https://github.com/o/r/releases/download/v1.2.0/VitaPlugTV-1.2.0.vpk.sha256"), "sha %s", r.sha_url);
	CHECK(!strcmp(r.vpk_name, "VitaPlugTV-1.2.0.vpk"), "name %s", r.vpk_name);
	const char *want = "1.2.0\n\xe2\x80\xa2 Mises \xc3\xa0 jour depuis GitHub\n\xe2\x80\xa2 eeprom=66 \"93C66\" \xf0\x9f\x8e\xae\nCopy the VPK with VitaShell.";
	CHECK(r.notes && !strcmp(r.notes, want), "notes [%s]", r.notes ? r.notes : "(null)");
	update_release_free(&r);
	CHECK(update_parse_release("{\"message\":\"Not Found\"}", &r) != 0, "no release");
	/* cut short inside an escape, lone surrogate: no read past the text (run under ASan in CI) */
	CHECK(update_parse_release("{\"tag_name\":\"v1\\u12", &r) == 0 && !strcmp(r.version, "1?12"), "cut \\u [%s]", r.version);
	update_release_free(&r);
	CHECK(update_parse_release("{\"tag_name\":\"v2\",\"body\":\"a\\ud800b\"}", &r) == 0 && r.notes
		&& !strcmp(r.notes, "a\xef\xbf\xbd" "b"), "lone surrogate [%s]", r.notes ? r.notes : "");
	update_release_free(&r);

	char h[65];
	const char *sum = "0123456789abcdef0123456789ABCDEF0123456789abcdef0123456789abcdef  VitaPlugTV-1.2.0.vpk\n";
	CHECK(update_parse_sha256(sum, strlen(sum), h) == 0 && !strncmp(h, sum, 64) && h[64] == 0, "sha256 line");
	CHECK(update_parse_sha256("0123", 4, h) != 0, "short checksum refused");
	CHECK(update_parse_sha256("g123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef", 64, h) != 0, "non-hex refused");

	CHECK(update_version_cmp("1.2.0", "1.1.0") > 0, "1.2.0 > 1.1.0");
	CHECK(update_version_cmp("v1.10.0", "1.9.3") > 0, "1.10.0 > 1.9.3");
	CHECK(update_version_cmp("1.1", "1.1.0") == 0, "1.1 == 1.1.0");
	CHECK(update_version_cmp("1.1.0", "1.1.1") < 0, "1.1.0 < 1.1.1");
	CHECK(update_version_cmp("2.0.0", "10.0.0") < 0, "2 < 10");

	if (argc > 1) {   /* a real answer */
		FILE *f = fopen(argv[1], "rb");
		if (f) {
			static char buf[1 << 20];
			const size_t n = fread(buf, 1, sizeof(buf) - 1, f);
			buf[n] = 0;
			fclose(f);
			CHECK(update_parse_release(buf, &r) == 0 && r.vpk_url[0] && r.sha_url[0], "real answer");
			printf("real answer: %s, %s, %s, notes %zu bytes\n", r.version, r.vpk_name, r.sha_url, r.notes ? strlen(r.notes) : 0);
			update_release_free(&r);
		}
	}
	printf("update_release: %s\n", fails ? "FAILED" : "ok");
	return fails ? 1 : 0;
}
