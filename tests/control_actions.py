#!/usr/bin/env python3
"""Regression test: #control actions and #program switching, driven headless.

These used to work only under curses. The headless runner stepped the
derivation and threw the applied rule away, so a control rule *applied* --
the trace even logged it -- and then nothing happened: `q` did not quit, `x`
did not clear, SPACE did not pause, and a menu entry never opened. The
failure was invisible from the outside, and worse, a headless run ends as
soon as no rule is applicable, which makes a program that settles look
exactly like one that quit on cue. Every assertion here is therefore against
a program that never runs out of applicable rules.

usage: tests/control_actions.py [path-to-zahradnice-headless]
"""

import os
import re
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ANTS = 'programs/living/ants.cfg'
MENU = 'programs/index.cfg'
LIVING = 'programs/living/index.cfg'
TRAIL = '╹╺╻╸╵╶╷╴'
ANT = '↑→↓←⇑⇒⇓⇐'

failures = []


def run(binary, prog, keys, seed=1, trace=None):
    """Run one script. Returns (applied_events, screen_without_status)."""
    cmd = [binary, prog, '--screen', '24,80', '--seed', str(seed),
           '--input', keys, '--dump-screen', '-.txt']
    if trace:
        cmd += ['--trace', trace]
    p = subprocess.run(cmd, capture_output=True, text=True, cwd=REPO)
    events = 0
    for line in p.stderr.splitlines():
        if 'Headless run:' in line:
            events = int(line.split('run:')[1].split('events')[0])
    screen = p.stdout.split('\n', 1)[1] if '\n' in p.stdout else ''
    return events, screen


def check(label, got, want):
    if got == want:
        print('PASS %s' % label)
    else:
        print('FAIL %s: got %r, expected %r' % (label, got, want))
        failures.append(label)


