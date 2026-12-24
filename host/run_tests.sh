#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# The simulator's tests (host/tests/*.txt), all of them: 1 when any fails. ./build.sh --host first.
cd "$(dirname "$0")/.."
bad=0
mkdir -p build/host
for t in host/tests/*.txt; do
    out=$(app/build/host/surgefm_host "$t" build/host 2>&1)
    if [ $? -ne 0 ] || echo "$out" | grep -q "FAIL"; then
        echo "FAILED $t"
        echo "$out" | grep "FAIL"
        bad=1
    else
        echo "ok     $t"
    fi
done
exit $bad
