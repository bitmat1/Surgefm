/* SPDX-License-Identifier: GPL-3.0-or-later */
/* each newer effect on a saw chord: changes the sound, stays finite, its cost; then random settings */
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <time.h>
#include <stdlib.h>
#include "sfm.h"
#include "sfm_patch.h"
#include "sfm_aw.h"
static uint8_t ar[SFM_ARENA_BYTES]; static sfm_patch_t pa; static int32_t lr[2*44100*3];
static const int T[] = {FXT_ROTARY, FXT_FREQSHIFT, FXT_REVERB2, FXT_FLANGER, FXT_RINGMOD, FXT_GEQ, FXT_WAVESHAPER, FXT_MSTOOL, FXT_RESONATOR,
                        FXT_TREEMONSTER, FXT_COMBULATOR, FXT_EXCITER, FXT_NEURON, FXT_CHOW};
static const char *N[] = {"rotary","freqshift","reverb2","flanger","ringmod","geq","waveshaper","mstool","resonator","treemonster","combulator","exciter","neuron","chow"};
static const float D[14][12] = {{1,0.25f,0.5f,0.7f,0,0,0,0.33f},{0.5f,1,-8,0,1},{-4,0,0.75f,1,1,0.5f,0.2f,0.2f,0,0.33f},
 {0,0,-2,1,4,60,0,0,0,0.1f,0,0.8f},{0,60,0.2f,1,0.3f,0.7f,-72,70,1},{6,0,-6,0,3,0,0,0,0,0,-4,0},{-72,70,1,0,12,-72,70,0,1},{0,-60,0,-6.6f,70,-60,0,50,70,0,-6,0},
 {-18.63f,0.75f,0.79f,8.04f,0.75f,0.79f,35.9f,0.75f,0.79f,1,0,1},{-24,0.5f,-60,70,0,0.5f,0,1},
 {0,-9,0.25f,-0.25f,0.75f,0,0.79f,0.79f,0.79f,0.25f,-0.25f,1},
 {0.5f,0.5f,0.5f,0.5f,0.5f},{0,0.5f,0.5f,1,0,70,0.5f,0,-2,0,0,0},{-24,10,0,1}};
static const float LO[14][12]={{-7,0,0,0,0,0,-24,0},{-10,-1,-8,0,0},{-8,-1,-4,0,0,0,0,0,-24,0},{0,0,-7,0,1,0,0,0,0,-24,-1},{0,0,0,1,0,0,-72,-72,0},{-12,-12,-12,-12,-12,-12,-12,-12,-12,-12,-12,-48},{-72,-72,0,-1,-24,-72,-72,-24,0},{0,-72,-24,-72,-72,-72,-24,-72,-72,-48,-48,-1},
 {-35,0,0,-7,0,0,21,0,0,0,-24,0},{-96,0,-60,-60,-60,0,-1,0},
 {0,-117,-60,-60,-1,-1,0,0,0,-1,-1,0},
 {0,0,0,0,0},{-24,0,0,0,0,-60,-60,0,-8,0,-24,-24},{-96,1,0,0}};
static const float HI[14][12]={{9,1,1,2,1,7,24,1},{10,1,5,1,1},{1,1,6,1,1,1,1,1,24,1},{3,5,9,1,4,127,12,1,1,24,1},{31,127,1,4,1,1,70,70,1},{12,12,12,12,12,12,12,12,12,12,12,48},{70,70,5,1,24,70,70,24,1},{2,70,24,70,70,70,24,70,70,12,12,1},
 {-6,1,1,22,1,1,50,1,1,3.99f,24,1},{0,1,70,70,60,1,1,1},
 {1,70,60,60,1,1,2,2,2,1,1,1},
 {1,1,1,1,1},{24,1,1,1,1,70,60,6.99f,10,1,24,24},{0,20,1,1}};
static void setup(int e, int rnd){ sfm_patch_init(&pa); pa.v[G_FX+6*FX_N]=e<0?0:(float)T[e];
 for(int k=0;k<12;k++){ pa.fl[G_FX+6*FX_N+1+k]=0; if(e>=0) pa.v[G_FX+6*FX_N+1+k]= rnd? LO[e][k]+(HI[e][k]-LO[e][k])*(rand()/(float)RAND_MAX) : D[e][k];
   if(e==1&&k==2&&rnd) pa.v[G_FX+6*FX_N+1+k]=-8+3*(rand()/(float)RAND_MAX); }}
static double run(double *pk, int *bad, double *sec){ sfm_load(&pa); sfm_render(lr,32,8388607.f); clock_t c0=clock();
 for(int k=0;k<3;k++) sfm_note_on(0,48+7*k,100); sfm_render(lr,44100,8388607.f); for(int k=0;k<3;k++) sfm_note_off(0,48+7*k,0);
 sfm_render(lr+2*44100,44100,8388607.f); *sec=(double)(clock()-c0)/CLOCKS_PER_SEC; sfm_all_off(); double a=0; *pk=0; *bad=0;
 for(int i=0;i<2*88200;i++){double v=lr[i]/8388608.0; if(v!=v) (*bad)++; a+=v*v; if(fabs(v)>*pk)*pk=fabs(v);} return a;}
int main(void){ sfm_init(ar,sizeof ar); double pk,s0,s1; int bad;
 setup(-1,0); double e0=run(&pk,&bad,&s0); run(&pk,&bad,&s0);
 printf("dry: peak %.2f, %.1f ms render for 2 s\n",pk,s0*1000);
 for(int e=0;e<14;e++){ setup(e,0); double e1=run(&pk,&bad,&s1); int nan=bad; double pk0=pk;
  int worst=0; double wpk=0; for(int r=0;r<200;r++){ setup(e,1); double x=run(&pk,&bad,&s0); (void)x; if(bad) worst++; if(pk>wpk) wpk=pk; }
  printf("%-11s change %+6.1f dB, peak %.2f, nan %d, cost %+.1f ms/2s (%.1f%% of a core) | 200 random: %d with nan, worst peak %.2f\n",
   N[e],10*log10((e1+1e-12)/(e0+1e-12)),pk0,nan,(s1-s0)*1000,(s1-s0)/2*100,worst,wpk); }
 /* Airwindows: each algorithm at 0.7, then 50 random settings (0..1, a whole parameter 0..its largest) */
 for(int a=0;a<sfm_aw_n;a++){ const sfm_aw_t *w=&sfm_aw_algos[a]; int worst=0; double wpk=0, e1;
  for(int r=0;r<=50;r++){ sfm_patch_init(&pa); pa.v[G_FX+6*FX_N]=FXT_AIRWIN; pa.v[G_FX+6*FX_N+1]=w->id;
   for(int k=0;k<w->np;k++){ float v=r? rand()/(float)RAND_MAX : 0.7f; pa.v[G_FX+6*FX_N+2+k]= k==w->int_p? (float)(int)(v*w->int_max+0.5f) : v; }
   double x=run(&pk,&bad,&s1); if(!r){ e1=x; printf("aw %-3d %5u B change %+6.1f dB, peak %.2f, nan %d, cost %.1f%% of a core",w->id,w->size,10*log10((e1+1e-12)/(e0+1e-12)),pk,bad,(s1-s0)/2*100);} else { if(bad) worst++; if(pk>wpk) wpk=pk; } }
  printf(" | 50 random: %d with nan, worst peak %.2f\n",worst,wpk); }}
