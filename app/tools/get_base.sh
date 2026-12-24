#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# fm1-base (and felucca-bsp in it) into base/, at the commit SurgeFM is built and tested with. The GitHub workflows run it;
# so can anyone who has no checkout beside this one.
set -e
cd "$(dirname "$0")/../.."
REV=0a31f39f6cf4d263e34debda6ebf03375c799ffb
[ -e base ] || git clone -q https://github.com/charlesvestal/fm1-base base
git -C base checkout -q "$REV"
git -C base submodule update -q --init --recursive
echo "base: fm1-base $(git -C base rev-parse --short HEAD)"
