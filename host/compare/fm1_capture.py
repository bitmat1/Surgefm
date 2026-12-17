#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The FM-1 itself playing the test phrase (phrase.py): the patch sent over SysEx (host/fxp2syx.py's frames, each
answered), the phrase played over USB-MIDI, the FM-1's USB audio recorded (it is a USB audio device: no cable).

  fm1_capture.py PATCH.fxp OUT.wav [--port NAME] [--audio NAME] [--no-send]

--port: part of the FM-1's MIDI port's name (default: fm1-base's usual FM-1 names); --audio: part of its audio
input's name (default "SURGEFM", then "FM-1"); --no-send: play the patch the FM-1 has. Needs mido, python-rtmidi,
sounddevice and numpy. The recording starts half a second early: compare.py aligns it at its first sound.
"""
import os
import sys
import time

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, ".."))
import phrase   # noqa: E402
import wavio    # noqa: E402
from fxp2syx import frames   # noqa: E402

STATUS = {0: "ok", 1: "not a Surge patch", 2: "patch error", 3: "busy", 4: "frame out of order", 5: "bank full",
          6: "not begun / flash", 7: "needs an audio input"}


def midi_ports(want):
    import mido
    ins, outs = mido.get_input_names(), mido.get_output_names()
    keys = [want] if want else ["surgefm", "fm-1", "fm1"]
    for k in keys:
        i = [n for n in ins if k.lower() in n.lower()]
        o = [n for n in outs if k.lower() in n.lower()]
        if i and o:
            return mido.open_input(i[0]), mido.open_output(o[0]), i[0]
    raise SystemExit(f"fm1_capture: no FM-1 MIDI port (inputs {ins})")


def send_patch(inp, out, data):
    import mido
    for f in frames(data, 0):
        out.send(mido.Message("sysex", data=f[1:-1]))
        end = time.time() + 3.0
        while time.time() < end:
            m = inp.poll()
            if m is None:
                time.sleep(0.002)
                continue
            d = list(m.data) if m.type == "sysex" else []
            if d[:4] == [0x7D, 0x53, 0x46, 0x7F] and len(d) > 5 and d[4] == f[4]:
                if d[5]:
                    raise SystemExit(f"fm1_capture: frame {f[4]:02X}: {STATUS.get(d[5], d[5])}")
                break
        else:
            raise SystemExit(f"fm1_capture: no answer to frame {f[4]:02X}")


def audio_device(want):
    import sounddevice as sd
    devs = sd.query_devices()
    for k in ([want] if want else ["surgefm", "fm-1", "fm1"]):
        for i, d in enumerate(devs):
            if k.lower() in d["name"].lower() and d["max_input_channels"] >= 2:
                return i, d["name"]
    raise SystemExit("fm1_capture: no FM-1 audio input (" + ", ".join(d["name"] for d in devs) + ")")


def main(a):
    if len(a) < 2:
        raise SystemExit(__doc__)
    import mido
    import sounddevice as sd
    opt = lambda k: a[a.index(k) + 1] if k in a else None   # noqa: E731
    inp, out, name = midi_ports(opt("--port"))
    dev, dname = audio_device(opt("--audio"))
    if "--no-send" not in a:
        send_patch(inp, out, open(a[0], "rb").read())
        time.sleep(1.5)                   # (the load: a patch with wavetables builds them first)
    out.send(mido.Message("sysex", data=[0x7D, 0x53, 0x46, 0x0D, 1]))   # USB audio at full level, MASTER aside
    time.sleep(0.1)
    secs = phrase.LENGTH + 1.0
    rec = sd.rec(int(secs * phrase.SR), samplerate=phrase.SR, channels=2, device=dev, dtype="float32")
    t0 = time.perf_counter() + 0.5
    for t, n, v in sorted(phrase.EVENTS, key=lambda e: e[0]):
        while time.perf_counter() < t0 + t:
            time.sleep(0.0005)
        out.send(mido.Message("note_on", note=n, velocity=v) if n >= 0 else mido.Message("note_off", note=-n))
    sd.wait()
    out.send(mido.Message("control_change", control=123, value=0))
    out.send(mido.Message("sysex", data=[0x7D, 0x53, 0x46, 0x0D, 0]))   # MASTER again
    wavio.write(a[1], np.asarray(rec))
    pk = float(np.max(np.abs(rec)))
    print(f"fm1: {a[0]} on {name}, recorded from {dname} into {a[1]} (peak {20 * np.log10(pk + 1e-12):.1f} dBFS)")
    if pk < 1e-4:
        print("fm1_capture: silent: is USB audio out on, and MASTER up?", file=sys.stderr)


if __name__ == "__main__":
    main(sys.argv[1:])
