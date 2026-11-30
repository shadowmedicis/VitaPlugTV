/*  VitaPlugTV platform-vita entry point. GPL-3.0-or-later. */
#include <psp2/kernel/processmgr.h>

/* newlib heap: the core needs ~1 MB per machine plus the dump (up to 8 MB) */
int _newlib_heap_size_user = 96 * 1024 * 1024;

int app_main(void);

int main(void)
{
	const int r = app_main();
	sceKernelExitProcess(0);
	return r;
}
