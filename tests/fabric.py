#!/usr/bin/env python3
"""The annotated learning fabric is the plain one: same seed, same rewrites, whatever is
written beside it. And its keys: a step is a rewrite, M stops at a stage, B at an answer.

usage: tests/fabric.py [path-to-zahradnice-headless]
"""

import os
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FABRIC = os.path.join(REPO, 'experiments', 'fabric')
NOTED = os.path.join(FABRIC, 'annotated.cfg')
BINARY = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(REPO, 'zahradnice-headless'))
PAINT = sum(l.startswith('=') for l in open(NOTED, encoding='utf-8')) - 1    # rewrites before the fabric is built
failures = []


def check(label, ok, saw=''):
    print('%s %s%s' % ('PASS' if ok else 'FAIL', label, '' if ok else ': %s' % (saw,)))
    if not ok:
        failures.append(label)


def run(cfg, keys, seed=1):
    """(events, score, screen without the status line)"""
    p = subprocess.run([BINARY, cfg, '--seed', str(seed), '--screen', '36,80', '--input', '@-', '--dump-screen', '-.txt'],
                       input=keys, capture_output=True, text=True, timeout=300)
    n, score = re.search(r'run: (\d+) events, final score=(-?\d+)', p.stderr).groups()
    return int(n), int(score), p.stdout.split('\n')[1:]


def fabric(screen):
    """Input row and rows, without captions; the registers are elsewhere and compared by the score."""
    return [l[:10 if i == 0 else 20].rstrip() for i, l in enumerate(screen[:34])]


def panel(screen):
    text = '\n'.join(screen)
    stage = re.search(r'▸ (\d)', text)
    return int(stage[1]) if stage else 0, '‖ paused' in text, '▶ running' in text


def main():
    with tempfile.TemporaryDirectory() as tmp:
        # the plain fabric, made to wait as many draws as the panel takes to paint
        plain = os.path.join(tmp, 'plain.cfg')
        with open(os.path.join(FABRIC, 'keep-free.cfg'), encoding='utf-8') as f:
            text = f.read()
        assert text.count('^⣿ul') == 1
        wait = [chr(0xF000 + i) for i in range(PAINT)] + ['⣿']
        with open(plain, 'w', encoding='utf-8') as f:
            f.write(text.replace('^⣿ul', '^%sul' % wait[0]))
            for a, b in zip(wait, wait[1:]):
                f.write('==%sT%s78   0 1\n@@@\n' % (a, b))
        jobs = [(cfg, 'T' * n, seed) for seed, n in ((1, 777), (2, 30000), (3, 150000)) for cfg in (plain, NOTED)]
        with ThreadPoolExecutor(4) as pool:
            got = list(pool.map(lambda j: run(*j), jobs))
        for i in range(0, len(jobs), 2):
            a, b = got[i], got[i + 1]
            check('annotated learns step for step like the plain one, %d rewrites' % len(jobs[i][1]),
                  a[:2] == b[:2] and fabric(a[2]) == fabric(b[2]), (a[:2], b[:2]))

    # the formula beside a row is the row
    for line in got[-1][2][2:33:2]:
        want = sorted('%sb%d' % ('¬' * (c > 9), c % 9) for c in range(1, 18) if line[c] == 'X')
        said = line[22:32].replace(' ', '').split('∧')
        vote = line[18].translate(str.maketrans('.¹²³⁴⁵⁶⁷⁸₁₂₃₄₅₆₇₈', '01234567812345678'))
        sign = 'yes' if line[18] in '¹²³⁴⁵⁶⁷⁸' else 'no' if line[18] != '.' else ''
        ok = sorted(said) == want or len(want) < 2                  # still being drawn
        if not (ok and line[33:38].split() == ([sign, vote] if sign else [])):
            check('the caption of a row', False, line)
            break
    else:
        check('every caption says what its row is', True)

    base = 'T' * 2000
    n0 = run(NOTED, base)[0]
    n, _, screen = run(NOTED, base + '~' + 'T')
    check('paused, the clock stands still', (n - n0, panel(screen)[1:]) == (1, (True, False)), (n - n0, panel(screen)))
    n, _, screen = run(NOTED, base + '~~' + 'T' * 7)
    check('and goes on', (n - n0, panel(screen)[1:]) == (9, (False, True)), (n - n0, panel(screen)))
    seen, keys = [], base + '~'
    for _ in range(9):
        keys += 'M' + 'T' * 1500
        _, score, screen = run(NOTED, keys)
        seen.append(panel(screen)[0])
        if not panel(screen)[1]:
            break
    start = seen[0]
    check('M goes from stage to stage', seen == [(start - 1 + i) % 4 + 1 for i in range(9)], seen)
    seen, keys = [], base
    for _ in range(4):
        keys += 'b' + 'T' * 3000
        _, _, screen = run(NOTED, keys)
        seen.append((panel(screen)[:2], bool(re.search('4 teach   (yes|no), (right|wrong)', '\n'.join(screen)))))
    check('B goes from answer to answer', seen == [((4, True), True)] * 4, seen)
    _, _, screen = run(NOTED, base + '3' + 'T' * 50 + '~' + '2' + 'T' * 50)
    text = '\n'.join(screen)
    check('a new speed keeps the fabric and the pause', '2 normal' in text and '‖ paused' in text, text)
    print('----\nfabric: %s' % ('FAILED (%d)' % len(failures) if failures else 'all passed'))
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
