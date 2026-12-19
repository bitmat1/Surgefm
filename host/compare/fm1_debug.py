#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""SurgeFM's debug readouts from the command line (app.c "debugging"; web/debug.html shows the same):

  fm1_debug.py log [SECONDS]       the log's lines (SysEx 0A); with SECONDS, follow it that long
  fm1_debug.py live [SECONDS]      the live CPU and voices (SysEx 0B), twice a second
  fm1_debug.py screen              what the screen shows, in words (the screen reader)
  fm1_debug.py tap BTN | turn ENC N | note N VEL MS     press a button, turn an encoder, play a note (MS long)
Commands run in order: fm1_debug.py turn PRESET 1 log 6. Needs mido with python-rtmidi.
"""
import os
import sys
import time

import mido

SF, SR, LC = [0x7D, 0x53, 0x46], [0x7D, 0x53, 0x52], [0x7D, 0x4C, 0x43]
BTN = ["FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ", "PLAY", "REC", "OCT-", "OCT+"]
ENC = ["SELECT", "ALGO", "PRESET", "K1", "K2", "K3", "K4"]
WHY = ["", "misread a job", "a job late", "barred", "faulted", "no answer"]


def ports():
    for k in ("surgefm", "fm-1", "fm1"):
        i = [n for n in mido.get_input_names() if k in n.lower()]
        o = [n for n in mido.get_output_names() if k in n.lower()]
        if i and o:
            return mido.open_input(i[0]), mido.open_output(o[0])
    raise SystemExit("no FM-1 MIDI port")


class FM1:
    def __init__(self):
        self.inp, self.out = ports()
        self.seq = -1
        self.t0 = time.time()

    def sysex(self, d):
        self.out.send(mido.Message("sysex", data=d))

    def frames(self, head, secs, done=lambda d: False):
        got, end = [], time.time() + secs
        while time.time() < end:
            m = self.inp.poll()
            if m is None:
                time.sleep(0.002)
                continue
            if m.type == "sysex" and list(m.data[:len(head)]) == head:
                got.append(list(m.data))
                if done(list(m.data)):
                    break
        return got

    def log_once(self, show=True):
        """the log's new lines (printed when show), as a list of (seconds since start, text)"""
        out = []
        for _ in range(4):
            s = max(self.seq, 0)
            self.sysex(SF + [0x0A, 1 if self.seq < 0 else 0, s & 0x7F, s >> 7 & 0x7F])
            more = False
            for d in self.frames(SF + [0x7F, 0x0A], 1.0, lambda d: d[5] != 0):
                if d[5] == 0:
                    self.seq = d[6] | d[7] << 7
                    ds = d[8] | d[9] << 7 | d[10] << 14
                    txt = bytes(d[11:]).decode('latin1')
                    out.append((time.time() - self.t0, txt))
                    if show:
                        print(f"{time.time() - self.t0:6.2f} [{ds / 10:7.1f}] {txt}", flush=True)
                else:
                    if self.seq < 0:
                        self.seq = d[6] | d[7] << 7
                    more = d[5] == 2
            if not more:
                break
        return out

    def live_raw(self):
        """SysEx 0B's bytes: render %, its peak, core 2 %, voices, their peak, shed (2), patch (2), LIMITED (2), flags"""
        self.sysex(SF + [0x0B])
        f = self.frames(SF + [0x7F, 0x0B], 1.0, lambda d: True)
        return f[0][6:] if f else None

    def live_once(self):
        a = self.live_raw()
        if not a:
            print("no answer")
            return
        print(f"{time.time() - self.t0:6.2f} render {a[0]}% pk {a[1]}%, core2 {a[2]}%"
              f"{'' if a[11] & 1 else ' off ' + WHY[a[11] >> 2 & 7]}, voices {a[3]} pk {a[4]}, shed {a[5] | a[6] << 7},"
              f" patch {a[7] | a[8] << 7}, lim {a[9] | a[10] << 7:x}{', parked' if a[11] & 2 else ''}", flush=True)

    def screen(self):
        self.sysex(SR + [1, 1])
        time.sleep(0.2)
        while self.inp.poll():
            pass
        self.sysex(SR + [3])
        for d in self.frames(SR, 0.8):
            if d[3] == 16:
                print("screen:", bytes(d[5:]).decode("latin1"))


def main(a):
    f = FM1()
    i = 0
    while i < len(a):
        c = a[i]
        if c in ("log", "live"):
            secs = float(a[i + 1]) if i + 1 < len(a) and a[i + 1].replace(".", "").isdigit() else 0
            i += 2 if secs else 1
            end = time.time() + secs
            while True:
                f.log_once() if c == "log" else f.live_once()
                if time.time() >= end:
                    break
                time.sleep(0.25 if c == "log" else 0.5)
        elif c == "screen":
            f.screen(); i += 1
        elif c == "tap":
            b = 1 << BTN.index(a[i + 1].upper())
            f.sysex(LC + [1, b & 0x7F, b >> 7]); time.sleep(0.08); f.sysex(LC + [1, 0, 0]); time.sleep(0.05); i += 2
        elif c == "turn":
            f.sysex(LC + [3, ENC.index(a[i + 1].upper()), 64 + int(a[i + 2])]); time.sleep(0.05); i += 3
        elif c == "note":
            n, v, ms = int(a[i + 1]), int(a[i + 2]), int(a[i + 3])
            f.out.send(mido.Message("note_on", note=n, velocity=v))
            print(f"{time.time() - f.t0:6.2f} note {n} on", flush=True)
            time.sleep(ms / 1000)
            f.out.send(mido.Message("note_off", note=n))
            print(f"{time.time() - f.t0:6.2f} note {n} off", flush=True)
            i += 4
        elif c == "wait":
            time.sleep(int(a[i + 1]) / 1000); i += 2
        else:
            raise SystemExit(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
    sys.stdout.flush()
    os._exit(0)                                  # (rtmidi's ports can hang the interpreter's exit)
