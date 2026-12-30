#!/usr/bin/env python3
"""programs/math/reader.cfg reads digits drawn with the mouse, none of which it was
trained on, about as well as the arithmetic it stands for.

usage: tests/reader.py [digits [path-to-zahradnice-headless]]
"""

import json
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HEADLESS = os.path.abspath(sys.argv[2] if len(sys.argv) > 2 else os.path.join(REPO, 'zahradnice-headless'))
SOURCE = os.path.join(REPO, 'experiments', 'reader')


def votes(ink, rows):
    s = [0] * 10
    for r, c in ink:
        for cells, tickets in rows:
            if all(((r + a, c + b) in ink) == on for a, b, on in cells):
                for d, w in tickets.items():
                    s[int(d)] += w
    return s


def bars(job):
    seed, ink = job
    top, left = min(r for r, _ in ink), min(c for _, c in ink)
    script = 'I' * 1500 + ''.join('@%d,%d;l' % (r - top + 5, 22 + 2 * (c - left + 7)) for r, c in sorted(ink))
    p = subprocess.run([HEADLESS, os.path.join(REPO, 'programs', 'math', 'reader.cfg'), '--seed', str(seed),
                        '--screen', '24,80', '--input', '@-', '--dump-screen', '-.txt'],
                       input=script + ('T' * 5000 + 'L') * 6, capture_output=True, text=True, timeout=120)
    lines = p.stdout.split('\n')
    return [lines[2 * d + 2][:20].count('■') for d in range(10)]


def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 60
    with open(os.path.join(SOURCE, 'rows.json')) as f:
        rows = json.load(f)
    with open(os.path.join(SOURCE, 'digits.txt')) as f:
        blocks = f.read().strip().split('\n\n')[:n]
    truth = [int(b[0]) for b in blocks]
    inks = [{(r, c) for r, l in enumerate(b.split('\n')[1:]) for c, ch in enumerate(l) if ch == '#'} for b in blocks]
    with ThreadPoolExecutor(max(1, os.cpu_count() * 3 // 4)) as pool:
        got = [b.index(max(b)) for b in pool.map(bars, enumerate(inks, 1))]
    want = [s.index(max(s)) for s in (votes(i, rows) for i in inks)]
    right, model, same = (sum(a == b for a, b in zip(*p)) / n for p in ((got, truth), (want, truth), (got, want)))
    ok = right > .7 and same > .8
    print('%s reader: %d digits, right %.2f, by arithmetic %.2f, the same %.2f'
          % ('ok  ' if ok else 'FAIL', n, right, model, same))
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
