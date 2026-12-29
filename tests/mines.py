#!/usr/bin/env python3
"""programs/games/mines.cfg played to the end, against a referee that can count.

Every hidden number is the number of mines around it; opening every safe cell
wins, and nothing short of that does; a mine ends it; a flag protects its cell
and comes off without a trace.

usage: tests/mines.py [path-to-zahradnice-headless]
"""

import os
import random
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HEADLESS = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else './zahradnice-headless')
CFG = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                   'programs', 'games', 'mines.cfg')
SETTLE = 'TTW' * 3000           # the slow clock runs while the field is laid, too
WAVE = ('W' * 40 + 'T' * 40) * 60


def play(size, seed, script):
    p = subprocess.run([HEADLESS, CFG, '--seed', str(seed), '--screen', '%d,%d' % size,
                        '--input', '@-', '--dump-screen', '-.txt'],
                       input=SETTLE + script, capture_output=True, text=True, timeout=60)
    lines = [l.ljust(size[1]) for l in p.stdout.split('\n')[1:size[0]]]
    return {(r, c): lines[r][3 * c:3 * c + 3]
            for r in range(size[0] - 1) for c in range(size[1] // 3)}


def click(cell, key):
    return '@%d,%d;%s' % (cell[0] + 1, 3 * cell[1] + 1, key)


def case(job):
    size, seed = job
    rng, bad = random.Random(seed), []

    def expect(what, ok):
        if not ok:
            bad.append(what)
    R, C = size[0] - 1, size[1] // 3
    field = play(size, seed, '')
    mines = [k for k, v in field.items() if v[0] == 'm']
    safe = [k for k in field if k not in mines]
    count = {(r, c): sum(((r + i) % R, (c + j) % C) in mines
                         for i in (-1, 0, 1) for j in (-1, 0, 1) if i or j)
             for r, c in safe}
    expect('counts', all(field[k][0] == 'abcdefghi'[count[k]] for k in safe))

    rng.shuffle(safe)
    # one that no blank will open on its own
    last = next(k for k in safe if all(
        count.get(((k[0] + i) % R, (k[1] + j) % C)) != 0
        for i in (-1, 0, 1) for j in (-1, 0, 1)))
    most = ''.join(click(k, 'l') + 'T' * 30 for k in safe if k != last) + SETTLE
    end = play(size, seed, most + WAVE)
    expect('all but one opened', all(end[k][0] == '·12345678'[count[k]]
                                     for k in safe if k != last))
    expect('not won yet', not any('"' in v for v in end.values()))
    end = play(size, seed, most + click(last, 'l') + SETTLE + WAVE)
    expect('won', all(v[1] == '"' for v in end.values())
           and all(end[k][0] == '*' for k in mines))

    end = play(size, seed, click(mines[0], 'l') + WAVE)
    expect('lost', all(v[1] == '.' for v in end.values())
           and all(end[k][0] == '*' for k in mines))

    # SPACE is a click on any covered cell: one of them, mines included, flags not
    flags = ''.join(click(k, 'r') for k in mines)
    end = play(size, seed, flags + ('~' + 'T' * 300) * len(field) + SETTLE + WAVE)
    expect('SPACE spares flags', all(v[1] == '"' for v in end.values()))
    end = play(size, seed, '~' * len(field) + SETTLE + WAVE)
    expect('SPACE finds mines', any(v[0] == '*' for v in end.values())
           and not any(v[1] == '"' for v in end.values()))

    some = mines[:3] + safe[:3]
    flag = ''.join(click(k, 'r') for k in some)
    end = play(size, seed, flag + ''.join(click(k, 'l') for k in some))
    expect('flagged', all(end[k][0] in 'PР' for k in some))
    expect('unflagged', play(size, seed, flag * 2) == field)
    return size, seed, bad


failed = 0
with ThreadPoolExecutor(4) as pool:
    jobs = [(size, seed) for size in ((24, 80), (17, 50), (12, 61)) for seed in (1, 2, 3)]
    for size, seed, bad in pool.map(case, jobs):
        failed += bool(bad)
        print('%s mines/%dx%d-seed%d%s' % ('FAIL' if bad else 'PASS', *size, seed,
              ': ' + ', '.join(bad) if bad else ''))
sys.exit(1 if failed else 0)
