#!/usr/bin/env python3
"""tools/gen_galton.py: every ball is followed from the spout to its bin, by the
trace. The bins on the screen, and their counters, must hold just those balls, and the balls must
have gone each way at a peg as often as they should -- in a crowd as well."""

import collections
import math
import os
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ProcessPoolExecutor

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO, 'tools'))
import gen_galton as gen  # noqa: E402

FIRST = 150     # balls counted per run: when a run ends depends on its bins


def play(tmp, seed, fall, levels, screen, flow, bias, per):
    b = gen.Board(fall, levels, per)
    name = os.path.join(tmp, '-'.join(map(str, (seed, fall, levels, screen, flow, bias, per))))
    text = gen.generate(b, flow=flow, bias=bias)
    with open(name + '.cfg', 'w') as f:
        f.write(text + '\n')
    rows, cols = map(int, screen.split(','))
    enough = 25 * (rows if b.dr else cols) ** 2 * per   # checked below: none is left
    dump = subprocess.run(
        [os.path.join(REPO, 'zahradnice-headless'), '--seed', str(seed), '--screen', screen,
         '--input', '@-', '--trace', name, '--dump-screen', '-.ansi', name + '.cfg'],
        input='M' * enough, capture_output=True, text=True).stdout
    # the two rules of a peg, by their line
    lines = text.split('\n')
    go = {lines.index(gen.head(gen.BALL, '~', gen.BALLS + '0', w)) + 1: s
          for w, s in (('{GO_A}', -1), ('{GO_B}', 1))}
    balls, where, sides, landed = [], {}, collections.Counter(), 0
    for line in open(name):
        f = line.rstrip('\n').split('\t')
        if f[0] != 'apply':
            continue
        r, c, src, h = int(f[7]), int(f[8]), int(f[9]), f[10]
        if h[2] == b.open and h[4] == ' ':
            dr, dc = b.cell(b.along)
            where[r + dr, c + dc] = len(balls)
            balls.append(0)
        elif h[2] in (gen.BALL, gen.HEAVY, gen.LIGHT):
            i = where.pop((r, c))
            dr, dc = b.cell(b.along)
            if src in go:
                s = go[src]
                balls[i] += s
                sides[s] += 1
                dr, dc = b.cell(b.along, s * b.across)
            elif h[4] in (gen.HEAVY, gen.LIGHT):
                dr = dc = 0
            elif h[4] != '~':
                landed += 1
                continue
            assert (r + dr, c + dc) not in where, 'two balls in one cell'
            where[r + dr, c + dc] = i
    # the screen: (char, paper)
    rows = []
    for line in dump.split('\n'):
        row, paper = [], 0
        for esc, ch in re.findall(r'\x1b\[([\d;]*)m|(.)', line):
            if ch:
                row.append((ch, paper))
            for n in (esc or '0').split(';') if not ch else ():
                n = int(n or 0)
                paper = 0 if n in (0, 49) else n - 40 if 40 <= n < 48 else paper
        rows.append(row)
    cells = {(r, c): x for r, row in enumerate(rows) for c, x in enumerate(row) if r}
    spout = [p for p, x in cells.items() if x[0] == b.shut]
    assert len(spout) == 1, 'the spout is not shut'
    r0, c0 = spout[0]
    want, bins = collections.Counter(balls), []
    for k, across in enumerate(b.bins):
        n = 0
        for a in range(b.exit, 200):
            dr, dc = b.cell(a, across)
            ch = cells.get((r0 + dr, c0 + dc), (gen.FLOOR,))[0]
            if ch == gen.FLOOR:
                break
            n += b.stack.index(ch) + 1 if ch in b.stack else 0
        if per > 1:
            dr, dc = b.cell(b.exit + b.along, across + b.across)
            n = n * per + gen.DIGITS.index(cells[r0 + dr, c0 + dc][0]) - per // 2
        bins.append(n)
    assert not where and landed == len(balls), 'balls left on the board'
    assert bins == [want[2 * k - levels] for k in range(levels + 1)], 'bins differ from the balls'
    assert not any(x[0] == ' ' and x[1] for x in cells.values()), 'coloured background'
    assert len(balls) >= FIRST, 'only %d balls' % len(balls)
    return balls[:FIRST], sides, len(balls)


def main():
    seeds = int(sys.argv[1]) if len(sys.argv) > 1 else 24
    cases = [('down', 10, '24,80', 60, 50, 1), ('right', 10, '24,80', 60, 50, 1),
             ('left', 10, '24,80', 60, 50, 1), ('down', 10, '24,80', 100000, 50, 1),
             ('right', 11, '24,80', 100000, 50, 1), ('down', 7, '50,81', 60, 30, 1),
             ('down', 10, '24,80', 60, 50, 4), ('down', 10, '24,80', 100000, 50, 36),
             ('right', 10, '24,80', 100000, 50, 2), ('left', 9, '24,80', 60, 40, 3)]
    ok = True
    with tempfile.TemporaryDirectory() as tmp, ProcessPoolExecutor(max(1, os.cpu_count() * 3 // 4)) as pool:
        runs = [(c, [pool.submit(play, tmp, s, *c) for s in range(1, seeds + 1)]) for c in cases]
        for (fall, levels, screen, flow, bias, per), jobs in runs:
            name = '%-5s %2d levels, flow %6d, bias %d, per %2d' % (fall, levels, flow, bias, per)
            try:
                got = [j.result() for j in jobs]
            except AssertionError as e:
                print('FAIL %s: %s' % (name, e))
                ok = False
                continue
            seen = collections.Counter(x for balls, _, _ in got for x in balls)
            total, p = sum(seen.values()), 1 - bias / 100
            chi = 0
            for k in range(levels + 1):
                e = total * math.comb(levels, k) * p ** k * (1 - p) ** (levels - k)
                chi += (seen[2 * k - levels] - e) ** 2 / e
            left, right = (sum(s[d] for _, s, _ in got) for d in (-1, 1))
            z = (right - p * (left + right)) / math.sqrt((left + right) * p * (1 - p))
            # about four sigma, either way
            good = abs(z) < 4 and chi < levels + 4 * math.sqrt(2 * levels) + 8
            ok &= good
            print('%s %s: %d balls a run, sides z %+.2f, bins chi2 %.1f on %d'
                  % ('ok  ' if good else 'FAIL', name, sum(n for _, _, n in got) // len(got), z, chi, levels))
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
