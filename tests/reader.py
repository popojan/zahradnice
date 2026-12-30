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
sys.path.insert(0, os.path.join(REPO, 'tools'))
import gen_reader as gen  # noqa: E402

SOURCE = os.path.join(REPO, 'experiments', 'reader')


def votes(ink, rows):
    s = [0] * 10
    for r, c in ink:
        for cells, tickets in rows:
            if all(((r + a, c + b) in ink) == on for a, b, on in cells):
                for d, w in tickets.items():
                    s[int(d)] += w
    return s


def answer(job):
    """The large digit it ends with, or None."""
    seed, ink, more = job
    top, left = min(r for r, _ in ink), min(c for _, c in ink)
    dots = ['@%d,%d;l' % (r - top + 5, 22 + 2 * (c - left + 7)) for r, c in sorted(ink)]
    # the second half may come after an answer to the first
    script = 'T' * 1500 + ''.join(dots[:more]) + 'T' * (20000 if more else 0) + ''.join(dots[more:])
    p = subprocess.run([HEADLESS, os.path.join(REPO, 'programs', 'math', 'reader.cfg'), '--seed', str(seed),
                        '--screen', '24,80', '--input', '@-', '--dump-screen', '-.txt'],
                       input=script + ('T' * 16000 + 'L') * 10, capture_output=True, text=True, timeout=120)
    lines = [l.ljust(80) for l in p.stdout.split('\n')]
    if lines[1][gen.NAMES] != gen.DONE:
        return None
    high, wide = gen.PIXEL
    seen = [''.join('#' if lines[1 + gen.SHOWN[0] + r * high][80 + gen.SHOWN[1] + c * wide] == '█' else '.' for c in range(3)) for r in range(5)]
    fits = [d for d in range(10) if [l.split()[d] for l in gen.FONT] == seen]
    quiet = not any(ch in gen.DIGITS for l in lines[1:] for ch in l[gen.WELL:80 + gen.FENCE])
    # and the bars are there still, the longest one being that of the answer
    full = [d for d in range(10) if lines[1 + gen.ROW[d]][:gen.GATE] == gen.BAR * gen.GATE]
    return fits[0] if fits and quiet and full == fits else 'garbled'


def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 60
    with open(os.path.join(SOURCE, 'rows.json')) as f:
        rows = json.load(f)
    with open(os.path.join(SOURCE, 'digits.txt')) as f:
        blocks = f.read().strip().split('\n\n')[:n]
    truth = [int(b[0]) for b in blocks]
    inks = [{(r, c) for r, l in enumerate(b.split('\n')[1:]) for c, ch in enumerate(l) if ch == '#'} for b in blocks]
    with ThreadPoolExecutor(max(1, os.cpu_count() * 3 // 4)) as pool:
        got = list(pool.map(answer, [(k, ink, len(ink) // 2 * (k % 4 == 0)) for k, ink in enumerate(inks, 1)]))
    want = [s.index(max(s)) for s in (votes(i, rows) for i in inks)]
    right, model, same = (sum(a == b for a, b in zip(*p)) / n for p in ((got, truth), (want, truth), (got, want)))
    none = got.count(None)
    ok = right > .7 and same > .8 and none < n / 10 and 'garbled' not in got
    print('%s reader: %d digits, right %.2f, by arithmetic %.2f, the same %.2f, undecided %d'
          % ('ok  ' if ok else 'FAIL', n, right, model, same, none))
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
