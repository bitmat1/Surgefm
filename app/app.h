/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SurgeFM: parts of Surge XT's sound engine on the M-VAVE FM-1, on fm1-base.
 * This header is the app's half of the contract with the platform (fm1-base device/unity.c, host/plat_host.c). */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "SURGEFM"
#define APP_VERSION_STR "0.1"
#define APP_SPLASH_RGB RGB(255, 144, 0)
#define APP_BLOCK 256u                   /* frames per audio block: 5.8 ms at 44.1 kHz (a multiple of SFM_SUB) */
#define APP_CANVAS_PX (240u * 82u)       /* the largest strip drawn at once: half the main area */

/* the store: only the panel calibration (the platform's) so far. Object numbers are stored: never renumber. */
enum { OBJ_PANEL, OBJ_NOBJ };
#define APP_STORE_MAP {0xDC000u}

/* the contract: the platform calls these */
void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);
