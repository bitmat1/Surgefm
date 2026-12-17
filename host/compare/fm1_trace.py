# SPDX-License-Identifier: GPL-3.0-or-later
"""fm1_trace.py PATCH [--notes N] [--hold S] [--chords K]: the FM-1's load over time while a chord plays.
Every 50 ms: the time, the first core's peak since the last reading (% of a block), the voices sounding.
PATCH: the patch's number in the list (bank select and program change). Nothing else may read the live readout meanwhile (web/debug.html closed)."""
import mido, os, sys, time

SF = [0x7D, 0x53, 0x46]


def main(a):
    notes, hold, chords = 8, 3.0, 2
    patch = int(a[0])
    if "--notes" in a: notes = int(a[a.index("--notes") + 1])
    if "--hold" in a: hold = float(a[a.index("--hold") + 1])
    if "--chords" in a: chords = int(a[a.index("--chords") + 1])
    name = lambda ns: [n for n in ns if "fm" in n.lower() or "surge" in n.lower()][0]
    inp, out = mido.open_input(name(mido.get_input_names())), mido.open_output(name(mido.get_output_names()))

    def live():
        while inp.poll(): pass
        out.send(mido.Message("sysex", data=SF + [0x0B]))
        end = time.time() + 0.5
        while time.time() < end:
            m = inp.poll()
            if m and m.type == "sysex" and list(m.data[:5]) == SF + [0x7F, 0x0B]:
                return m.data[6 + 1], m.data[6 + 3]
            time.sleep(0.001)
        return None, None

    out.send(mido.Message("control_change", control=0, value=patch // 128))
    out.send(mido.Message("control_change", control=32, value=0))
    out.send(mido.Message("program_change", program=patch % 128)); time.sleep(2.5)
    keys = [36, 48, 55, 60, 64, 67, 72, 76, 79, 84][:notes]
    for k in range(chords):
        print(f"-- chord {k + 1}: {notes} keys")
        live()
        t0 = time.time()
        for n in keys: out.send(mido.Message("note_on", note=n, velocity=100))
        while time.time() - t0 < hold:
            time.sleep(0.05); pk, v = live()
            print(f"{time.time() - t0:5.2f} s  {pk:3}%  {v}v", flush=True)
        for n in keys: out.send(mido.Message("note_off", note=n))
        time.sleep(2.0)
    sys.stdout.flush(); os._exit(0)


if __name__ == "__main__":
    main(sys.argv[1:])
