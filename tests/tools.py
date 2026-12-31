#!/usr/bin/env python3
"""tools/sweep.py finds what tests of characters miss, tools/shot.py sees a real screen.

usage: tests/tools.py        needs zahradnice-headless; shot also zahradnice and tmux
"""

import os
import random
import shutil
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO, 'tools'))
from sweep import compile_input  # noqa: E402
from term import look, parse  # noqa: E402

SNAKES = os.path.join(REPO, 'experiments', 'size-contest', 'zahradnice')
KEYS = '3 (w (0 3)*18 a 0 3)*20-60'
failures = 0


def check(label, ok, got=''):
    global failures
    print('%s %s%s' % ('PASS' if ok else 'FAIL', label, '' if ok else ': %s' % (got,)))
    failures += not ok


def sweep(cfg, *args):
    r = subprocess.run([os.path.join(REPO, 'tools', 'sweep.py'), os.path.join(SNAKES, cfg), KEYS,
                        '--until', '3', '--seeds', '40', *args], capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def expand(s, seed=1):
    return compile_input(s)(random.Random(seed))


check('repeats and groups', expand(r'a*2 (b c*3)*2 \* \(') == 'aabcccbccc*(', expand(r'a*2 (b c*3)*2 \* \('))
many = {expand('[xy]*1-3', s) for s in range(200)}
check('random choices', len(many) == 2 + 4 + 8, sorted(many))
check('one seed, one input', expand('[abcd]*50', 7) == expand('[abcd]*50', 7))

cells = parse('a\x1b[31;43mb\x1b[0m\tc\x1b[1;38;5;200md', 2, 12)
check('parse', cells[0][1] == ('b', '1', '3', ()) and cells[0][8][0] == 'c'
      and cells[0][9] == ('d', '200', '-', (1,)) and look(('  '[0], '5', '3', (1,))) == (' ', '-', '3', ()), cells[0])

code, out = sweep('round1/snake.cfg', '--expect', 'G=0', '2=1')
check('characters alone find nothing', code == 0, out)
check('the stain is in the table', "' '  -/3 " in out, out)
code, out = sweep('snake/snake.cfg', '--expect', 'G=0', 'c=1')
check('the mended snake is clean', code == 0 and "' '  -/3 " not in out, out)
code, out = sweep('snake/snake.cfg', '--expect', 'c=2')
check('unmet expectation fails', code == 1 and '0 of 40 runs' in out, out)

if shutil.which('tmux') and os.path.exists(os.path.join(REPO, 'zahradnice')):
    r = subprocess.run([os.path.join(REPO, 'tools', 'shot.py'),
                        os.path.join(SNAKES, 'sandpile', 'sandpile.cfg'), '-k', 'ggg'], capture_output=True, text=True)
    check('three grains on the screen', '0 0 3 0 0' in r.stdout, r.stdout + r.stderr)

sys.exit(failures > 0)
