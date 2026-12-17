#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# One preset compared with Surge's (docs/TESTING.md section 1; the compare-preset skill runs this).
#   host/compare/compare_preset.sh NAME|PATCH.fxp [--fm1|--no-fm1]
# NAME: part of a .fxp's name (any case, spaces ignored) in Surge's factory and third-party folders. Writes
# build/compare/NAME/{surge,surge_b,host,fm1}.wav and compare.png, and prints compare.py's measures. The FM-1 is
# recorded too when it is connected (--fm1: it must be; --no-fm1: never).
# Needs build/cmpenv (python3 -m venv build/cmpenv && build/cmpenv/bin/pip install numpy matplotlib mido
# python-rtmidi sounddevice) and surgepy in build/surge-build (docs/TESTING.md, "Building surgepy").
set -e
cd "$(dirname "$0")/../.."
PY=${PYTHON_CMP:-build/cmpenv/bin/python}
[ -x "$PY" ] || { echo "compare_preset: no $PY (see this script's head)" >&2; exit 1; }
want="$1"
fm1=auto
case "${2:-}" in --fm1) fm1=yes ;; --no-fm1) fm1=no ;; esac
if [ -f "$want" ]; then
    fxp="$want"
else
    key=$(printf '%s' "$want" | tr -d ' ' | tr '[:upper:]' '[:lower:]')
    fxp=$(find "/Library/Application Support/Surge XT/patches_factory" \
               "/Library/Application Support/Surge XT/patches_3rdparty" \
               "$HOME/Documents/Surge XT/Patches" -name '*.fxp' 2>/dev/null |
          while IFS= read -r f; do
              b=$(basename "$f" .fxp | tr -d ' ' | tr '[:upper:]' '[:lower:]')
              case "$b" in ("$key") echo "0 $f" ;; (*"$key"*) echo "1 $f" ;; esac
          done | sort | head -1 | cut -c3-)
    [ -n "$fxp" ] || { echo "compare_preset: no .fxp named like \"$want\"" >&2; exit 1; }
fi
name=$(basename "$fxp" .fxp | tr ' ' '_')
out=build/compare/$name
mkdir -p "$out"
echo "preset: $fxp"
[ -f build/engine_test ] && [ -z "$(find host/engine_test.c app/dsp -newer build/engine_test 2>/dev/null)" ] ||
    cc -O2 -std=c99 -I app/dsp host/engine_test.c app/dsp/sfm*.c -lm -o build/engine_test
"$PY" host/compare/render_surge.py "$fxp" "$out/surge.wav" --twice
build/engine_test --wav "$out/host.wav" --phrase "$fxp" | tee "$out/host.txt"
# Surge's render for web/debug.html's "Compare preset with original": named as the patch is (its log's load line)
pname=$(sed -n 's/^.*\.fxp: \(.*\), limited .*$/\1/p' "$out/host.txt")
[ -z "$pname" ] || { mkdir -p web/renders && cp "$out/surge.wav" "web/renders/$pname.wav"; }
files="$out/surge.wav $out/host.wav"
names=surge,host
if [ $fm1 != no ]; then
    if "$PY" host/compare/fm1_capture.py "$fxp" "$out/fm1.wav"; then
        files="$files $out/fm1.wav"
        names=$names,fm1
    elif [ $fm1 = yes ]; then
        exit 1
    else
        echo "(no FM-1 recording: the Mac's render of its code only)"
    fi
fi
# shellcheck disable=SC2086
"$PY" host/compare/compare.py $files --base "$out/surge_b.wav" --names $names --png "$out/compare.png"
