#!/usr/bin/env python3
"""programs/math/ against the theorems it shows, each computed here another way.

Sandpile: the picture is the one a plain loop gets, whatever the seed.
Percolation: it stops at the very stone that lets the water through.
Fifteen: every board can be undone, and only then it is solved. Loyd's: a tour
of random moves never solves it, and the parity says why.
Drunkard: every maze of a small table comes up equally often; the way is the way.

usage: tests/mathematics.py [path-to-zahradnice-headless]
"""

import collections
import math
import os
import random
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HEADLESS = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else './zahradnice-headless')
sys.path.insert(0, os.path.join(REPO, 'tools'))


def play(name, seed, size, script, *more):
    p = subprocess.run([HEADLESS, os.path.join(REPO, 'programs', 'math', name + '.cfg'),
                        '--seed', str(seed), '--screen', '%d,%d' % size, '--input', '@-',
                        '--dump-screen', '-.txt', *more],
                       input=script, capture_output=True, text=True, timeout=120)
    lines = [l.ljust(size[1]) for l in p.stdout.split('\n')[:size[0]]]
    return lines, int(re.search(r'final score=(-?\d+)', p.stderr).group(1))


def applied(path):
    """(key, row, col, head) of every rule applied."""
    with open(path) as f:
        rows = [l.rstrip('\n').split('\t') for l in f if l.startswith('apply\t')]
    return [(f[4], int(f[7]), int(f[8]), f[10]) for f in rows]


LEVELS = '0123ABCD⓪①②③'


