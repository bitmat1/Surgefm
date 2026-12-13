/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SurgeFM: Surge XT's synth engine on the M-VAVE FM-1, on fm1-base.
 * This header is the app's half of the contract with the platform (fm1-base device/unity.c, host/plat_host.c). */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "SURGEFM"
#define APP_VERSION_STR "0.2"
#define APP_SPLASH_RGB RGB(255, 144, 0)
#define APP_BLOCK 256u                   /* frames per audio block: 5.8 ms at 44.1 kHz (8 of Surge's 32-frame blocks) */
#define APP_CANVAS_PX (240u * 82u)       /* the largest strip drawn at once: half the main area */

/* The data area (0x97000 .. 0xDBFFF; the panel's pair at 0xDC000, the settings in Felucca's pair at 0xFC000):
 *   0x97000 .. 0xC9FFF  the factory bank, the resource region (51 sectors: fm1.toml resources, host/mkbank.c)
 *   0xCA000 .. 0xDBFFF  the user patches: 16 objects pooled in 18 sectors
 * Object numbers are stored: never renumber them, only add. */
enum { OBJ_SETTINGS, OBJ_PANEL, OBJ_USER0, OBJ_NOBJ = OBJ_USER0 + 16 };
#define SFM_USER_N 16
#define APP_STORE_MAP {0xFC000u, 0xDC000u, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}
#define APP_STORE_POOL 1
#define APP_STORE_POOL_BASE 0xCA000u
#define APP_STORE_POOL_N 18u
#define APP_STORE_POOL_OBJ0 OBJ_USER0
#define APP_STORE_POOL_OBJN SFM_USER_N
#define APP_STORE_POOL_OLD 18u           /* (no layout before the pool: its own sectors) */
#define APP_RES_BASE 0x97000u
#define APP_RES_SECTORS 51u

/* backup and restore over USB (fm1.toml backup = true; fm1-base tools/fm1_backup.py): the settings and user patches */
#define APP_BACKUP_OBJS {OBJ_SETTINGS, OBJ_USER0, OBJ_USER0 + 1, OBJ_USER0 + 2, OBJ_USER0 + 3, OBJ_USER0 + 4, \
                         OBJ_USER0 + 5, OBJ_USER0 + 6, OBJ_USER0 + 7, OBJ_USER0 + 8, OBJ_USER0 + 9, OBJ_USER0 + 10, \
                         OBJ_USER0 + 11, OBJ_USER0 + 12, OBJ_USER0 + 13, OBJ_USER0 + 14, OBJ_USER0 + 15}
#define APP_BACKUP_MAGIC 0x42464D53u     /* "SMFB" */
#define APP_BACKUP_VERSION 1
#define APP_BACKUP_WHAT "REPLACES USER PATCHES"
int app_backup_playing(void);
void app_backup_flush(void);
void app_backup_hold(int on);
void app_backup_restored(void);

/* Surge patches over USB-MIDI SysEx (app.c: the protocol; host/fxp2syx.py and web/loader.html send them) */
#define APP_SYSEX
int app_sysex(const uint8_t *p, uint32_t n);

#define APP_OVERLOAD                     /* the render ran late: a voice let go */
void app_overload(void);

/* the host simulator's checks (app.c app_expect) */
#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);

/* the contract: the platform calls these */
void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);
