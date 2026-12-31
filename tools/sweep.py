#!/usr/bin/env python3
"""One program, many seeds: what is on the final screens, characters with their colours.

    tools/sweep.py snake.cfg '(w (0 3)*18 a 0 3)*20-60' --until 3 --seeds 200 --expect G=0

Input: characters are triggers, spaces only separate. `[abc]` one of these at random, `( )` a
group, `*N` or `*N-M` repeats what is before it, chosen anew each time; `\\` escapes. `--until 6`
feeds `6` until nothing applies, so that one `6` settles a whole phase.

The table says in how many runs each look was seen and how many cells had it: a look in a few
runs only, or with a count that grows, is a trace of something. `--expect CHARS=N[-M]` counts
cells with any of the characters, in any colour; runs that differ are listed, the first is
shown, and the exit status is 1.
"""

import argparse
import collections
import os
import random
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

from term import look, parse

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def compile_input(s):
    """The input language to a function from a random generator to a string."""
    pos = 0

    def times(item):
        nonlocal pos
        m = re.compile(r'\*(\d+)(?:-(\d+))?').match(s, pos)
        if not m:
            return item
        pos = m.end()
        lo, hi = int(m[1]), int(m[2] or m[1])
        return times(lambda r: ''.join(item(r) for _ in range(r.randint(lo, hi))))

    def sequence(closing):
        nonlocal pos
        items = []
        while pos < len(s):
            c = s[pos]
            pos += 1
            if c == ')' and closing:
                return lambda r: ''.join(i(r) for i in items)
            if c.isspace():
                continue
            if c in ')]*':
                sys.exit('input: `%s` out of place at %d' % (c, pos))
            if c == '(':
                item = sequence(True)
            elif c == '[':
                end = s.find(']', pos)
                if end <= pos:
                    sys.exit('input: `[` without its characters and `]`')
                item = (lambda cs: lambda r: r.choice(cs))(s[pos:end])
                pos = end + 1
            else:
                if c == '\\' and pos < len(s):
                    c = s[pos]
                    pos += 1
                item = (lambda ch: lambda r: ch)(c)
            items.append(times(item))
        if closing:
            sys.exit('input: `(` is not closed')
        return lambda r: ''.join(i(r) for i in items)

    return sequence(False)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('program')
    ap.add_argument('input')
    ap.add_argument('--seeds', type=int, default=100)
    ap.add_argument('--first', type=int, default=1, help='the first seed')
    ap.add_argument('--expect', nargs='+', default=[], metavar='CHARS=N[-M]')
    ap.add_argument('--until', default='', help='triggers run until nothing applies')
    ap.add_argument('--screen', default='24,80')
    ap.add_argument('--param', action='append', default=[])
    ap.add_argument('--show', type=int, metavar='SEED', help='print the final screen of one seed only')
    ap.add_argument('--binary', default=os.path.join(REPO, 'zahradnice-headless'))
    a = ap.parse_args()
    make = compile_input(a.input)
    rows, cols = map(int, a.screen.split(','))
    expect = []
    for e in a.expect:
        m = re.fullmatch(r'(.+)=(\d+)(?:-(\d+))?', e)
        if not m:
            sys.exit('--expect wants CHARS=N or CHARS=N-M, not ' + e)
        expect.append((m[1], int(m[2]), int(m[3] or m[2])))
    flags = ['--screen', a.screen, '--input', '@-', '--dump-screen', '-.ansi']
    if a.until:
        flags += ['--until', a.until]
    for p in a.param:
        flags += ['--param', p]

    def run(seed):
        # Seed 0 means the time to the engine.
        keys = make(random.Random(seed))
        r = subprocess.run([a.binary, a.program, '--seed', str(seed), *flags], input=keys,
                           capture_output=True, text=True)
        if r.returncode:
            return seed, None, r.stderr.strip()
        return seed, parse(r.stdout, rows, cols)[1:], ''     # row 0 is the status line

    def seen(cell):             # a cell never written has the engine's own colours
        c, fg, bg, at = cell
        return look((c, '7' if fg == '-' else fg, '0' if bg == '-' else bg, at))

    def text(screen):
        return '\n'.join(''.join(c[0] for c in row).rstrip() for row in screen)

    if a.show is not None:
        seed, screen, err = run(a.show)
        print(err or text(screen))
        return 1 if err else 0
    if a.first < 1:
        sys.exit('seeds start at 1')
    with ThreadPoolExecutor(os.cpu_count()) as ex:
        runs = list(ex.map(run, range(a.first, a.first + a.seeds)))
    dead = [(s, e) for s, scr, e in runs if scr is None]
    if dead:
        print('%d runs failed, seed %d: %s' % (len(dead), *dead[0]))
    done = [(s, scr) for s, scr, _ in runs if scr is not None]

    looks, bad = collections.defaultdict(dict), []
    for seed, screen in done:
        for l, n in collections.Counter(seen(c) for row in screen for c in row).items():
            looks[l][seed] = n
        wrong = []
        for chars, lo, hi in expect:
            n = sum(c[0] in chars for row in screen for c in row)
            if not lo <= n <= hi:
                wrong.append('%s=%d' % (chars, n))
        if wrong:
            bad.append((seed, ' '.join(wrong), screen))
    print('look  fg/bg        runs   cells        first seed')
    for l, by in sorted(looks.items(), key=lambda x: -len(x[1])):
        print("'%s'  %-10s %6d   %-12s %d" % (l[0], '%s/%s%s' % (l[1], l[2], ''.join('+%d' % x for x in l[3])), len(by),
              '%d' % min(by.values()) if min(by.values()) == max(by.values()) else '%d-%d' % (min(by.values()), max(by.values())), min(by)))
    if expect:
        print('%d of %d runs as expected' % (len(done) - len(bad), len(runs)))
        for seed, wrong, _ in bad[:10]:
            print('  seed %d: %s' % (seed, wrong))
        if bad:
            print(text(bad[0][2]))
    return 1 if bad or dead else 0


if __name__ == '__main__':
    sys.exit(main())
