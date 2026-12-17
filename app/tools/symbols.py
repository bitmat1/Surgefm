#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""web/symbols.json from the device build's ELF: each function's address, size and name, so web/debug.html (and
host/compare tools) show a crash's pc and rets as "osc_run +0x281e" (fm1-base's tools/fm1_remote.py ElfSymbols reads
the ELF, no toolchain needed).

  symbols.py app/build/surgefm.elf web/symbols.json [BASE]
"""
import json
import os
import sys


def main():
    elf, out = sys.argv[1], sys.argv[2]
    base = sys.argv[3] if len(sys.argv) > 3 else "../FractalScope/base"
    sys.path.insert(0, os.path.join(base, "tools"))
    from fm1_remote import ElfSymbols         # noqa: E402 (fm1-base's, beside this checkout)
    syms = ElfSymbols(elf).syms
    d = open(elf, "rb").read()
    funcs = [[v, sz, nm] for v, sz, nm in syms]
    st = os.stat(elf)
    json.dump({"elf": os.path.basename(elf), "built": int(st.st_mtime), "size": len(d), "symbols": funcs},
              open(out, "w"), separators=(",", ":"))
    print(f"symbols: {len(funcs)} into {out}")


if __name__ == "__main__":
    main()
