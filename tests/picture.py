#!/usr/bin/env python3
"""--save and --from: the picture is the whole state. A run cut in two, with only
the picture handed over and the dice set alike, must go on step for step as if it had not been
cut; and a picture taken, put back and taken again must be the same file."""

import os
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.join(REPO, 'zahradnice-headless')

T = 'T' * 12
HOLMES = 'T' * 200 + ''.join(c + 'T' for c in 'table') + 'T' * 300 + 'wTiTnTdT'
# program, input. Cut at several places; not at `@R,C;`, so none with a mouse place
CASES = [
    ('programs/places/cubes/heap.cfg', 'gTTTTTTTT' * 60 + '~' + T + '~' + T + 'gTTTTTTTT' * 20),
    ('programs/places/cubes/climb.cfg', 'T' * 1500 + 'gTTTz' * 200 + 'gTTTTwTeTgTTsTd' * 40),
    ('programs/places/hex/index.cfg', 'TTBTTdTTsTT' * 20),
    ('programs/living/life-steer.cfg', 'TTTTM' * 300),
    ('programs/living/petri.cfg', 'iiiii' + 'TTTTeTTTTeoTTTTeTTTTepwfd' * 12),
    ('programs/math/primes/04-packed.cfg', 'T' * 3000),
    ('programs/math/primes/06-umeo.cfg', 'T' * 300),
    ('programs/living/ants.cfg', 'T' * 1500),
    ('programs/places/zen.cfg', 'TBMT' * 100),
    ('programs/math/galton.cfg', 'M' * 5000),
    ('programs/living/chase.cfg', 'T' * 2000),
    ('programs/index.cfg', (T + 's') * 2 + 'e' + T + 's' + T + 'e' + 'T' * 400 + 'q' + T + 'q' + T),
    ('programs/games/sokoban/index.cfg', T + 's' + T + 'e' + T + ('dTTTTsTTTTaTTTTwTTTT' * 5) + 'q' + T),
    ('demos/story/study.cfg', HOLMES + 'oTwT' + 'T' * 300),
]


def run(prog, inp, name, *more):
    p = subprocess.run([BIN, *([prog] if prog else []), '--input', '@-', '--trace', name + '.trace',
                        '--save', name + '.pic', '--dump-screen', name + '.ansi', *more],
                       input=inp, capture_output=True, text=True, cwd=REPO)
    if p.returncode:
        return 'exit %d: %s' % (p.returncode, p.stderr.strip()), None, None
    with open(name + '.trace', encoding='utf-8') as f:
        steps = [l for l in f if l.startswith('apply')]
    with open(name + '.pic', encoding='utf-8') as f, open(name + '.ansi', encoding='utf-8') as shot:
        return steps, f.read(), shot.read()


def colours(ansi):
    """[(char, paper, ink and attributes unless blank)], unwritten as white on black."""
    out = []
    for line in ansi.split('\n')[1:]:
        ink, paper, attrs = 7, 0, ()
        for esc, ch in re.findall(r'\x1b\[([\d;]*)m|(.)', line):
            if ch:
                out.append((ch, paper, ch != ' ' and (ink, attrs)))
                continue
            for n in (int(n or 0) for n in esc.split(';')):
                if n == 0:
                    ink, paper, attrs = 7, 0, ()
                elif n < 10:
                    attrs += (n,)
                elif n < 40:
                    ink = n - 30
                else:
                    paper = n - 40
    return out


def case(tmp, prog, inp, seed):
    base = os.path.join(tmp, '%s-%d' % (prog.replace('/', '-'), seed))
    how = ('--seed', str(seed), '--screen', '24,80')
    total = 0
    for part in (1, 3, 5, 6):
        cut = len(inp) * part // 7
        name = '%s-%d' % (base, part)
        whole, last, shot = run(prog, inp, name, *how, '--reseed-after', str(cut))
        a, mid, _ = run(prog, inp[:cut], name + 'a', *how)
        b, end, seen = run(prog, inp[cut:], name + 'b', '--seed', str(seed), '--from', name + 'a.pic')
        _, again, _ = run(None, '', name + 'c', '--from', name + 'a.pic')
        if None in (last, mid, end, again):
            return prog, 'a run failed: %s' % [x for x in (whole, a, b) if isinstance(x, str)]
        total += len(b)
        if a + b != whole:
            n = next((i for i, (x, y) in enumerate(zip(a + b, whole)) if x != y), min(len(a + b), len(whole)))
            return prog, 'cut at step %d, goes another way at step %d' % (len(a), n)
        if end != last:
            return prog, 'cut at step %d, ends in another picture' % len(a)
        if colours(seen) != colours(shot):
            return prog, 'cut at step %d, ends in other colours' % len(a)
        if again != mid:
            return prog, 'the picture at step %d changes when put back' % len(a)
    return prog, None if total > 10 else 'only %d steps after the cuts' % total


def main():
    ok = True
    with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(max(1, os.cpu_count() * 3 // 4)) as pool:
        for prog, bad in pool.map(lambda c: case(tmp, *c), [(*c, s) for c in CASES for s in (1, 2)]):
            ok &= not bad
            print('%s picture/%s%s' % ('FAIL' if bad else 'PASS', prog, ': ' + bad if bad else ''))
        # the picture before stays
        two = os.path.join(tmp, 'two')
        one = run('programs/living/ants.cfg', 'T' * 50, two)[1]
        run(None, 'T' * 50, two)
        good = open(two + '.pic~').read() == one != open(two + '.pic').read()
        ok &= good
        print('%s picture/the one before is kept' % ('PASS' if good else 'FAIL'))
        # not a picture: said so, and left alone
        junk = os.path.join(tmp, 'junk')
        with open(junk, 'w') as f:
            f.write('my diary\n')
        p = subprocess.run([BIN, 'programs/places/zen.cfg', '--input', 'T', '--save', junk], capture_output=True, cwd=REPO)
        good = p.returncode == 1 and open(junk).read() == 'my diary\n'
        ok &= good
        print('%s picture/another file is not written over' % ('PASS' if good else 'FAIL'))
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
