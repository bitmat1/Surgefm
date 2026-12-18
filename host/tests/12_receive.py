#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Checks 12_receive.txt's SysEx log: the names' answers, then the .fxp sent back in pieces (0F's size, 10's chunks,
7 bytes in 8), put together and loaded by build/fxp_test (SurgeFM's own loader).
  host/tests/12_receive.py build/host/12_receive.syx [OUT.fxp]"""
import subprocess, sys

def frames(b):
    i = 0
    while True:
        a = b.find(b"\xf0", i)
        if a < 0:
            return
        e = b.find(b"\xf7", a)
        yield b[a + 1:e]
        i = e + 1

def dec7(b):
    out = bytearray()
    for i in range(0, len(b), 8):
        hi, g = b[i], b[i + 1:i + 8]
        out += bytes(x | ((hi >> j & 1) << 7) for j, x in enumerate(g))
    return bytes(out)

log = open(sys.argv[1], "rb").read()
out = sys.argv[2] if len(sys.argv) > 2 else "build/host/12_receive.fxp"
size, chunks, names, bad = None, {}, [], 0
for f in frames(log):
    if f[:3] != b"\x7d\x53\x46" or f[3] != 0x7F:
        continue
    cmd, st, rest = f[4], f[5], f[6:]
    if cmd == 0x0E:
        n, cat = rest[4:].split(b"\x00")[:2] if st == 0 and len(rest) > 4 else (b"", b"")
        names.append((st, rest[0] | rest[1] << 7, n.decode("latin1"), cat.decode("latin1")))
    elif cmd == 0x0F:
        size = rest[0] | rest[1] << 7 | rest[2] << 14 | rest[3] << 21 if st == 0 else None
    elif cmd == 0x10 and st == 0:
        chunks[rest[0] | rest[1] << 7] = dec7(rest[2:])
print("names:", names)
if size is None or not names or names[0][0] != 0 or not names[0][2]:
    print("FAIL: no name or no size"); sys.exit(1)
data = b"".join(chunks[k] for k in sorted(chunks))
print(f".fxp {len(data)} bytes of {size}, {len(chunks)} pieces")
if len(data) != size or sorted(chunks) != list(range(len(chunks))):
    print("FAIL: pieces"); sys.exit(1)
open(out, "wb").write(data)
r = subprocess.run(["build/fxp_test", "-v", out], capture_output=True, text=True)
print(r.stdout.strip())
sys.exit(r.returncode)
