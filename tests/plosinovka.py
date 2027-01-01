#!/usr/bin/env python3
"""programs/games/plosinovka.cfg: the scroll is exact, the square leaves no colour
behind, and the land can be crossed by jumping at the last moment.

A pilot key is added to a copy of the program: it asks for a jump when a wall
or water is right in front. Everything else is the program as shipped.
"""

import os
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CFG = os.path.join(REPO, 'programs', 'games', 'plosinovka.cfg')
TICKS, SETTLE = 1500, 700


def pilot():
    walls = ''.join('==PzP11%s\n @    @@j\n     &\n' % c for c in 'GM')
    return '\n' + walls + '==PzP11W\n @    @@j\n \n     &\n'


def play(cfg, seed, screen, events, *more):
    return subprocess.run(
        [os.path.join(REPO, 'zahradnice-headless'), '--seed', str(seed), '--screen', screen,
         '--input', '@-', *more, cfg], input=events, capture_output=True, text=True).stdout


def script(ticks, setup):
    return 'T' * setup + ('dzM' + 'T' * SETTLE) * ticks


def crossing(cfg, seed, screen, trace):
    """Distance, deaths and the longest wait for a column, all from the trace."""
    play(cfg, seed, screen, script(TICKS, 40000 if screen == '24,80' else 200000), '--trace', trace)
    dist = deaths = wait = worst = 0
    for line in open(trace):
        f = line.rstrip('\n').split('\t')
        if f[0] != 'apply':
            continue
        if f[4] == 'M':
            wait += 1
            worst = max(worst, wait)
            deaths += f[10][5:8] == '77>'
        elif f[5] == 'R' and int(f[2]) > dist:
            dist, wait = int(f[2]), 0
    return dist, deaths, worst


def cells(ansi):
    """The screen as rows of (char, paper)."""
    rows = []
    for line in ansi.split('\n'):
        row, paper = [], 0
        for esc, ch in re.findall(r'\x1b\[([\d;]*)m|(.)', line):
            if ch:
                row.append((ch, paper))
                continue
            for n in (esc or '0').split(';'):
                n = int(n or 0)
                paper = 0 if n in (0, 49) else n - 40 if 40 <= n < 48 else paper
        rows.append(row)
    return rows


def frames(cfg, seed, screen, ticks):
    rows, cols = map(int, screen.split(','))
    prev, bad = None, []
    for t in ticks:
        out = play(cfg, seed, screen, script(t, 40000), '--dump-screen', '-.ansi')
        now = [r + [(' ', 0)] * (cols - len(r)) for r in cells(out)[1:rows]]
        red = [(r, c) for r, row in enumerate(now) for c, x in enumerate(row) if x[1] == 1]
        if red:
            r0, c0 = red[0]
            if red != [(r0 + r, c0 + c) for r in (0, 1) for c in range(4)]:
                bad.append('seed %d tick %d: red cells %s' % (seed, t, red))
        else:
            bad.append('seed %d tick %d: no square' % (seed, t))
        # the square covers the sky, which is what every other cell is told by
        land = [[' ' if x[1] == 1 else x[0] for x in row] for row in now]
        if any(x[0] == ' ' and x[1] for row in now for x in row):
            bad.append('seed %d tick %d: coloured sky' % (seed, t))
        if prev:
            still = all(a[1:] == b[1:] for a, b in zip(prev, land))
            moved = all(a[2:] == b[1:-1] for a, b in zip(prev, land))
            if not (still or moved):
                bad.append('seed %d tick %d: the world tore' % (seed, t))
        prev = land
    return bad


def main():
    seeds = int(sys.argv[1]) if len(sys.argv) > 1 else 8
    ok = True
    with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(max(1, os.cpu_count() * 3 // 4)) as pool:
        cfg = os.path.join(tmp, 'pilot.cfg')
        with open(cfg, 'w') as f:
            f.write(open(CFG).read() + pilot())
        runs = [(s, scr, pool.submit(crossing, cfg, s, scr, '%s/%d-%s' % (tmp, s, scr)))
                for s in range(1, seeds + 1) for scr in ('24,80', '40,130')]
        shots = [pool.submit(frames, cfg, s, '24,80', range(t, t + 15))
                 for s in (1, 2) for t in (0, 40, 80, 120, 160, 200)]
        for s, scr, run in runs:
            dist, deaths, worst = run.result()
            good = not deaths and worst < 40 and dist > TICKS * 2 // 3
            ok &= good
            print('%s seed %d %s: %d columns, %d deaths, longest wait %d ticks'
                  % ('ok  ' if good else 'FAIL', s, scr, dist, deaths, worst))
        bad = [b for shot in shots for b in shot.result()]
    ok &= not bad
    print('\n'.join(bad[:10]) or 'ok   180 frames: exact scroll, eight red cells, clean sky')
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
