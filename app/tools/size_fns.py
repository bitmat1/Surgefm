#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""fm1.toml's ir_pass: every function of the cold units (a patch's loading, saving and packing: run at a load or a
save, never in the audio) made minsize, as -Os would; the rest unchanged. Usage: size_fns.py IN.ll OUT.ll [UNIT]"""
import re
import sys

COLD = {"dsp/sfm_fxp.c", "dsp/sfm_fxw.c", "dsp/sfm_patch.c"}

src, dst = sys.argv[1], sys.argv[2]
unit = sys.argv[3] if len(sys.argv) > 3 else ""
text = open(src).read()
if unit in COLD:
    used = set(re.findall(r"^define [^\n]*?#(\d+)", text, re.M))
    def mark(m):
        if m.group(1) not in used:
            return m.group(0)
        body = m.group(2).replace("noinline", "").replace("optnone", "")
        if "minsize" not in body:
            body += " minsize optsize"
        return "attributes #%s = {%s }" % (m.group(1), body)
    text = re.sub(r"^attributes #(\d+) = \{([^}]*)\}", mark, text, flags=re.M)
open(dst, "w").write(text)
