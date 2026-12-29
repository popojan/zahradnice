#!/usr/bin/env python3
"""programs/places/cubes: whatever happens to it, the screen stays a heap of cubes.

Random growth, mouse edits and trips to still.cfg and back; then everything
settles and each block must be a legal state for its slant, each triangle must
agree with the one it forms a face with, and the number of top faces must not
have moved -- no local change can alter it on a screen that wraps.

Then somebody walks on it: each step, by key or click, must do
what the height difference says, counted off the screen in sides of cubes, and
nothing may be left behind, not even a colour.

usage: tests/cubes.py [path-to-zahradnice-headless]
"""

import os
import random
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HEADLESS = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else './zahradnice-headless')
CFG = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                   'programs', 'places', 'cubes', 'heap.cfg')
CLIMB = CFG.replace('heap', 'climb')
MENU = CFG.replace('cubes' + os.sep + 'heap', 'index')
STATES = {'\\': {'█▄▄ ': 'TL', ' ▀▀█': 'LT', ' TT ': 'TT', '█LL█': 'LL', '█RR█': 'RR'},
          '/': {' ▄▄█': 'TR', '█▀▀ ': 'RT', ' TT ': 'TT', '█RR█': 'RR', '█LL█': 'LL'}}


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


def run(size, seed, script, cfg=CFG, dump='-.txt'):
    p = subprocess.run([HEADLESS, cfg, '--seed', str(seed),
                        '--param', 'DOWN=%d' % (seed % 2), '--screen', '%d,%d' % size,
                        '--input', '@-', '--dump-screen', dump],
                       input=script, capture_output=True, text=True, timeout=60)
    return p.stdout


def case(job):
    size, seed = job
    rng = random.Random(seed)

    def clicks(n):
        return ''.join('@%d,%d;%s' % (rng.randrange(1, size[0]), rng.randrange(size[1]),
                                      rng.choice('+-')) + 'T' * rng.randrange(12)
                       for _ in range(n))
    settle = 'T' * 4000
    bad0, tops0 = heap(run(size, seed, 'gT' * 1500 + '~' + settle), *size)
    # `~` in the middle of things: orders are pending when still.cfg takes over
    script = ('gTTTTTTTT' * 4500 + clicks(200) + '~' + clicks(200) + '~') * 2 + '~' + settle
    bad, tops = heap(run(size, seed, script), *size)
    return size, seed, bad0 + bad, tops0, tops


