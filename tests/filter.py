#!/usr/bin/env python3
"""A program that prints is a filter: its clocks run until nothing applies, then it
reads a key, and stdout is what it prints and nothing else.

usage: tests/filter.py [path-to-zahradnice-headless]
"""

import os
import random
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BINARY = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(REPO, 'zahradnice-headless'))
DEMO = os.path.join(REPO, 'demos', '11-filter.cfg')
FABRIC = os.path.join(REPO, 'experiments', 'fabric', 'filter.cfg')
PRIMES = os.path.join(REPO, 'programs', 'math', 'primes', 'primes.cfg')
failures = []


def check(label, got, want):
    ok = got == want
    print('%s %s%s' % ('PASS' if ok else 'FAIL', label, '' if ok else ': got %r, want %r' % (got, want)))
    if not ok:
        failures.append(label)


def run(cfg, keys, *flags):
    p = subprocess.run([BINARY, cfg, '--seed', '1', *flags], input=keys, capture_output=True, text=True, timeout=60)
    return p.stdout, p.stderr


def main():
    check('a filter prints its answers and nothing else', run(DEMO, '(()()).\n((). )(. () .'),
          ('balanced\nno\nno\nbalanced\n', ''))
    check('spelled-out input ticks by hand, and is still heard', run(DEMO, None, '--input', 'T()T.')[0], 'balanced\n')
    check('--until does not stop at a print', run(DEMO, None, '--input', 'T()T.(.T.', '--until', 'T')[0],
          'balanced\nno\nbalanced\n')
    out = run(DEMO, '().((', '--dump-screen', '-.txt')[0]
    check('a dump asked for comes after the answers', (out[:9], '|((_' in out), ('balanced\n', True))

    with open('/dev/full', 'w') as full:
        p = subprocess.run([BINARY, DEMO], input=b'.', stdout=full, stderr=subprocess.DEVNULL)
    check('a failed write is an error', p.returncode, 1)

    # the answer is out before the next key is there
    p = subprocess.Popen([BINARY, DEMO], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    talk = []
    for ask in ('().', '(.', '.'):
        p.stdin.write(ask)
        p.stdin.flush()
        talk.append(p.stdout.readline())
    p.stdin.close()
    check('question and answer', (talk, p.wait(timeout=10)), (['balanced\n', 'no\n', 'balanced\n'], 0))

    for top in (1, 2, 100, 2000):
        want = [str(n) for n in range(2, top + 1) if all(n % d for d in range(2, int(n ** .5) + 1))]
        check('primes up to %d' % top, run(PRIMES, '', '--param', 'MAX=%d' % top)[0].split('\n')[:-1], want)

    # what it cannot do it says, and fails: 11 rows hold 32 divisors, the next prime is 137, sure up to 100 * 100
    for name, flags, last in (('more digits than there are', ('--param', 'MAX=1234567'), []),
                              ('a screen too small', ('--param', 'MAX=12000', '--screen', '11,80'), ['9973'])):
        p = subprocess.run([BINARY, PRIMES, *flags], stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=60)
        check('%s is a failure' % name, (p.returncode, p.stdout.split()[-1:], p.stderr.count('\n')), (1, last, 1))
    p = subprocess.run([BINARY, PRIMES, '--param', 'MAX=9999', '--screen', '11,80'],
                       stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=60)
    check('but not before it matters', (p.returncode, len(p.stdout.split()), p.stderr), (0, 1229, ''))

    # a line is out when it is said, not when a block is full: the sieve is far from done when its reader leaves
    p = subprocess.Popen([BINARY, PRIMES, '--seed', '1', '--trace', '/dev/stderr'], stdin=subprocess.DEVNULL,
                         stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    first = [p.stdout.readline() for _ in range(5)]
    p.stdout.close()
    steps = sum(l.startswith('apply') for l in p.stderr)
    check('the sieve ends with its reader', (first[-1], p.wait(timeout=10), steps < 20000), ('11\n', -13, True))

    with tempfile.TemporaryDirectory() as tmp:
        def program(name, text):
            path = os.path.join(tmp, name)
            with open(path, 'w', encoding='utf-8') as f:
                f.write(text)
            return path

        # never settles, never reads; ends with its reader
        p = subprocess.Popen([BINARY, program('yes.cfg', '#timing T 0\n#control Y print áno ✓\\n\n^\n^acc\n=YaTb\n=YbTa\n@@@\n')],
                             stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, encoding='utf-8')
        lines = [p.stdout.readline() for _ in range(3000)]
        p.stdout.close()
        check('a program that never settles generates', (set(lines), p.wait(timeout=10)), ({'áno ✓\n'}, -13))
        p.stdin.close()

        # 100 ms and 250 ms, five and two rewrites to do, then a key
        clocks = program('clocks.cfg', '#timing M 100\n#timing B 250\n#control m print m\n#control b print B\n#control k print k\n'
                         '^\n^1cc\n^6ll\n' + ''.join('=m%dM%d\n@@@\n' % (i, i + 1) for i in range(1, 5))
                         + '=b6B7\n=b7B8\n=k8k9\n@@@\n')
        check('clocks tick in the order of their intervals', run(clocks, 'k')[0], 'mmBmmBk')

        # taught through the pipe, then asked by another run that starts from its picture
        rng = random.Random(5)
        bits = [''.join(rng.choice('01') for _ in range(8)) for _ in range(2500)]
        for name, label in (('b1 xor b2', lambda b: str(int(b[0] != b[1]))), ('b3 = b7', lambda b: str(int(b[2] == b[6])))):
            jobs.append((name, label, bits, os.path.join(tmp, name.replace(' ', '') + '.ansi')))
        with ThreadPoolExecutor(2) as pool:
            for name, answers, asked in pool.map(learn, jobs):
                check('one answer a record, %s' % name, len(answers), len(bits))
                check('%s is learned' % name, sum(answers[-500:]) >= 490 or sum(answers[-500:]), True)
                check('%s is kept in the picture' % name, sum(asked) >= 250 or sum(asked), True)

    print('----\nfilter: %s' % ('FAILED (%d)' % len(failures) if failures else 'all passed'))
    return 1 if failures else 0


jobs = []


def learn(job):
    name, label, bits, picture = job
    said = run(FABRIC, ''.join('%s %s\n' % (b, label(b)) for b in bits), '--screen', '36,30', '--save', picture)[0].split()
    every = [format(x, '08b') for x in range(256)]
    asked = run(FABRIC, ''.join(b + ' .\n' for b in every), '--from', picture)[0].split()
    return name, [s == label(b) for s, b in zip(said, bits)], [s == label(b) for s, b in zip(asked, every)]


if __name__ == '__main__':
    sys.exit(main())
