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
 *   0x97000 .. 0xB6FFF  the user patches: 30 objects of two patches each ("SFU2", app.c), pooled in 32 sectors (fm1-base's
 *                       backup takes a pool of 32 sectors at most)
 *   0xB7000 .. 0xD3FFF  a bank sent from the web librarian, in place of the built-in factory bank (29 sectors, raw:
 *                       plat_data_*; app.c "the sent bank"; 37 before the user wavetables)
 *   0xD4000 .. 0xDBFFF  the user wavetables: 8 sectors, a table each (raw; app.c "user wavetables")
 *   0xDE000             the patch journal: the patch, octave and scene chosen, 8 bytes a change (raw; app.c pj_*)
 * The factory bank is in the image (app/tools/bank2h.py). Object numbers are stored: never renumber them, only add. */
enum { OBJ_SETTINGS, OBJ_PANEL, OBJ_USER0, OBJ_NOBJ = OBJ_USER0 + 30 };
#define SFM_USER_OBJS 30
#define SFM_USER_N 60                    /* two a store object */
#define APP_STORE_MAP {0xFC000u, 0xDC000u}   /* (the pooled objects' entries are not used) */
#define APP_STORE_POOL 1
#define APP_STORE_POOL_BASE 0x97000u
#define APP_STORE_POOL_N 32u
#define APP_STORE_POOL_OBJ0 OBJ_USER0
#define APP_STORE_POOL_OBJN SFM_USER_OBJS
#define APP_STORE_POOL_OLD 32u           /* (no layout before the pool: its own sectors) */
/* a pooled copy that is not SurgeFM's (another firmware's old data in these sectors): dropped at boot */
int app_pool_empty(const uint8_t *p, uint32_t n);
#define APP_STORE_POOL_EMPTY(obj, p, n) app_pool_empty((const uint8_t *)(p), (n))

/* backup and restore over USB (fm1.toml backup = true; fm1-base tools/fm1_backup.py): the settings and user patches */
#define APP_BACKUP_OBJS {OBJ_SETTINGS, OBJ_USER0, OBJ_USER0 + 1, OBJ_USER0 + 2, OBJ_USER0 + 3, OBJ_USER0 + 4, \
                         OBJ_USER0 + 5, OBJ_USER0 + 6, OBJ_USER0 + 7, OBJ_USER0 + 8, OBJ_USER0 + 9, OBJ_USER0 + 10, \
                         OBJ_USER0 + 11, OBJ_USER0 + 12, OBJ_USER0 + 13, OBJ_USER0 + 14, OBJ_USER0 + 15, \
                         OBJ_USER0 + 16, OBJ_USER0 + 17, OBJ_USER0 + 18, OBJ_USER0 + 19, OBJ_USER0 + 20, \
                         OBJ_USER0 + 21, OBJ_USER0 + 22, OBJ_USER0 + 23, OBJ_USER0 + 24, OBJ_USER0 + 25, \
                         OBJ_USER0 + 26, OBJ_USER0 + 27, OBJ_USER0 + 28, OBJ_USER0 + 29}
#define APP_BACKUP_MAGIC 0x42464D53u     /* "SMFB" */
#define APP_BACKUP_VERSION 2              /* 2: two patches an object (SFU2) */
#define APP_BACKUP_WHAT "REPLACES USER PATCHES"
int app_backup_playing(void);
void app_backup_flush(void);
void app_backup_hold(int on);
void app_backup_restored(void);

/* Surge patches over USB-MIDI SysEx (app.c: the protocol; host/fxp2syx.py and web/loader.html send them) */
#define APP_SYSEX
int app_sysex(const uint8_t *p, uint32_t n);

/* debugging (app.c "debugging"; fm1.toml crash_history, debug_stats): the log over fm1-base's readout, the stats' 7 bytes */
#define APP_LOG
void app_log(void (*line)(const char *t));
#define APP_STATS
#define APP_STATS_LAYOUT "cpu0 1 cpu1 1 voices 1 shed 1 patch 2 lim 1"
#define APP_STATS_QUIET

/* a store or data-area erase (the settings' saves, the user wavetables, a sent bank) in ~1 ms windows, the interrupts
 * and the sound on between them: one 8-17 ms window stopped the LEDs' scan and clicked (fm1-base plat.h) */
#define FM1B_ERASE_SLICED 1

#define APP_LOOP                         /* app_loop: the wavetables built for the render (sfm_poll) */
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