def paint(dump, size):
    """A colour dump as plain text, and the cells whose ink is wrong."""
    INK, plain, bad = {'T': 7, 'L': 6, 'R': 4}, [], []
    fg, bg = 7, 0
    for r, line in enumerate(dump.split('\n')[:(size[0] - 1) // 2 * 2 + 1]):
        plain.append('')
        for codes, ch in re.findall('\x1b\\[([0-9;]*)m|(.)', line):
            for code in map(int, codes.split(';')) if codes and not ch else ():
                fg, bg = ((7, 0) if code == 0 else (code - 30, bg) if 30 <= code < 38
                          else (fg, code - 40) if 40 <= code < 48 else (fg, bg))
            if not ch:
                continue
            c = len(plain[-1])
            plain[-1] += ch
            side = 6 if (r - 1 + c // 4) % 2 else 4         # L shares blocks with \\
            ok = (fg == bg == INK[ch] if ch in INK else bg == 7 if ch == ' '
                  else (fg, bg) == (1, 7) if ch == '▇' else (fg, bg) == (side, 7)
                  if ch in '▀▄' else fg in (4, 6))
            if r and c < size[1] // 8 * 8 and not ok:
                bad.append('%r in %d on %d at %d,%d' % (ch, fg, bg, r, c))
    return '\n'.join(plain), bad


def lift(screen, size):
    """The climber's left cell, and the screen without the climber."""
    lines = [l.ljust(size[1]) for l in screen.split('\n')]
    R, C = (size[0] - 1) // 2 * 2, size[1] // 8 * 8
    at = {(r, c) for r in range(1, R + 1) for c in range(C) if lines[r][c] == '▇'}
    here = [(r, c) for r, c in at if at == {(r, c), (r, (c + 1) % C)}]
    for r, c in at:                     # it stands on nothing but blanks
        lines[r] = lines[r][:c] + ' ' + lines[r][c + 1:]
    return (here or [None])[0], '\n'.join(lines)


def rise(screen, at, key, size):
    """Height of the next top that way, less our own, in sides of cubes."""
    R, C = (size[0] - 1) // 2 * 2, size[1] // 8 * 2
    lines = [l.ljust(size[1]) for l in screen.split('\n')]
    up, s = key in 'we', (at[1] // 4 + (key in 'ed')) % C
    # the triangle across the edge, and from there on up or down the strip
    r, n = at[0] - 1 + (-1 if up else 1), 0
    while True:
        block = lines[r % R + 1][4 * s:4 * s + 4]
        face = STATES['\\' if (r % R + s) % 2 else '/'][block][1]
        if face == 'T':
            return (n // 2) * (1 if up else -1)
        n, r = n + 1, r + (-1 if up else 1)


def walk(job):
    size, seed = job
    rng, bad = random.Random(seed), []
    # rain, until its cloud has been everywhere, in mid-splash; then let the
    # heap grow around and under the climber, and stop
    script = ('T' * 9000 + 'gTTTTTTTTTz' * (size[0] * size[1] // 4) + 'T' * 900
              + 'gTTTTTTTTTTTT' * 300 + 'T' * 200)
    before, stain = paint(run(size, seed, script, CLIMB, '-.ansi'), size)
    if stain:
        return size, seed, stain, set()
    seen = set()
    for i in range(60):
        at, ground = lift(before, size)
        if not at:
            return size, seed, ['no climber before step %d' % i], seen
        wrong, _ = heap(ground, *size)
        key = rng.choice('wesd')
        h = rise(ground, at, key, size)
        R, C = (size[0] - 1) // 2 * 2, size[1] // 8 * 8
        goal, act = at, key
        if abs(h) <= 1:
            goal = ((at[0] - 1 + (-1 if key in 'we' else 1) - 2 * h) % R + 1,
                    (at[1] + (4 if key in 'ed' else -4)) % C)
            if rng.random() < .5:       # click it instead, anywhere on its top
                act = '@%d,%d;>' % ((goal[0] - 1 + rng.randrange(2)) % R + 1,
                                    (goal[1] - 3 + rng.randrange(8)) % C)
        script += act
        after, stain = paint(run(size, seed, script, CLIMB, '-.ansi'), size)
        went, left = lift(after, size)
        if stain or wrong or went != goal or left.split('\n')[1:] != ground.split('\n')[1:]:
            bad.append('step %d %s, height %+d: %s -> %s, not %s %s'
                       % (i, act, h, at, went, goal, (stain + wrong)[:2]))
            break
        seen.add(max(-2, min(2, h)))
        before = after
    return size, seed, bad, seen


jobs = [(size, seed) for size in ((24, 80), (27, 130), (41, 100)) for seed in (1, 2, 3)]
failed = 0
with ThreadPoolExecutor(4) as pool:
    for size, seed, bad, tops0, tops in pool.map(case, jobs):
        ok = not bad and tops == tops0 > 0
        failed += not ok
        print('%s cubes/%dx%d-seed%d%s' % ('PASS' if ok else 'FAIL', *size, seed,
              '' if ok else ': tops %d -> %d %s' % (tops0, tops, bad[:3])))
    met = set()
    for size, seed, bad, seen in pool.map(walk, jobs):
        failed += bool(bad)
        met |= seen
        print('%s climb/%dx%d-seed%d%s' % ('FAIL' if bad else 'PASS', *size, seed,
              ': ' + bad[0] if bad else ''))
    ok = met == {-2, -1, 0, 1, 2}
    failed += not ok
    print('%s climb/met every height%s' % ('PASS' if ok else 'FAIL', '' if ok else ': %s' % met))
    # from the menu, whose letters are matter as well
    for name, entry, size in (('Cubes', 3, (24, 80)), ('Climb', 4, (24, 80)), ('Climb', 4, (33, 97))):
        out = run(size, 1, 'TTTT' + 's' * entry + 'e' + 'T' * 9000 + 'gTTTTTTTTTTz' * 1500 + 'T' * 300,
                  MENU)
        me, ground = lift(out, size)
        bad = heap(ground, *size)[0]
        ok = not bad and bool(me) == (name == 'Climb')
        failed += not ok
        print('%s menu/%s-%dx%d%s' % ('PASS' if ok else 'FAIL', name, *size,
              '' if ok else ': climber %s %s' % (me, bad[:1])))
sys.exit(1 if failed else 0)
