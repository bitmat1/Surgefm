/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SurgeFM's engine for the web librarian's previews (web/engine.js): app/dsp as the FM-1 runs it, on one core, with a
 * patch fed as a .fxp. Built to WebAssembly by build.sh; the same calls natively in native.c: test.sh compares the two
 * sample for sample. No imports, no libc: compiler_rt gives memcpy and memset. */
#include "sfm.h"
#include "sfm_fxp.h"

#ifdef __wasm__
#define EXPORT(n) __attribute__((export_name(#n)))
#else
#define EXPORT(n)
#endif
#define CHUNK 65536u
#define FRAMES 1024u

static uint8_t arena[SFM_ARENA_BYTES] __attribute__((aligned(16)));
static int16_t tables[SFM_WT_RAM / 2];
static sfm_patch_t pa;
static sfm_fxp_t fx;
static uint8_t chunk[CHUNK];
static int32_t lr[2 * FRAMES];
static float out[2][FRAMES];

EXPORT(e_init) void e_init(void)
{
    sfm_init(arena, sizeof arena);
    sfm_voice_cap(SFM_VOICES);          /* (the FM-1 may allow fewer: its CPU) */
    sfm_arp.clock = ARP_AUTO;
}
EXPORT(e_chunk) uint8_t *e_chunk(void) { return chunk; }
EXPORT(e_left) float *e_left(void) { return out[0]; }
EXPORT(e_right) float *e_right(void) { return out[1]; }

/* a patch: begin, feed (e_chunk's first n bytes) as often as needed, end: 0 loading, 1 not a patch, 2 it needs an
 * audio input. The sound playing fades out; notes sent after it wait for the patch (sfm.c "parked") */
EXPORT(e_begin) void e_begin(void)
{
    int i;
    for (i = 0; i < 2000 && (!sfm_loaded() || sfm_parked()); i++)   /* (the last one's still read from pa, tables) */
        sfm_render(lr, 32, 0.0f), sfm_poll();
    sfm_fxp_begin(&fx, &pa);
    sfm_fxp_tables(&fx, tables, sizeof tables / 2u, SFM_WT_MAX0);
}
EXPORT(e_feed) void e_feed(uint32_t n) { sfm_fxp_feed(&fx, chunk, n < CHUNK ? n : CHUNK); }
EXPORT(e_end) int e_end(void)
{
    if (sfm_fxp_end(&fx) != FXP_DONE)
        return 1;
    if (sfm_needs_input(&pa))
        return 2;
    sfm_all_off();
    sfm_load(&pa);
    return 0;
}

/* a MIDI message (status, two data bytes) */
EXPORT(e_midi) void e_midi(int st, int a, int b)
{
    int ch = st & 15;
    a &= 127, b &= 127;
    switch (st >> 4) {
    case 8: sfm_note_off(ch, a, b); break;
    case 9:
        if (b)
            sfm_note_on(ch, a, b);
        else
            sfm_note_off(ch, a, 0);
        break;
    case 11: sfm_cc(ch, a, b); break;
    case 13: sfm_aftertouch(ch, a); break;
    case 14: sfm_pitchbend(ch, a | b << 7); break;
    case 15:
        if (st == 0xF8 || (st >= 0xFA && st <= 0xFC))
            sfm_clock(st == 0xF8 ? 0 : st == 0xFA ? 1 : st == 0xFC ? 2 : 3);
        break;
    default: break;
    }
}
EXPORT(e_off) void e_off(void) { sfm_all_off(); }
EXPORT(e_voices) int e_voices(void) { return sfm_active(); }

/* n frames (a multiple of 32, FRAMES at most) into e_left, e_right */
EXPORT(e_render) void e_render(uint32_t n)
{
    uint32_t i;
    n = n < FRAMES ? n : FRAMES;
    sfm_render(lr, n, 8388607.0f);
    sfm_poll();
    for (i = 0; i < n; i++) {
        out[0][i] = (float)lr[2 * i] * (1.0f / 8388608.0f);
        out[1][i] = (float)lr[2 * i + 1] * (1.0f / 8388608.0f);
    }
}
