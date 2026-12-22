#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Every repository patch (or those of the folder given) played by the WebAssembly engine and by the same code natively:
# their sound must be the same, sample for sample ("0 differ"). The one tested has 64-bit pointers, as the Mac: with 32
# (web/engine_wasm.js, and the FM-1) the effects' structs are smaller, so a reverb that takes what memory is left gets
# a little more, and some 440 patches differ by that. Needs node 24 or later (NODE=...); about half a minute.
set -e
cd "$(dirname "$0")/../.."
NODE=${NODE:-node}; N=${JOBS:-4}
[ "$($NODE -p 'parseInt(process.versions.node)')" -ge 24 ] || { echo "needs node 24 (NODE=its path)"; exit 2; }
host/wasm/build.sh 64
cc -O2 -w -std=c99 -ffp-contract=off -I app/dsp host/wasm/native.c app/dsp/sfm*.c -lm -o build/wasm_native
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
find "${1:-build/surge/resources/data}" -name '*.fxp' | sort | awk -v t="$t" -v n="$N" '{ f = t "/l" (NR % n); print > f }'
for f in "$t"/l*; do
    (WASM=build/engine64.wasm $NODE host/wasm/test.mjs < "$f" | build/wasm_native > "$f.out" || touch "$t/bad") &
done
wait
cat "$t"/*.out
[ ! -f "$t/bad" ]
