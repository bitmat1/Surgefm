# SPDX-License-Identifier: GPL-3.0-or-later
"""The comparison's test phrase (docs/TESTING.md section 1). host/engine_test.c has the same table: keep them equal.
Times in seconds; a note off is a negative note. Parts: the named spans that compare.py measures one by one."""
SR = 44100
LENGTH = 14.0
EVENTS = [
    (0.0, 48, 100), (2.0, -48, 0),
    (4.0, 48, 100), (4.0, 52, 100), (4.0, 55, 100), (6.0, -48, 0), (6.0, -52, 0), (6.0, -55, 0),
    (8.0, 72, 40), (9.0, -72, 0),
]
for _k, _n in enumerate((60, 62, 64, 65, 67, 69, 71, 72)):          # the run: 0.25 s apart, 0.2 s long
    EVENTS += [(10.0 + 0.25 * _k, _n, 100), (10.2 + 0.25 * _k, -_n, 0)]
PARTS = [("C3 held + release", 0.0, 4.0), ("C-E-G chord", 4.0, 8.0), ("C5 soft", 8.0, 10.0), ("run", 10.0, 14.0)]
# the note whose pitch is measured in each part (None: a chord or a run, not measured)
PART_NOTE = [48, None, 72, None]
