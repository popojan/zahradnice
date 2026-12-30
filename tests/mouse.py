#!/usr/bin/env python3
"""A mouse event is a trigger with a place, and drawing happens in frames.

Headless, `@R,C;` before a trigger gives it the place:
  * only anchors in the pointed #grid tile fire, by weight, or nothing does;
  * a trace of it replays; without #mouse, `@` is still a plain key.
On a pty, real mouse reports: a press fires where it points, a drag visits
every cell of the line it jumped along, a release ends it. And a burst of
immediate steps reaches the terminal settled, never half-way.

usage: tests/mouse.py [path-to-zahradnice-headless] [path-to-zahradnice]
"""

import collections
import os
import re
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ptyharness import Child

HEADLESS = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else './zahradnice-headless')
CURSES = os.path.abspath(sys.argv[2] if len(sys.argv) > 2 else './zahradnice')
FIELD = "#threads 1\n#mouse left b\n#mouse drag b\n%s^\n^.**\n"
BRUSH = "==.bA20   0 3\n@@@\n==.bB20   0 1\n@@@\n"
failed = 0


def check(name, ok, detail=''):
    global failed
    failed += not ok
    print('%s mouse/%s%s' % ('PASS' if ok else 'FAIL', name, '' if ok else ': %s' % (detail,)))


def applies(trace):
    with open(trace, errors='replace') as f:
        rows = [l.split('\t') for l in f if l.startswith('apply\t')]
    return [(r[3], int(r[7]), int(r[8]), r[10][4]) for r in rows]


