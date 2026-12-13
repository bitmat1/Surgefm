/* SPDX-License-Identifier: GPL-3.0-or-later */
/* the arpeggiator: its notes and their times, for each mode, the latch, MIDI clock, off */
#include <stdio.h>
#include "sfm.h"
static uint8_t ar[SFM_ARENA_BYTES]; static sfm_patch_t pa; static int32_t lr[2*512];
static int pos; static void seq(const char *what, int blocks){ int last=-2, n=0; printf("%-22s", what);
 for(int b=0;b<blocks;b++){ sfm_render(lr,32,8388607.f); pos+=32; int k=sfm_arp_playing(); if(k!=last){ if(k>=0){printf(" %d@%.3f",k,pos/44100.0); n++;} last=k; } } printf("  (%d notes)\n",n); }
int main(void){ sfm_init(ar,sizeof ar); sfm_patch_init(&pa); sfm_load(&pa); sfm_render(lr,32,8388607.f);
 sfm_arp.on=1; sfm_arp.rate=5; sfm_arp.bpm=120; sfm_arp.gate=50; sfm_arp.oct=1;
 sfm_note_on(0,64,100); sfm_note_on(0,60,100); sfm_note_on(0,67,100); seq("up 1/16 @120", 1100);
 sfm_arp.mode=ARP_UPDOWN; sfm_arp.oct=2; seq("updown 2 oct", 2200);
 sfm_arp.mode=ARP_PLAYED; sfm_arp.oct=1; seq("as played", 1100);
 sfm_note_off(0,64,0); sfm_note_off(0,60,0); sfm_note_off(0,67,0); seq("released, no latch", 600);
 sfm_arp.latch=1; sfm_arp.mode=ARP_UP; sfm_note_on(0,62,100); sfm_note_on(0,65,100); sfm_note_off(0,62,0); sfm_note_off(0,65,0); seq("latched", 1100);
 sfm_note_on(0,70,100); seq("new key replaces", 700); sfm_note_off(0,70,0);
 sfm_arp.clock=ARP_MIDI; sfm_clock(1); for(int t=0;t<48;t++){ sfm_clock(0); seq("",29);} printf("^ midi clock at ~ 2 ticks per 58 blocks\n");
 sfm_arp.on=0; seq("off", 200); printf("voices sounding after off: %d\n", sfm_active()); }
