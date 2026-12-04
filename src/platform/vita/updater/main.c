/*  VitaPlugTV updater: a tiny app (VPTVUPDAT) that VitaPlugTV installs and starts when it
 *  updates itself (an app cannot replace itself while it runs). It installs the package that
 *  VitaPlugTV unpacked, writes the result for it and starts VitaPlugTV again, which then
 *  removes this app. Same design as VitaShell's updater (TheFloW, GPL-3.0-or-later).
 *  GPL-3.0-or-later.
 */
#include "../promote.h"

#include <stdio.h>
#include <string.h>

#include <psp2/appmgr.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>

#ifndef VPTV_TITLE_ID
#define VPTV_TITLE_ID "VPTV00001"
#endif
#define RESULT_FILE "ux0:data/vitaplugtv/update/result.txt"

static void write_result(const char *text)
{
	sceIoRemove(RESULT_FILE);
	FILE *f = fopen(RESULT_FILE, "w");
	if (f) {
		fputs(text, f);
		fclose(f);
	}
}

int main(void)
{
	sceAppMgrDestroyOtherApp();

	char title[16] = "", line[64];
	SceIoStat st;
	if (sfo_string(PROMOTE_PKG_DIR "/sce_sys/param.sfo", "TITLE_ID", title, sizeof(title)) != 0
	    || strcmp(title, VPTV_TITLE_ID) != 0 || sceIoGetstat(PROMOTE_PKG_DIR "/eboot.bin", &st) < 0) {
		write_result("error package missing\n");   /* never install anything but VitaPlugTV */
	} else {
		const int r = promote_pkg(PROMOTE_PKG_DIR);
		if (r < 0)
			snprintf(line, sizeof(line), "error install %08x\n", (unsigned)r);
		else
			snprintf(line, sizeof(line), "ok\n");
		write_result(line);
	}
	launch_app(VPTV_TITLE_ID);
	sceKernelExitProcess(0);
	return 0;
}
