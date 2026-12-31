#!/usr/bin/env python3
"""Keys in, picture out: how a program looks in a real terminal. Needs tmux; PNG needs PIL.

    tools/shot.py demos/hello.cfg                          print the screen and its colours
    tools/shot.py programs/games/mines.cfg -k 'aad' -o a.png
    tools/shot.py prog.cfg -k 'dd' --frames 8 --every 0.1  a contact sheet of what follows the keys
    tools/shot.py -- lua game.lua                          any other terminal program

The keys go one by one, `,` waits half a second.
"""

import argparse
import os
import sys
import time

from term import Term, look, picture

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
ap.add_argument('program', nargs='+', help='a .cfg for zahradnice, or after -- a command')
ap.add_argument('-k', '--keys', default='')
ap.add_argument('-o', '--out', help='PNG; without it text')
ap.add_argument('--wait', type=float, default=.5, help='seconds before the keys, and after them')
ap.add_argument('--gap', type=float, default=.15, help='seconds between keys')
ap.add_argument('--frames', type=int, default=1)
ap.add_argument('--every', type=float, default=.1)
ap.add_argument('--seed', default='1')
ap.add_argument('--screen', default='24,80')
a = ap.parse_args()

argv = a.program
if argv[0].endswith(('.cfg', '.cfg.gz')) or os.path.isdir(argv[0]):
    argv = [os.path.join(REPO, 'zahradnice'), *argv, '--seed', a.seed]
rows, cols = map(int, a.screen.split(','))
t = Term(argv, rows=rows, cols=cols)
try:
    time.sleep(a.wait)
    for k in a.keys:
        if k == ',':
            time.sleep(.5)
        else:
            t.key(k)
            time.sleep(a.gap)
    if a.frames == 1:
        time.sleep(a.wait)
    shots, start = [], time.time()
    for i in range(a.frames):
        time.sleep(max(0, start + i * a.every - time.time()))
        shots.append(('%d ms' % ((time.time() - start) * 1000), t.grab()))
    if not t.alive():
        sys.exit('the program has ended')
finally:
    t.close()

if a.out:
    picture(shots, min(3, len(shots))).save(a.out)
    print(a.out)
else:
    for caption, screen in shots:
        if len(shots) > 1:
            print('---', caption)
        seen = {}
        for r, row in enumerate(screen):
            print('%2d|%s' % (r, ''.join(c[0] for c in row).rstrip()))
            for c, cell in enumerate(row):
                seen.setdefault(look(cell)[1:], (r, c))
        print('colours fg/bg, first place:', '  '.join('%s/%s %d,%d' % (k[0], k[1], *v) for k, v in seen.items()))
