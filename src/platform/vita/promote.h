/*  VitaPlugTV platform-vita: the console's package installer (ScePromoterUtil), shared by the
 *  app and its updater. Adapted from VitaShell (TheFloW, GPL-3.0-or-later): package_installer.c,
 *  updater/main.c. GPL-3.0-or-later.
 */
#ifndef VPTV_PROMOTE_H
#define VPTV_PROMOTE_H

#include <stddef.h>

/* unpacked package for the installer (same folder as VitaShell's installer) */
#define PROMOTE_PKG_DIR   "ux0:data/pkg"
#define UPDATER_TITLE_ID  "VPTVUPDAT"

/* installs (or updates) the package unpacked in dir: eboot.bin, sce_sys/param.sfo, sce_sys/package/head.bin */
int promote_pkg(const char *dir);
int promote_delete(const char *title_id);
int promote_exists(const char *title_id);   /* 1 installed, 0 not, < 0 error */
/* TITLE_ID (or another string key) of a param.sfo file; 0 = found */
int sfo_string(const char *sfo_path, const char *key, char *out, size_t out_size);
/* "psgm:play?titleid=..." */
int launch_app(const char *title_id);

#endif
