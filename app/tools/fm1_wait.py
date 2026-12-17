#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Wait for an FM-1 to answer the screen reader's HELLO (after an install's restart), so a test run can follow.

  fm1_wait.py [SECONDS] [BASE]     exit 0: it answered (its firmware's name printed); 3: not within SECONDS (40)
"""
import os
import sys
import time


def main():
    secs = float(sys.argv[1]) if len(sys.argv) > 1 else 40.0
    base = sys.argv[2] if len(sys.argv) > 2 else "../FractalScope/base"
    sys.path.insert(0, os.path.join(base, "tools"))
    import fm1ports                           # noqa: E402 (fm1-base's: needs mido with python-rtmidi)
    end = time.time() + secs
    while time.time() < end:
        try:
            found = fm1ports.ask(tries=1, skip=lambda n: not fm1ports.usual(n))   # (FM-1 ports only)
        except Exception:                     # (a port that vanished as the FM-1 restarted)
            found = []
        for f in found:
            print(f"fm1_wait: {f.firmware or 'an FM-1'} on {f.input}")
            return 0
        time.sleep(1.0)
    print(f"fm1_wait: no FM-1 answered HELLO within {secs:.0f} s", file=sys.stderr)
    return 3


if __name__ == "__main__":
    sys.exit(main())
