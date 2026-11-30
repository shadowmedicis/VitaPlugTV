/*  VitaPlugTV frontend: installed drivers (app0:drivers/ and ux0:data/vitaplugtv/drivers/, .ini files).
 *  A driver file describes MAME sets: ROM name, size, CRC and the board as a "gkr:" spec
 *  (docs/DRIVERS.md). Generated from MAME's source by tools/mame2driver. GPL-3.0-or-later.
 */
#ifndef VPTV_DRIVERS_H
#define VPTV_DRIVERS_H

#include "library.h"

int drivers_load(void);                        /* (re)loads every .ini, returns the number of sets */
int drivers_count(void);
const GameDbEntry *drivers_get(int i);
int drivers_files(void);
/* parses a file without installing it: number of valid sets, -1 if unreadable */
int driver_file_check(const char *path, char *err, int err_size);

#endif
