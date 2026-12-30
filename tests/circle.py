#!/usr/bin/env python3
"""demos/circle: what has a ring drawn around it is chosen, and nothing else is.

usage: tests/circle.py [path-to-zahradnice-headless]
"""

import math
import os
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HEADLESS = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(REPO, 'zahradnice-headless'))
NAMES = 'heart', 'moon', 'tree'
ROW, COLS = 12, (14, 40, 66)


def line(*points):
    """The cells of a stroke, filled in as the engine does for a quick drag."""
    out = []
    for (r, c), (r2, c2) in zip(points, points[1:]):
        n = max(abs(r2 - r), abs(c2 - c), 1)
        out += [(round(r + (r2 - r) * k / n), round(c + (c2 - c) * k / n)) for k in range(n + 1)]
    return out


def ring(r, c, high, wide, to=360):
    return line(*[(round(r + high * math.sin(math.radians(a))), round(c + wide * math.cos(math.radians(a))))
                  for a in range(0, to + 1, 5)])


def chosen(cells, seed, every, then='', screen='24,80'):
    """Clocks tick while drawing, too: W may come before the water is done."""
    script = 'T' * 3000 + ''.join('@%d,%d;l%s' % (r, c, 'T' * every + 'W' * (k % 20 == 0))
                                  for k, (r, c) in enumerate(cells)) + then
    p = subprocess.run([HEADLESS, os.path.join(REPO, 'demos', 'circle', 'index.cfg'), '--seed', str(seed),
                        '--screen', screen, '--input', '@-', '--dump-screen', '-.txt'],
                       input=script + ('T' * 4000 + 'W') * 4, capture_output=True, text=True, timeout=60)
    return [n for n in NAMES if 'chosen the %s.' % n in p.stdout]


both = ring(ROW, 27, 9, 25)
WIPE = ''.join('@%d,%d;r' % cell for cell in both)
CASES = [(name, ring(ROW, c, 6, 12), '', [name]) for name, c in zip(NAMES, COLS)] + [
    ('a small gap', ring(ROW, 40, 6, 12, 350), '', ['moon']),
    ('a large gap', ring(ROW, 40, 6, 12, 320), '', []),
    ('a potato', line((8, 30), (6, 41), (7, 52), (12, 54), (17, 49), (16, 38), (17, 31), (12, 29), (9, 31), (7, 33)),
     '', ['moon']),
    ('two at once', both, '', []),
    ('wiped, then one', both, WIPE + ''.join('@%d,%d;l' % cell for cell in ring(ROW, 66, 6, 12)), ['tree']),
    ('struck out', line((9, 30), (15, 50)) + line((15, 30), (9, 50)), '', []),
    ('a ring around nothing', ring(4, 12, 2, 5), '', []),
    ('no ring', [], '', [])]
bad = [(name, seed, every, got) for name, cells, then, want in CASES for seed, every in ((1, 0), (2, 40), (3, 150))
       for got in [chosen(cells, seed, every, then=then)] if got != want]
# the symbols are in the middle of any screen
bad += [(name, screen, got) for name, col in zip(NAMES, COLS) for screen, down, right in (('40,120', 8, 20), ('31,101', 3, 10))
        for got in [chosen([(r + down, c + right) for r, c in ring(ROW, col, 6, 12)], 1, 9, screen=screen)] if got != [name]]
print('%s circle: %d drawings%s' % ('FAIL' if bad else 'ok  ', 3 * len(CASES) + 6, ''.join('\n     %s' % (b,) for b in bad)))
sys.exit(bool(bad))
