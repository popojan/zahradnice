#!/usr/bin/env python3
"""Interval clocks keep their own pace whatever runs beside them.

A 1 ms clock is due on nearly every pass of the main loop. Asking the clocks
in table order let it shadow the slower ones completely: forest-evo at
`#timing T 1` never saw its lightning. Which clock wins that way depends on
the declaration order, hence a slow one on either side. Also guards that late ticks of the fast clock
are caught up rather than dropped, and that slow ticks do not multiply.

usage: tests/clocks.py [path-to-zahradnice]
"""

import collections
import os
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ptyharness import Child

PROG = """#threads 1
#timing a 100
#timing T 1
#timing l 250
^
^xcc
==xTx20
==xax30
==xlx40
@@@
"""
RUN_S = 4.0
WANT = {'T': (2500, 4400), 'a': (34, 44), 'l': (13, 18)}

binary = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else './zahradnice')
with tempfile.TemporaryDirectory() as d:
    prog, trace = os.path.join(d, 'p.cfg'), os.path.join(d, 't.trace')
    with open(prog, 'w') as f:
        f.write(PROG)
    child = Child(binary, [prog, '--seed', '1', '--trace', trace])
    try:
        time.sleep(RUN_S)
    finally:
        child.stop()
    with open(trace, errors='replace') as f:
        n = collections.Counter(l.split('\t')[4] for l in f if l.startswith('apply\t'))

# Faster than one tick per millisecond: the sleep in between is a whole one.
with tempfile.TemporaryDirectory() as d:
    prog, trace = os.path.join(d, 'p.cfg'), os.path.join(d, 't.trace')
    with open(prog, 'w') as f:
        f.write('#timing F 0.1\n^\n^xcc\n==xFx20\n@@@\n')
    child = Child(binary, [prog, '--seed', '1', '--trace', trace])
    try:
        time.sleep(2.0)
    finally:
        child.stop()
    with open(trace, errors='replace') as f:
        n['F'] = sum(l.startswith('apply\t') for l in f)
WANT['F'] = (15000, 21000)

ok = True
for clock, (lo, hi) in WANT.items():
    good = lo <= n[clock] <= hi
    ok &= good
    print('%s clocks/%s: %d ticks, want %d-%d'
          % ('PASS' if good else 'FAIL', clock, n[clock], lo, hi))
sys.exit(0 if ok else 1)
