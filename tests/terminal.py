#!/usr/bin/env python3
"""src/terminal.cpp in a real terminal: keys, wide characters, resizing, leaving. Needs tmux.

usage: tests/terminal.py [path-to-zahradnice]
"""

import os
import shutil
import sys
import tempfile
import time

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO, 'tools'))
from term import Term  # noqa: E402

BINARY = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(REPO, 'zahradnice'))
failures = 0


def check(label, ok, got=''):
    global failures
    print('%s terminal/%s%s' % ('PASS' if ok else 'FAIL', label, '' if ok else ': %s' % (got,)))
    failures += not ok


def text(t):
    return [''.join(c[0] for c in row).rstrip() for row in t.grab()]


def wait(cond, seconds=3):
    end = time.time() + seconds
    while time.time() < end:
        if cond():
            return True
        time.sleep(.03)
    return False


if not shutil.which('tmux'):
    print('SKIP terminal: no tmux')
    sys.exit(0)

d = tempfile.mkdtemp()
# What a key is to a program: arrows, home, backspace, delete, page up, F2 by their numbers.
keys = [('Up', '\u0103', 'A'), ('Down', '\u0102', 'B'), ('Left', '\u0104', 'C'), ('Right', '\u0105', 'D'),
        ('Home', '\u0106', 'E'), ('BSpace', '\u0107', 'F'), ('DC', '\u014a', 'G'), ('PPage', '\u0153', 'H'),
        ('F2', '\u010a', 'I'), ('F5', '\u010d', 'J'), ('\u010d', None, 'J'), ('\u4e16', '\u4e16', 'K'), ('x', 'x', 'L'), ('End', '\u0168', 'M')]
prog = os.path.join(d, 'keys.cfg')
with open(prog, 'w', encoding='utf-8') as f:
    f.write('#! keys\n^\n^Scc\n')
    for _, trigger, glyph in keys:
        if trigger:
            for old in 'S' + 'ABCDEFGHIJKLM':
                if old != glyph:
                    f.write('==%s%s%s20\n' % (old, trigger, glyph))
    f.write('@@@\n')
t = Term([BINARY, prog, '--seed', '1'], cwd=d)
try:
    wait(lambda: 'S' in text(t)[12])
    for name, _, glyph in keys:
        t._tmux('send-keys', name)
        ok = wait(lambda: text(t)[12].strip() == glyph, 1)
        check('key-' + name, ok, text(t)[12].strip())
    t._tmux('send-keys', '-H', '1b', '5b', '39', '39', '7e')         # ESC [ 99 ~, nobody's key
    time.sleep(.3)
    check('unknown-sequence-does-not-quit', t.alive())
    t._tmux('send-keys', 'F12')
    check('screenshot', wait(lambda: sum(f.startswith('screenshot') for f in os.listdir(d)) == 2), os.listdir(d))

    before = text(t)[12].strip()
    t._tmux('resize-window', '-x', '60', '-y', '20')
    time.sleep(.3)
    t.rows, t.cols = 20, 60
    check('smaller-keeps-the-picture', text(t)[12].strip() == before, text(t))
    t._tmux('resize-window', '-x', '80', '-y', '24')
    time.sleep(.3)
    t.rows, t.cols = 24, 80
    check('and-larger-again', text(t)[12].strip() == before and len(text(t)[12]) > 39, text(t))
    start = time.time()
    t._tmux('send-keys', 'Escape')
    check('escape-quits-at-once', wait(lambda: not t.alive()) and time.time() - start < .6, time.time() - start)
finally:
    t.close()

t = Term([BINARY, os.path.join(REPO, 'demos', 'nihao.cfg'), '--seed', '1'])
try:
    check('wide-characters', wait(lambda: any('\u4f60\u597d\u4e16\u754c!' in r for r in text(t))), text(t)[12])
finally:
    t.close()

# A shell around it: the terminal is given back as it was.
t = Term(['sh', '-c', 'echo before; stty -a > a; %s %s; stty -a > b; cmp a b && echo restored; read x' % (BINARY, prog)], cwd=d)
try:
    wait(lambda: 'keys' in text(t)[0])
    t._tmux('send-keys', 'Escape')
    ok = wait(lambda: 'restored' in text(t))
    check('terminal-given-back', ok and text(t)[0] == 'before', text(t)[:4])
finally:
    t.close()
shutil.rmtree(d)
sys.exit(failures > 0)
