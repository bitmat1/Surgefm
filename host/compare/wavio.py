# SPDX-License-Identifier: GPL-3.0-or-later
"""WAV files for the comparison: read 16-, 24-bit PCM and 32-bit float; write 32-bit float. numpy only."""
import struct

import numpy as np


def read(path):
    """-> (samples as float32 [frames, channels], rate)"""
    d = open(path, "rb").read()
    if d[:4] != b"RIFF" or d[8:12] != b"WAVE":
        raise SystemExit(f"{path}: not a WAV")
    i, fmt, data = 12, None, None
    while i + 8 <= len(d):
        cid, n = d[i:i + 4], struct.unpack_from("<I", d, i + 4)[0]
        body = d[i + 8:i + 8 + n]
        if cid == b"fmt ":
            fmt = struct.unpack_from("<HHIIHH", body)
            if fmt[0] == 0xFFFE and len(body) >= 26:          # WAVE_FORMAT_EXTENSIBLE: its sub-format
                fmt = (struct.unpack_from("<H", body, 24)[0],) + fmt[1:]
        elif cid == b"data":
            data = body
        i += 8 + n + (n & 1)
    tag, ch, rate, _, _, bits = fmt
    if tag == 3 and bits == 32:
        x = np.frombuffer(data, "<f4")
    elif tag == 1 and bits == 16:
        x = np.frombuffer(data, "<i2") / 32768.0
    elif tag == 1 and bits == 24:
        b = np.frombuffer(data[:len(data) // 3 * 3], np.uint8).reshape(-1, 3).astype(np.int32)
        v = b[:, 0] | b[:, 1] << 8 | b[:, 2] << 16
        x = np.where(v >= 1 << 23, v - (1 << 24), v) / 8388608.0
    elif tag == 1 and bits == 32:
        x = np.frombuffer(data, "<i4") / 2147483648.0
    else:
        raise SystemExit(f"{path}: format {tag}, {bits} bits not read")
    return np.asarray(x, np.float32).reshape(-1, ch), rate


def write(path, x, rate=44100):
    """x: float [frames, channels]"""
    x = np.asarray(x, "<f4")
    if x.ndim == 1:
        x = x[:, None]
    ch = x.shape[1]
    data = x.tobytes()
    head = struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", 36 + len(data), b"WAVE", b"fmt ", 16, 3, ch, rate,
                       rate * ch * 4, ch * 4, 32, b"data", len(data))
    open(path, "wb").write(head + data)
