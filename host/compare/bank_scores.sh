#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Every factory patch (or the .fxp files named) compared with Surge, as compare_preset.sh does one, to choose the
# built-in bank: build/compare/bank/CATEGORY_NAME/{surge,surge_b,host}.wav and report.txt, 8 at a time (a patch
# already done is skipped). Then bank_pick.py.
#   host/compare/bank_scores.sh [PATCH.fxp ...]
# Needs build/cmpenv and surgepy (compare_preset.sh's head).
set -e
cd "$(dirname "$0")/../.."
PY=${PYTHON_CMP:-build/cmpenv/bin/python}
[ -x "$PY" ] || { echo "bank_scores: no $PY" >&2; exit 1; }
if [ "$1" = "--one" ]; then
    fxp="$2"
    d="build/compare/bank/$(basename "$(dirname "$fxp")")_$(basename "$fxp" .fxp | tr ' ' '_')"
    [ -s "$d/report.txt" ] && exit 0
    mkdir -p "$d"
    { "$PY" host/compare/render_surge.py "$fxp" "$d/surge.wav" --twice >/dev/null 2>&1 &&
      build/engine_test --wav "$d/host.wav" --phrase "$fxp" > "$d/host.txt" 2>&1 &&
      "$PY" host/compare/compare.py "$d/surge.wav" "$d/host.wav" --base "$d/surge_b.wav" --names surge,host \
          > "$d/report.txt" 2>&1; } || { echo "bank_scores: $fxp failed" >&2; rm -f "$d/report.txt"; }
    exit 0
fi
[ -f build/engine_test ] && [ -z "$(find host/engine_test.c app/dsp -newer build/engine_test 2>/dev/null)" ] ||
    cc -O2 -std=c99 -I app/dsp host/engine_test.c app/dsp/sfm*.c -lm -o build/engine_test
if [ $# -eq 0 ]; then
    find build/surge/resources/data/patches_factory -name '*.fxp' ! -path '*/Templates/*' ! -path '*/MPE/*' | sort
else
    for f in "$@"; do echo "$f"; done
fi | tr '\n' '\0' | xargs -0 -n 1 -P 8 "$0" --one
echo "bank_scores: $(ls build/compare/bank | wc -l | tr -d ' ') compared"
