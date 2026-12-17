#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# host/compare/test_presets.sh [NAME_PART]: SurgeFM's engine (on the Mac) against Surge XT on each test preset
# (make_test_presets.py: Surge's Init Saw with one feature changed), then one line each: how far apart they sound.
# The table: build/compare/test_presets.txt. Each preset's picture: build/compare/NAME/compare.png.
cd "$(dirname "$0")/../.." || exit 1
PY=build/cmpenv/bin/python
PYTHONPATH=build/surge-build/src/surge-python $PY host/compare/make_test_presets.py build/testpresets 2>/dev/null |
    grep -E '^[a-z_0-9]+: ' > build/testpresets/list.txt
for f in build/testpresets/*${1}*.fxp; do
    n=$(basename "$f" .fxp)
    host/compare/compare_preset.sh "$f" --no-fm1 > "build/compare/$n.txt" 2>&1
done
$PY host/compare/test_table.py build/compare build/testpresets/*${1}*.fxp | tee build/compare/test_presets.txt
