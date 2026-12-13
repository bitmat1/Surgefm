#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""A Surge patch (.fxp) as SurgeFM's SysEx (app/app.c): a .syx file any SysEx tool sends, or lines for fm1-base's host
simulator. Each frame waits for the FM-1's answer when sent by a tool that can (web/loader.html does).
  host/fxp2syx.py PATCH.fxp OUT.syx [--slot N]     N: 1..60 saves it to that user slot as well
  host/fxp2syx.py PATCH.fxp --script [--slot N]    the simulator's "sysex" lines, to stdout
  host/fxp2syx.py --bank OUT.syx|--script A.fxp B.fxp ...   a factory bank in place of the built-in one (1..320)
  host/fxp2syx.py --builtin OUT.syx|--script                 the built-in factory bank again"""
import sys

CHUNK = 448                                     # raw bytes a frame: 512 encoded, under fm1-base's 640


def enc7(b):
    out = bytearray()
    for i in range(0, len(b), 7):
        g = b[i:i + 7]
        hi = 0
        for j, x in enumerate(g):
            hi |= (x >> 7) << j
        out.append(hi)
        out += bytes(x & 0x7F for x in g)
    return bytes(out)


def frames(data, slot=0):
    head = bytes([0xF0, 0x7D, 0x53, 0x46])
    yield head + bytes([0x01, slot]) + b"\xF7"
    for n, i in enumerate(range(0, len(data), CHUNK)):
        yield head + bytes([0x02, n & 0x7F]) + enc7(data[i:i + CHUNK]) + b"\xF7"
    yield head + bytes([0x03]) + b"\xF7"


def bank_frames(files):
    head = bytes([0xF0, 0x7D, 0x53, 0x46])
    yield head + bytes([0x05, len(files) & 0x7F, len(files) >> 7]) + b"\xF7"
    for f in files:
        yield from frames(open(f, "rb").read(), 0x7F)
    yield head + bytes([0x07]) + b"\xF7"


def out(fr, dst):
    if dst == "--script":
        for f in fr:
            print("sysex " + f.hex().upper())
    else:
        open(dst, "wb").write(b"".join(fr))
        print(f"{dst}: {len(fr)} frames")


def main(a):
    if a[:1] == ["--bank"] and len(a) >= 3 and len(a) - 2 <= 320:
        return out(list(bank_frames(a[2:])), a[1])
    if a[:1] == ["--builtin"] and len(a) == 2:
        return out([bytes([0xF0, 0x7D, 0x53, 0x46, 0x08, 0xF7])], a[1])
    slot = 0
    if "--slot" in a:
        k = a.index("--slot")
        slot = int(a[k + 1])
        del a[k:k + 2]
    if len(a) < 2:
        sys.exit(__doc__)
    data = open(a[0], "rb").read()
    fr = list(frames(data, slot))
    if a[1] == "--script":
        for f in fr:
            print("sysex " + f.hex().upper())
    else:
        open(a[1], "wb").write(b"".join(fr))
        print(f"{a[1]}: {len(fr)} frames, {len(data)} bytes of patch")


if __name__ == "__main__":
    main(sys.argv[1:])
