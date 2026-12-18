#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds build/twist_test: Twist's C port against Plaits' C++ (Surge's copy, in build/surge, sst's checkout).
set -e
cd "$(dirname "$0")/../.."
E=build/surge/libs/eurorack/eurorack
O=build/twist_obj
mkdir -p $O
for f in $E/plaits/dsp/voice.cc $E/plaits/dsp/engine/*.cc $E/plaits/dsp/physical_modelling/*.cc $E/plaits/dsp/speech/*.cc \
         $E/plaits/resources.cc $E/stmlib/dsp/units.cc $E/stmlib/utils/random.cc; do
    o=$O/$(basename $f .cc).o
    [ $o -nt $f ] || c++ -O2 -std=c++14 -ffp-contract=off -w -DTEST -I $E -c $f -o $o
done
c++ -O2 -std=c++14 -ffp-contract=off -w -I $E -c host/twist/twist_ref.cc -o $O/twist_ref.o
cc -O2 -std=c99 -ffp-contract=off -Wall -I app/dsp -DTW_WAVES -c host/twist/twist_test.c -o $O/twist_test.o
python3 app/tools/plaits_tables.py $E $O/tab_waves.c --waves > /dev/null   # (with Plaits' 192 waves: engine 5 too)
cc -O2 -std=c99 -ffp-contract=off -Wall -I app/dsp -DTW_WAVES -c $O/tab_waves.c -o $O/c_tab.o
for f in sfm_tw_osc sfm_tw_eng sfm_tw_speech; do
    cc -O2 -std=c99 -ffp-contract=off -Wall -I app/dsp -DTW_WAVES -c app/dsp/$f.c -o $O/c_$f.o
done
c++ $O/*.o -o build/twist_test