with tempfile.TemporaryDirectory() as d:
    prog, trace = os.path.join(d, 'p.cfg'), os.path.join(d, 't.trace')

    def headless(text, inp, seed=1):
        with open(prog, 'w') as f:
            f.write(text)
        open(trace, 'w').close()
        p = subprocess.run([HEADLESS, prog, '--seed', str(seed), '--screen', '10,20',
                            '--input', '@-', '--dump-screen', '-.txt', '--trace', trace],
                           input=inp, capture_output=True, text=True, timeout=20)
        return p, applies(trace)

    got = headless(FIELD % '' + BRUSH, '@4,7;b@4,7;b@0,3;b@9,19;b@10,2;b')[1]
    check('fires-here-or-nowhere', [g[:3] for g in got] == [('m', 4, 7), ('m', 9, 19)], got)

    n = collections.Counter(headless(FIELD % '' + BRUSH, '@4,7;b', s)[1][0][3] for s in range(1, 201))
    check('weights-3-to-1', 125 <= n['A'] <= 175, n)

    got = headless(FIELD % '#grid 4 2\n' + BRUSH, '@4,7;b' * 20)[1]
    check('covers-its-tile', sorted(g[1:3] for g in got)
          == [(r, c) for r in (3, 4) for c in (4, 5, 6, 7)], got)

    fine = (FIELD % '#grid 4 2\n').replace('#mouse left b', '#mouse left b 2 1')
    got = headless(fine + BRUSH, '@4,7;b' * 20)[1]
    check('covers-its-own-tile', sorted(g[1:3] for g in got) == [(4, 6), (4, 7)], got)
    p, _ = headless((FIELD % '').replace('left b', 'left b 2'), 'b')
    check('half-a-tile-is-an-error', p.returncode != 0, p.returncode)

    p, _ = headless(FIELD % '' + BRUSH, '@4,7;b@5,5;b@1,1;b')
    r = subprocess.run([CURSES, '--headless', '--replay', trace], capture_output=True, text=True, timeout=20)
    check('replays', r.returncode == 0 and 'diverged' not in r.stderr
          and r.stdout.split('\n')[1:9] == p.stdout.split('\n')[1:9], r.stderr + r.stdout)

    got = headless("#threads 1\n^\n^.cc\n==.@A20\n@@@\n", '@')[1]
    check('at-sign-stays-a-key', len(got) == 1 and got[0][0] == 'k', got)
    p, _ = headless(FIELD % '' + BRUSH, '@4;b')
    check('bad-position-is-an-error', p.returncode != 0, p.returncode)
    p, _ = headless("#mouse hover b\n^\n^.cc\n", 'b')
    check('unknown-event-is-an-error', p.returncode != 0, p.returncode)

    # SGR reports are 1-based, column first
    def at(code, r, c, end='M'):
        return ('\x1b[<%d;%d;%d%s' % (code, c + 1, r + 1, end)).encode()

    with open(prog, 'w') as f:
        f.write(FIELD % '' + BRUSH)
    child = Child(CURSES, [prog, '--seed', '1', '--trace', trace])
    try:
        time.sleep(0.7)
        child.press(at(0, 5, 10))
        time.sleep(0.2)
        child.press(at(32, 5, 16))
        time.sleep(0.2)
        child.press(at(32, 8, 19) + at(0, 8, 19, 'm'))
        time.sleep(0.2)
        child.press(at(35, 12, 40))          # moving with nothing held
        time.sleep(0.4)
    finally:
        child.stop()
    want = [(5, c) for c in range(10, 17)] + [(6, 17), (7, 18), (8, 19)]
    got = applies(trace)
    check('drag-is-a-line', [g[1:3] for g in got] == want and all(g[0] == 'm' for g in got), got)

    # strokes sent whole, on either button: curses may bundle their events
    with open(prog, 'w') as f:
        f.write(FIELD % '#mouse right c\n#mouse rightdrag c\n' + "==.bA20\n==.cC20\n@@@\n")
    child = Child(CURSES, [prog, '--seed', '1', '--trace', trace])
    try:
        time.sleep(0.7)
        for button in (0, 2):
            for r in (3, 5, 7):
                r += button
                child.press(at(button, r, 10) + at(32 + button, r, 14) + at(button, r, 14, 'm'))
                time.sleep(0.05)
        time.sleep(0.4)
    finally:
        child.stop()
    want = [(r, c, g) for g, rows in (('A', (3, 5, 7)), ('C', (5, 7, 9))) for r in rows
            for c in range(10, 15) if not (g == 'C' and r in (5, 7))]
    got = [g[1:] for g in applies(trace)]
    check('whole-strokes-both-buttons', got == want, got)

    # g starts a chain of immediate rewrites in one cell; 1..8 are never settled
    chain = ''.join('==%sT%s20\n@@@\n' % p for p in zip('12345678', '23456789'))
    with open(prog, 'w') as f:
        f.write('#! frames\n#threads 1\n#timing T 0\n^\n^Scc\n==Sg120\n@@@\n==9gS20\n@@@\n' + chain)

    class Recorder(Child):
        def _drain(self):
            self.log = b''
            while self.alive:
                try:
                    self.log += os.read(self.fd, 65536)
                except OSError:
                    return
    child = Recorder(CURSES, [prog, '--seed', '1'])
    try:
        time.sleep(0.7)
        child.press(b'g')
        time.sleep(0.4)
        # the cell itself: a glyph on row 13, not the rule shown on the status line
        cells = re.findall(rb'\x1b\[13;(?:40|41)H(?:\x1b[\[(][0-9;]*[a-zA-Z])*(.)', child.log)
    finally:
        child.stop()
    check('burst-drawn-settled', cells[:1] == [b'S'] and cells[-1:] == [b'9']
          and not set(cells) & {b'%d' % i for i in range(1, 9)}, cells)

    # curses may shift half the screen to move a few cells, then mend it: all of
    # a frame has to come between "hold the picture" and "show it"
    child = Recorder(CURSES, [os.path.abspath('programs/math/galton.cfg'), '--seed', '1'])
    try:
        time.sleep(2.5)
        log = child.log
    finally:
        child.stop()
    first = log.find(b'\x1b[?2026h')
    frames = log[first:log.rfind(b'\x1b[?2026l')].split(b'\x1b[?2026h')[1:]
    loose = b''.join(f.split(b'\x1b[?2026l')[1] for f in frames[:-1])
    shifts = len(re.findall(rb'\x1bM|\x1b\[\d*[LMST]', log))
    check('frames-shown-whole', len(frames) > 50 and shifts > 0 and not loose,
          (len(frames), shifts, loose[:80]))

    # one stroke through a program that hands over at its first cell
    wires = '#mouse left g\n#mouse drag g\n'
    with open(os.path.join(d, 'second.cfg'), 'w') as f:
        f.write(wires + '==.gB20\n@@@\n')
    with open(prog, 'w') as f:
        f.write(wires + '#program N second.cfg\n^\n^.**\n=N.gA20\n@@@\n')
    child = Recorder(CURSES, [prog, '--seed', '1', '--trace', trace])
    try:
        time.sleep(0.7)
        for event in (at(0, 5, 10), at(32, 5, 14), at(32, 5, 20), at(0, 5, 20, 'm')):
            child.press(event)
            time.sleep(0.05)
        time.sleep(0.4)
        log = child.log
    finally:
        child.stop()
    got = [g[1:] for g in applies(trace)]
    # a real terminal tells of motion only in mode 1002, and 1000 ends that
    modes = re.findall(rb'\x1b\[\?[\d;]*100[023]h', log)
    check('stroke-goes-on-over-a-switch', [g[1] for g in got] == list(range(10, 21))
          and modes[-1:] == [b'\x1b[?1002h'], (got, modes))
sys.exit(1 if failed else 0)
