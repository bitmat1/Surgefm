#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Build SurgeFM with fm1-base (in base/, or FM1_BASE).
#   ./build.sh                  app/build/surgefm.fwsc (needs JieLi's toolchain and the AC79 SDK's files)
#   ./build.sh --host           fm1-base's own host simulator of the app
#   ./build.sh --web            fm1-base's browser emulator of the app
#   ./build.sh --rfm1           the app as an .rfm1 (app/build/rfm1/): the FM-1 Browser Simulator, RemoteFM1, FM1VST;
#                               needs Emscripten's emcc on the PATH (source ~/emsdk/emsdk_env.sh)
#   ./build.sh --release X.Y    a release package
#   ./build.sh --install        the device build, then installed on the FM-1 over USB-MIDI (fm1-base's fm1_install.py)
#                               and waited for until it answers HELLO (app/tools/fm1_wait.py); needs uv (or a python3
#                               with mido and python-rtmidi: PYTHON_MIDI)
# Every device build writes web/symbols.json (app/tools/symbols.py): crash addresses as names in web/debug.html.
#   JIELI_TOOLCHAIN  JieLi Linux toolchain (default: fm1-base's .toolchain/ from its tools/setup_toolchain.sh, else
#                    ~/.jieli/toolchain from its tools/get_toolchain.sh)
#   AC79_SDK         JieLi AC79 SDK checkout (default: fm1-base's .toolchain/ac79-sdk, else ~/fw-AC79_AIoT_SDK)
# On macOS (Apple silicon) fm1-base runs JieLi's Linux tools in a linux/amd64 container: Docker or podman must be running.
#   FM1_BASE         an fm1-base checkout (default: base/ - git clone --recursive https://github.com/charlesvestal/fm1-base base)
set -e
cd "$(dirname "$0")"
BASE="${FM1_BASE:-base}"
# no checkout here: borrow FractalScope's (and its toolchain) beside this folder
[ -f "$BASE/tools/build.py" ] || [ ! -f ../FractalScope/base/tools/build.py ] || BASE=../FractalScope/base
[ -f "$BASE/tools/build.py" ] || {
    echo "build.sh: no fm1-base in $BASE/ (git clone --recursive https://github.com/charlesvestal/fm1-base $BASE)" >&2
    exit 1
}
# fm1-base's own Python (base/.venv, made by its tools/setup_toolchain.sh) has Pillow for the fonts; PYTHON overrides it
if [ -z "${PYTHON:-}" ]; then
    if [ -x "$BASE/.venv/bin/python" ]; then PYTHON="$BASE/.venv/bin/python"; else PYTHON=python3; fi
fi
"$PYTHON" -c 'import PIL' 2>/dev/null || {
    echo "build.sh: $PYTHON has no Pillow (run $BASE/tools/setup_toolchain.sh, or pip3 install pillow)" >&2
    exit 1
}
install=0
device=1
for a in "$@"; do
    case "$a" in
        --install) install=1 ;;
        --host|--web|--rfm1) device=0 ;;
    esac
done
if [ $install = 0 ] && [ $device = 0 ]; then
    exec "$PYTHON" "$BASE/tools/build.py" app "$@"
fi
args=""
for a in "$@"; do [ "$a" = --install ] || args="$args \"$a\""; done
eval "set -- $args"
"$PYTHON" "$BASE/tools/build.py" app "$@"
[ $device = 0 ] || [ ! -f app/build/surgefm.elf ] || "$PYTHON" app/tools/symbols.py app/build/surgefm.elf web/symbols.json "$BASE"
[ $install = 1 ] || exit 0
# the MIDI tools' Python: PYTHON_MIDI, else fm1-base's own with its device group (uv), else python3
if [ -n "${PYTHON_MIDI:-}" ]; then
    set -- "$PYTHON_MIDI"
elif command -v uv >/dev/null 2>&1; then
    set -- uv run --project "$BASE" --frozen --group device python
else
    set -- python3
fi
"$@" -c 'import mido, rtmidi' 2>/dev/null || {
    echo "build.sh: no mido with python-rtmidi (uv sync --project $BASE --frozen --group device, or PYTHON_MIDI=...)" >&2
    exit 1
}
"$@" "$BASE/tools/fm1_install.py" app/build/surgefm.fwsc --yes
"$@" app/tools/fm1_wait.py 40 "$BASE"
