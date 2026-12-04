/*  VitaPlugTV frontend: updates from the GitHub releases, presented like the PlayStation Store
 *  updates of official apps: checked when the app starts (Wi-Fi on, setting "Updates:
 *  automatic"), a window offers the new version with its release notes, then download with a
 *  progress bar, check (SHA-256 published with the release), install and restart.
 *  GPL-3.0-or-later.
 */
#ifndef VPTV_UPDATE_H
#define VPTV_UPDATE_H

#include "app.h"

#define UPDATE_REPO "shadowmedicis/VitaPlugTV"

void update_init(App *a);               /* at start: result of a previous update (toast) */
void update_check(App *a, int manual);  /* manual: show "checking" / "up to date" / errors */
void update_tick(App *a);               /* every frame: automatic check, worker results */
int  update_modal(const App *a);        /* the update window is shown (it takes the input) */
void update_draw(App *a);               /* draws the window and handles its input */
void update_shutdown(void);

#endif
