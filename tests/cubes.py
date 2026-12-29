#!/usr/bin/env python3
"""programs/cubes: whatever happens to it, the screen stays a heap of cubes.

Random growth, mouse edits and trips to still.cfg and back; then everything
settles and each block must be a legal state for its slant, each triangle must
agree with the one it forms a face with, and the number of top faces must not
have moved -- no local change can alter it on a screen that wraps.

usage: tests/cubes.py [path-to-zahradnice-headless]
"""

import os
import random
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HEADLESS = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else './zahradnice-headless')
CFG = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                   'programs', 'cubes', 'index.cfg')
STATES = {'\\': {' ▀▀█': 'TL', '█▄▄ ': 'LT', 'TTTT': 'TT', 'LLLL': 'LL', 'RRRR': 'RR'},
          '/': {'█▀▀ ': 'TR', ' ▄▄█': 'RT', 'TTTT': 'TT', 'RRRR': 'RR', 'LLLL': 'LL'}}


def heap(screen, rows, cols):
    """(what is wrong, number of top triangles) for a settled screen."""
    R, C = (rows - 1) // 2 * 2, cols // 8 * 2
    lines = [l.ljust(cols) for l in screen.split('\n')[1:R + 1]]
    state, bad = {}, []
    for r in range(R):
        for s in range(C):
            block = lines[r][4 * s:4 * s + 4]
            state[r, s] = STATES['\\' if (r + s) % 2 else '/'].get(block)
            if not state[r, s]:
                return ['block %r at row %d col %d' % (block, r + 1, 4 * s)], 0
    tops = 0
    for (r, s), (_, below) in state.items():
        if below != state[(r + 1) % R, s][0]:
            bad.append('torn at row %d col %d' % (r + 1, 4 * s))
        if below == 'T':
            tops += 1
            if state[r, (s + (-1 if (r + s) % 2 else 1)) % C][1] != 'T':
                bad.append('half a top at row %d col %d' % (r + 1, 4 * s))
    return bad, tops


def run(size, seed, script):
    p = subprocess.run([HEADLESS, CFG, '--seed', str(seed),
                        '--param', 'DOWN=%d' % (seed % 2), '--screen', '%d,%d' % size,
                        '--input', '@-', '--dump-screen', '-.txt'],
                       input=script, capture_output=True, text=True, timeout=60)
    return p.stdout


def case(job):
    size, seed = job
    rng = random.Random(seed)

    def clicks(n):
        return ''.join('@%d,%d;%s' % (rng.randrange(1, size[0]), rng.randrange(size[1]),
                                      rng.choice('bd')) + 'T' * rng.randrange(12)
                       for _ in range(n))
    settle = 'T' * 4000
    bad0, tops0 = heap(run(size, seed, 'T' * 1500 + '~' + settle), *size)
    # `~` in the middle of things: orders are pending when still.cfg takes over
    script = ('T' * 40000 + clicks(200) + '~' + clicks(200) + '~') * 2 + '~' + settle
    bad, tops = heap(run(size, seed, script), *size)
    return size, seed, bad0 + bad, tops0, tops


jobs = [(size, seed) for size in ((24, 80), (27, 130), (41, 100)) for seed in (1, 2, 3)]
failed = 0
with ThreadPoolExecutor(4) as pool:
    for size, seed, bad, tops0, tops in pool.map(case, jobs):
        ok = not bad and tops == tops0 > 0
        failed += not ok
        print('%s cubes/%dx%d-seed%d%s' % ('PASS' if ok else 'FAIL', *size, seed,
              '' if ok else ': tops %d -> %d %s' % (tops0, tops, bad[:3])))
sys.exit(1 if failed else 0)