def sandpile(job):
    name, size, seed, steps, grains, clicks = job
    rows, cols = size[0] - 1, size[1] // 2
    rng = random.Random(seed)
    script = 'T' * steps
    if clicks:      # near the middle, and faster than the pile settles
        script = 'T' * 30000 + ''.join('@%d,%d;l' % (
            size[0] // 2 + rng.randrange(-4, 5), 2 * (cols // 2 + rng.randrange(-4, 5)))
            + 'T' * 50 for _ in range(clicks)) + script
    with tempfile.NamedTemporaryFile() as t:
        play(name, seed, size, script, '--trace', t.name)
        log = applied(t.name)
    drops = [i for i, x in enumerate(log) if x[3].endswith('   1 1')]
    # a grain falls when all is quiet: look just before the last one
    last = max(i for i in drops if log[i][0] == 'T')
    lines, score = play(name, seed, size, script, '--max-steps', str(last))
    got = {(r, c): lines[r + 1][2 * c:2 * c + 2] for r in range(1, rows) for c in range(1, cols)}
    assert all(v[1] in '·⠀' and v[0] in LEVELS for v in got.values()), 'not quiet'
    pile = collections.Counter((log[i][1] - 1, log[i][2] // 2) for i in drops if i < last)
    assert sum(pile.values()) == score > grains, 'only %d grains' % score
    todo = list(pile)
    while todo:
        k = todo.pop()
        n = pile[k] // 4
        if n and k in got:
            pile[k] -= 4 * n
            for d in ((-1, 0), (1, 0), (0, -1), (0, 1)):
                pile[k[0] + d[0], k[1] + d[1]] += n
                todo.append((k[0] + d[0], k[1] + d[1]))
    bad = [k for k, v in got.items() if LEVELS.index(v[0]) % 4 != pile[k]]
    assert not bad, '%d cells differ' % len(bad)
    return score


def percolation(seed):
    with tempfile.NamedTemporaryFile() as t:
        script = 'T' * 3 + ('M' + 'T' * 300) * 501
        lines, score = play('percolation', seed, (24, 80), script, '--trace', t.name)
        gone = [(r, c) for _, r, c, h in applied(t.name) if h.startswith('==sMo')]
        end, zero = play('percolation', seed, (24, 80), script + 'x' + 'T' * 503)
    top = min(r for r, l in enumerate(lines) if 'wywy' in l)
    left = lines[top].index('wy')

    def wet(stones):
        seen, todo = set(), [(top + 1, c) for _, c in stones]
        while todo:
            r, c = todo.pop()
            if (r, c) in stones and (r, c) not in seen:
                seen.add((r, c))
                todo += [(r + 1, c), (r - 1, c), (r, c + 2), (r, c - 2)]
        return seen
    through = wet(set(gone))
    assert score == 2 * len(gone) == 2 * len(set(gone)), 'the count is off'
    assert any(r == top + 20 for r, _ in through), 'it stopped too early'
    assert not any(r == top + 20 for r, _ in wet(set(gone[:-1]))), 'it stopped too late'
    for r in range(top + 1, top + 21):
        for c in range(left, left + 50, 2):
            want = 'w' if (r, c) in through else 'o' if (r, c) in gone else 's'
            assert lines[r][c] == want, 'water where it should not be, or none'
    assert zero == 0 and all('sx' * 25 in l for l in end[top + 1:top + 21]), 'not cleared'
    return score


def board(lines):
    """Row by row, 0 for the hole."""
    at = next((r, l.index('K')) for r, l in enumerate(lines) if r and 'K' in l)
    r0, c0 = at[0] - 12, at[1] - 1 - 18
    out = []
    for i in range(16):
        r, c = r0 + i // 4 * 3, c0 + i % 4 * 6
        face = lines[r][c - 1:c + 1].strip()
        out.append(int(face) if face.isdigit() else 0)
    return out


def odd(order):
    return sum(a > b for i, a in enumerate(order) for b in order[i + 1:]) % 2


BACK = {'w': 's', 's': 'w', 'a': 'd', 'd': 'a'}


def fifteen(seed):
    import gen_fifteen as gen
    shuffle = 'T' * 80000
    with tempfile.NamedTemporaryFile() as t:
        lines, _ = play('fifteen', seed, (24, 80), shuffle, '--trace', t.name)
        moves = [(r, c) for _, r, c, h in applied(t.name) if h[4] == gen.SHAKEN_LEFT and h[3] == 'T']
    start = board(lines)
    assert sorted(start) == list(range(16)) and start[15] == 0, 'not a board'
    assert not odd(start[:15]), 'cannot be solved'
    # where the tiles went from, hence the keys that take them back
    hole = next((r - 3, l.index('K') - 1) for r, l in enumerate(lines) if r and 'K' in l)
    keys = []
    for r, c in moves:
        keys.append({(-3, 0): 'w', (3, 0): 's', (0, -6): 'a', (0, 6): 'd'}[hole[0] - r, hole[1] - c])
        hole = r, c
    undo = ''.join(BACK[k] + 'T' for k in reversed(keys))
    end, score = play('fifteen', seed, (24, 80), shuffle + undo + 'TT')
    assert score == len(moves), 'a move did not count'
    assert 'S O L V E D' in '\n'.join(end) and 'KW' not in end, 'undone, but not solved'
    early, _ = play('fifteen', seed, (24, 80), shuffle + undo[:-2] + 'TT')
    assert 'S O L V E D' not in '\n'.join(early), 'solved before the last move'
    # a click moves the tile under it, if it is next to the hole
    r, c = next((r - 3, l.index('K') - 1) for r, l in enumerate(lines) if r and 'K' in l)
    assert board(play('fifteen', seed, (24, 80), shuffle + '@%d,%d;lTT' % (r + 1, c - 8))[0]) \
        == start[:14] + [0, start[14]], 'the click'
    assert board(play('fifteen', seed, (24, 80), shuffle + '@%d,%d;lTT' % (r - 3, c - 8))[0]) \
        == start, 'a click too far'
    return start.index(1)


def loyd(seed):
    rng = random.Random(seed)
    lines, _ = play('loyd', seed, (24, 80), 'T' * 9)
    assert board(lines) == list(range(1, 14)) + [15, 14, 0], 'not his'
    lines, score = play('loyd', seed, (24, 80), 'T' * 9 + ''.join(
        rng.choice('wasd') + 'T' for _ in range(20000)))
    now = board(lines)
    hole = now.index(0)
    assert score > 1000 and 'S O L V E D' not in '\n'.join(lines)
    assert odd([n or 16 for n in now]) == ((3 - hole // 4 + 3 - hole % 4) % 2 ^ 1), 'parity'
    return score


def rooms(lines, size):
    """The open passages, as pairs of rooms."""
    R, C = (size[0] - 2) // 2, size[1] // 4 - 1
    row, col = lambda r: 2 + 2 * r, lambda c: 2 + 4 * c
    blank = ' ·'
    out = set()
    for r in range(R):
        for c in range(C):
            if c + 1 < C and lines[row(r)][col(c) + 2] in blank:
                out.add(((r, c), (r, c + 1)))
            if r + 1 < R and lines[row(r) + 1][col(c)] in blank:
                out.add(((r, c), (r + 1, c)))
    return R, C, frozenset(out)


def path(doors, a, b):
    near = collections.defaultdict(list)
    for x, y in doors:
        near[x].append(y)
        near[y].append(x)
    came, todo = {a: None}, [a]
    for x in todo:
        for y in near[x]:
            if y not in came:
                came[y] = x
                todo.append(y)
    way = [b]
    while way[-1] != a:
        way.append(came[way[-1]])
    return {tuple(sorted(p)) for p in zip(way, way[1:])}, len(came)


def drunkard(job):
    size, seed, steps = job
    lines, _ = play('drunkard', seed, size, 'T' * steps)
    R, C, doors = rooms(lines, size)
    text = ''.join(lines[1:])
    assert 'A' in text and 'B' in text and not set(text) & set('☻•○◦s░↑→↓←'), 'not over'
    assert len(doors) == R * C - 1, 'not a tree: %d doors' % len(doors)
    return doors


def way(seed):
    size = 23 + seed % 3, 80 + seed % 5
    R, C, doors = rooms(play('drunkard', seed, size, 'T' * 25000)[0], size)
    want, reached = path(doors, (0, 0), (R - 1, C - 1))
    assert reached == R * C == len(doors) + 1, 'not a maze'
    lines, _ = play('drunkard', seed, size, 'T' * 25000 + 'f' + 'T' * 1000)
    assert rooms(lines, size)[2] == want, 'not the way'
    assert ''.join(lines[1:]).count('A') == ''.join(lines[1:]).count('B') == 1, 'an end is gone'
    return len(want)


def main():
    ok = True
    with ThreadPoolExecutor(max(1, os.cpu_count() * 3 // 4)) as pool:
        small = (9, 16)         # 3 x 3 rooms: 192 mazes
        plan = [
            ('sandpile', sandpile, [(p, s, i, t, n, k) for i in range(1, 7)
                                    for p in ('sandpile', 'sandpile-digits') for s, t, n, k in
                                    (((24, 80), 150000, 500, 0), ((24, 80), 60000, 500, 400),
                                     ((13, 41), 150000, 500, 0))]),
            ('percolation', percolation, range(1, 41)),
            ('fifteen', fifteen, range(1, 25)),
            ('loyd', loyd, range(1, 9)),
            ('the way', way, range(1, 25)),
            ('drunkard', drunkard, [(small, i, 400) for i in range(1, 5761)])]
        runs = [(name, [pool.submit(f, j) for j in jobs]) for name, f, jobs in plan]
        for name, jobs in runs:
            try:
                got = [j.result() for j in jobs]
            except AssertionError as e:
                print('FAIL %s: %s' % (name, e))
                ok = False
                continue
            note = '%d runs' % len(got)
            if name == 'percolation':
                note += ', through at %.0f of 1000 on average' % (sum(got) / len(got))
            if name == 'drunkard':
                seen = collections.Counter(got)
                e = len(got) / 192
                chi = sum((n - e) ** 2 / e for n in seen.values()) + (192 - len(seen)) * e
                good = len(seen) == 192 and abs(chi - 191) < 4 * math.sqrt(2 * 191)
                note += ', %d mazes, chi2 %.0f on 191' % (len(seen), chi)
                if not good:
                    print('FAIL %s: %s' % (name, note))
                    ok = False
                    continue
            print('ok   %s: %s' % (name, note))
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