def main():
    binary = sys.argv[1] if len(sys.argv) > 1 else './zahradnice-headless'
    binary = os.path.abspath(binary)
    if not os.access(binary, os.X_OK):
        print('FAIL: %s is not executable' % binary)
        return 1

    # `return` in the program the run began with quits. Ants always has an
    # applicable rule, so a short run is the action firing, not quiescence.
    n, _ = run(binary, ANTS, 'T' * 50)
    check('no key runs to the end of the script', n, 50)
    n, _ = run(binary, ANTS, 'T' * 20 + 'q' + 'T' * 30)
    check('q returns, and there is nowhere to return to', n, 21)

    # `clear` re-applies the starting symbols: the board comes back whole.
    _, eaten = run(binary, ANTS, 'T' * 3000)
    _, blank = run(binary, ANTS, 'T' * 3000 + 'x')
    _, fresh = run(binary, ANTS, 'T' * 3000 + 'x' + 'T' * 5)
    check('the run ate into a pile', eaten.count('●') < 63, True)
    check('x clears the screen', (blank.count('●'), blank.count('▒')), (0, 0))
    check('and the program redraws itself',
          (fresh.count('●'), fresh.count('▒'),
           sum(fresh.count(c) for c in ANT)), (63, 39, 10))

    # `pause` stops timing events and lets keys through -- that is the only
    # way to unpause. Every ants tick applies exactly one rule, so the event
    # count is the arithmetic of what got through.
    base, _ = run(binary, ANTS, 'T' * 200 + 'T' * 20)
    paused, _ = run(binary, ANTS, 'T' * 200 + '~' + 'T' * 20)
    resumed, _ = run(binary, ANTS, 'T' * 200 + '~' + 'T' * 10 + '~' + 'T' * 9)
    check('unpaused, every tick applies', base, 220)
    check('SPACE swallows the ticks after it', paused, 201)
    check('SPACE again lets them through', resumed, 211)

    # A restart leaves only the starting symbols, and if the program was
    # paused nothing else will appear: the keys must work from there.
    for prog, again in ((ANTS, 'x'), ('programs/living/chase.cfg', 'x'),
                        ('programs/math/primes/04-packed.cfg', 'c')):
        stopped = 'T' * 2000 + '~' + again
        base, _ = run(binary, prog, stopped)
        n, _ = run(binary, prog, stopped + '~' + 'T' * 50)
        check('%s: restarted while paused, SPACE resumes' % prog, n - base, 51)
        n, _ = run(binary, prog, stopped + 'q' + '~' + 'T' * 50)
        check('%s: ... and q quits' % prog, n - base, 1)

    # #program switching, and the menu that is re-entered on the entry you
    # left through: walk to Ants, run it, come back.
    trace = os.path.join(REPO, 'tests', '.control_actions.trace')
    keys = 'TTsseTTse' + 'T' * 400 + 'q' + 'T' * 6
    _, screen = run(binary, MENU, keys, trace=trace)
    cursor = [l.split('|x|', 1)[1].strip() for l in screen.split('\n') if '|x|' in l]
    check('the menu comes back on the entry it left through',
          cursor[0] if cursor else None, 'Ants')
    with open(trace, encoding='utf-8') as f:
        moves = [l.split('\t')[3].strip() for l in f if l.startswith('program_load')]
    os.remove(trace)
    check('and the trace records both transitions', moves,
          [MENU, LIVING, 'programs/living/ants.cfg', LIVING])

    # No call stack: a program names its parent, the menu finds the key of the
    # program just left, and the program the run began with quits.
    T = 'T' * 12
    level = 'programs/games/sokoban/microban/level-%03d.cfg'
    soko, main_menu = 'programs/games/sokoban/index.cfg', MENU
    for label, prog, keys, way, entry in (
            ('from the fifth level straight to the menu, on its collection', soko,
             T + ('s' + T) * 3 + 'e' + T + ('n' + T) * 4 + 'q' + T,
             [soko] + [level % i for i in range(1, 6)] + [soko], 'Microban'),
            ('from a level run by itself, by way of the menus', level % 1,
             T + 'n' + T + ('q' + T) * 3,
             [level % 1, level % 2, soko, 'programs/games/index.cfg', main_menu], 'Games'),
            ('a program in another branch of the tree', main_menu,
             T + ('s' + T) * 2 + 'e' + T + ('s' + T) * 3 + 'e' + T + ('s' + T) * 5 + 'e' + T
             + ('q' + T) * 3,
             [main_menu, LIVING, 'experiments/index.cfg', 'programs/living/petri.cfg',
              'experiments/index.cfg', LIVING, main_menu], 'Living'),
            ('still.cfg gives the heap back', 'programs/places/cubes/heap.cfg',
             'gTTTTTTTT' * 60 + '~' + T + '~' + T,
             ['programs/places/cubes/heap.cfg', 'programs/places/cubes/still.cfg', 'programs/places/cubes/heap.cfg'], None),
            ('the program the run began with quits', level % 1, T + 'q' + T, [level % 1], None)):
        _, screen = run(binary, prog, keys, trace=trace)
        with open(trace, encoding='utf-8') as f:
            moves = [l.split('\t')[3].strip() for l in f if l.startswith('program_load')]
        os.remove(trace)
        cursor = [l.split('|x|', 1)[1].strip() for l in screen.split('\n') if '|x|' in l]
        check(label, (moves, cursor[0] if cursor else None), (way, entry))

    # Whatever a menu starts, `q` leads back to that menu, on the same entry.
    # The story has no such key: ESC leaves it, and the engine with it.
    sys.path.insert(0, os.path.join(REPO, 'tools'))
    import gen_menu
    for name, (_, _, entries) in gen_menu.MENUS.items():
        menu = os.path.normpath('programs/' + name)
        for i, (label, path) in enumerate(entries):
            if 'story' in path or path.endswith('.ansi'):
                continue
            # `q` is a way to go in Hex, and Climb opens with a rain to cut short
            leave = {'Hex': 'Q', 'Climb': 'q' + 'T' * 600 + 'q'}.get(label, 'q')
            _, screen = run(binary, menu, T + ('s' + T) * i + 'e' + 'T' * 1500 + leave + 'T' * 1500, trace=trace)
            with open(trace, encoding='utf-8') as f:
                moves = [l.split('\t')[3].strip() for l in f if l.startswith('program_load')]
            os.remove(trace)
            cursor = [l.split('|x|', 1)[1].strip() for l in screen.split('\n') if '|x|' in l]
            check('%s: %s and back' % (menu, label),
                  (len(moves) > 2, moves[-1], cursor), (True, menu, [label]))

    # The Evolution menu is written by hand. Its programs must leave nothing of it on the screen.
    evolution = 'experiments/index.cfg'
    with open(os.path.join(REPO, evolution), encoding='utf-8') as f:
        text = f.read()
    # the menu's one anchor stands for the `e` of `sandpile`
    entries = [m.replace('@', 'e').replace('~', ' ').strip()
               for m in re.findall(r'^(?:  |@@)\| \|~(.*)$', text, re.M)][:-1]
    check('every program of the Evolution menu has its row',
          len(entries), len(re.findall(r'^#program \d ', text, re.M)))
    for i, label in enumerate(entries):
        go = T + ('s' + T) * i + 'e' + 'TF' * 3000     # F: the clock Manna fills its board by
        _, screen = run(binary, evolution, go)
        check('%s: nothing of the menu is left' % label,
              [s for s in ('E V O L', '|x|', '| |') if s in screen], [])
        _, screen = run(binary, evolution, go + 'q' + T, trace=trace)
        with open(trace, encoding='utf-8') as f:
            moves = [l.split('\t')[3].strip() for l in f if l.startswith('program_load')]
        os.remove(trace)
        cursor = [l.split('|x|', 1)[1].strip() for l in screen.split('\n') if '|x|' in l]
        check('%s: q leads back' % label, (len(moves) > 2, moves[-1], cursor), (True, evolution, [label]))

    # Every parent named is there.
    lost = []
    for folder, _, files in (w for d in ('programs', 'experiments') for w in os.walk(os.path.join(REPO, d))):
        for name in files:
            path = os.path.join(folder, name)
            if not name.endswith('.cfg') or 'archived' in path:
                continue
            for line in open(path, encoding='utf-8'):
                m = re.match(r'#control \S return (\S+)', line)
                if m and not os.path.exists(os.path.join(folder, m[1])):
                    lost.append(path)
    check('every parent named exists', lost, [])

    print('----')
    print('control-actions: %s'
          % ('all passed' if not failures else 'FAILED (%d)' % len(failures)))
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
