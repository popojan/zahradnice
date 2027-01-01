#!/usr/bin/env python3
"""Changing programs from inside: F4, programs/edit.cfg, `save`, `load`, changes/.

    tests/edit.py ./zahradnice
"""
import glob
import os
import re
import shutil
import sys
import tempfile
import time

from ptyharness import REPO, F12, Child

F2, F4, F5, F6, F8, F10 = b'\x1bOQ', b'\x1bOS', b'\x1b[15~', b'\x1b[17~', b'\x1b[19~', b'\x1b[21~'
PGDN = b'\x1b[6~'
UP, DOWN, RIGHT, LEFT = b'\x1b[A', b'\x1b[B', b'\x1b[C', b'\x1b[D'
HOME, DEL, BACK, ENTER = b'\x1b[H', b'\x1b[3~', b'\x7f', b'\r'

# A line that grows to the right, one cell a tick; `k` tells what it is made of.
GROW = '''#! {steps} {help}
#help grows
#timing T 40
^>cl
==>T-70
@@@>
'''

failed = 0


def check(name, ok, *seen):
    global failed
    failed += not ok
    print('PASS' if ok else 'FAIL', 'edit/' + name, *([] if ok else seen))


class Desk:
    """A folder with programs/, and zahradnice running there."""

    def __init__(self, binary, args=('programs/a.cfg', '--seed', '1'), **files):
        self.dir = tempfile.mkdtemp(dir=os.environ.get('TMPDIR'))
        os.mkdir(self.dir + '/programs')
        shutil.copy(REPO + '/programs/edit.cfg', self.dir + '/programs/')
        for name, text in files.items():
            open(f'{self.dir}/programs/{name}.cfg', 'w').write(text)
        self.run = Child(os.path.abspath(binary), list(args), cwd=self.dir, rows=52, cols=100)
        time.sleep(.5)

    def type(self, *keys):
        for k in keys:
            os.write(self.run.fd, k)
            time.sleep(.06)

    def screen(self):
        before = set(glob.glob(self.dir + '/screenshot_*.txt'))
        for _ in range(3):                  # two within a second have one name
            time.sleep(.6)
            os.write(self.run.fd, F12)
            time.sleep(.25)
            new = set(glob.glob(self.dir + '/screenshot_*.txt')) - before
            if new:
                return open(new.pop(), encoding='utf8').read().split('\n')
        return ['']

    def file(self, path):
        try:
            return open(f'{self.dir}/{path}', encoding='utf8').read()
        except OSError:
            return None

    def done(self):
        try:
            os.write(self.run.fd, b'\x1b')
        except OSError:
            pass
        time.sleep(.3)
        self.run.alive = False
        shutil.rmtree(self.dir)


def changing(binary):
    d = Desk(binary, a=GROW)
    time.sleep(.4)
    d.type(F4)
    s = d.screen()
    check('source-is-shown', s[1].startswith('▮! {steps}') and s[6].startswith('@@@>'), s[:7])
    check('help-names-it', 'a.cfg' in s[0], s[0])
    d.type(DOWN, DOWN, DOWN, DOWN, RIGHT, RIGHT, RIGHT, RIGHT, b'=')
    check('one-key-one-letter', d.screen()[5].startswith('==>T=▮0'), d.screen()[5])
    check('original-untouched', d.file('programs/a.cfg') == GROW)
    d.type(F5)
    time.sleep(.6)
    s = d.screen()
    check('saved-in-changes', d.file('changes/programs/a.cfg') == GROW.replace('T-', 'T='), d.file('changes/programs/a.cfg'))
    row = next((r for r in s[1:] if '>' in r), '')
    check('same-world-new-law', re.match(r'-{5,}={5,}>', row), row)
    d.done()

    d = Desk(binary, a=GROW)
    d.type(F4, F5)
    time.sleep(.2)
    check('round-trip', d.file('changes/programs/a.cfg') == GROW, d.file('changes/programs/a.cfg'))
    d.type(F4, b'zzz', F10)
    time.sleep(.2)
    check('leaving-saves-nothing', d.file('changes/programs/a.cfg') == GROW)
    s = ''.join(d.screen()[1:])
    check('and-the-world-is-back', '>' in s and '▮' not in s and '#' not in s, s[:200])
    d.type(F4, b'zzz', F8)
    check('as-last-saved', d.screen()[1].startswith('▮! {st'), d.screen()[1])
    d.done()


def keys(binary):
    d = Desk(binary, a='abc\ndef\n')
    d.type(F4, RIGHT, RIGHT, BACK)
    check('backspace', d.screen()[1].startswith('a▮c'), d.screen()[1])
    d.type(RIGHT, DEL, LEFT, LEFT)
    s = d.screen()[1].rstrip()
    check('del', s == '▮', s)
    d.type(DOWN, RIGHT, ENTER, b'@~$&?*', HOME, UP)
    s = d.screen()
    check('enter-home-up', s[2].startswith('▮ef') and s[3].startswith('@~$&?*'), s[:4])
    d.type(DOWN, DOWN, 'žluťoučký'.encode(), F5)
    time.sleep(.3)
    text = d.file('changes/programs/a.cfg')
    check('letters-with-numbers-of-keys', text == 'a\ndef\n@~$&?*\nžluťoučký\n', repr(text))
    d.type(F4, *[LEFT] * 3, b'x')
    check('left-margin-holds', d.screen()[1].startswith('x▮'), d.screen()[1])
    d.type(*[RIGHT] * 170, b'y', b'y')
    s = d.screen()
    check('right-margin-holds', s[1].rstrip().endswith('▮') and 'y' not in s[1], s[1:3])
    d.done()


def mistakes(binary):
    d = Desk(binary, a=GROW)
    d.type(F4, DOWN, DOWN, *[RIGHT] * 9, b'{NO}', F5)
    time.sleep(.3)
    s = d.screen()
    check('a-mistake-leads-back', '▮' in s[1] and 'undeclared' in s[0], s[:2])
    d.type(DOWN, DOWN, *[RIGHT] * 9, b'40  ', F5)
    time.sleep(.6)
    s = d.screen()
    check('and-can-be-mended', any('>' in r for r in s[1:]) and '▮' not in ''.join(s), s[0])
    d.done()


def large(binary):
    long = GROW + ''.join(f'# line {i}\n' for i in range(7, 301))
    d = Desk(binary, a=long)
    d.type(F4)
    check('a-long-one-opens', d.screen()[51].startswith('# line 51'), d.screen()[50:])
    d.type(*[DOWN] * 51)
    s = d.screen()
    check('window-moves-by-the-least', s[1].startswith('#help') and s[51].startswith('▮ line 52'), s[1], s[51])
    d.type(*[UP] * 51)
    check('and-back', d.screen()[1].startswith('▮!'), d.screen()[1])
    d.type(*[PGDN] * 29, *[DOWN] * 3, *[RIGHT] * 10, b'XY')
    s = d.screen()
    check('far-down', any(r.startswith('# line 294XY▮') or r.startswith('# line 29') and 'XY▮' in r for r in s), s[40:])
    d.type(F5)
    time.sleep(.5)
    got = d.file('changes/programs/a.cfg') or ''
    diff = [(a, b) for a, b in zip(long.split('\n'), got.split('\n')) if a != b]
    check('only-that-line-changed', len(diff) == 1 and len(got) == len(long) + 2, diff[:3], len(got), len(long))
    s = d.screen()
    check('world-has-its-size-again', any('>' in r for r in s[1:]) and '▮' not in ''.join(s), s[:3])
    d.done()

    d = Desk(binary, a='#\n' + GROW + '#control C clear\n=C>c>\n@@@\n')
    d.type(F4, b'#world 200 60', *[DOWN] * 2, *[RIGHT] * 9, b' ', F5, b'c')
    d.type(F4, *[HOME, UP, UP, HOME], b'#world 200 60', F5)
    time.sleep(.2)
    d.type(b'c', F4)
    time.sleep(.2)
    check('restart-takes-the-new-size', '61x200' in (d.file('changes/programs/a.cfg.ansi') or '')[:60], (d.file('changes/programs/a.cfg.ansi') or '')[:60])
    d.done()

    d = Desk(binary, a=GROW + '# more\n' * 2000)
    d.type(F4)
    s = d.screen()
    check('no-room-is-said', 'too large' in s[0] and '▮' not in ''.join(s), s[0])
    d.done()

    # Any program: a hero in a world larger than the window.
    hero = '#! {help}\n#help hero\n#world 300 200\n#follow H\n#transient H\n^.**\n^Hul\n==Hs$\n@\n@\n@\nH\n==Hd$\n@@@H\n'
    d = Desk(binary, a=hero)
    d.type(*[b's'] * 60, *[b'd'] * 120)
    s = d.screen()
    check('a-hero-is-followed', s[51][99:] == 'H', s[51])
    d.done()
    d = Desk(binary, args=['programs/a.cfg', '--screen', '200,300'], a=GROW)
    time.sleep(.3)
    check('screen-larger-than-terminal-is-refused', d.run.ticks() is None)
    d.done()


def beginning(binary):
    d = Desk(binary, args=['programs/mine.cfg', '--seed', '1'])
    for name in ('mine', 'new'):
        shutil.copy(f'{REPO}/programs/{name}.cfg', d.dir + '/programs/')
    d.run.stop()
    d.run = Child(os.path.abspath(binary), ['programs/mine.cfg', '--seed', '1'], cwd=d.dir, rows=52, cols=100)
    time.sleep(.5)
    d.type(b'3')
    s = d.screen()
    check('a-new-one-is-an-empty-page', s[1].rstrip() == '▮' and 'user/3.cfg' in s[0], s[:3])
    d.type(F10)
    time.sleep(.2)
    s = d.screen()
    check('leaving-it-leads-back', 'P R O G R A M S' in s[1] and not os.path.exists(d.dir + '/user/3.cfg'), s[:3])
    d.type(b'3', F2)
    check('F2-gives-a-start', d.screen()[2].startswith('#help My program'), d.screen()[:3])
    d.type(F5)
    time.sleep(.6)
    s = d.screen()
    check('and-it-runs', (d.file('user/3.cfg') or '').startswith('#! {help}') and any('···' in r for r in s), s[0])
    d.type(b'q')
    time.sleep(.2)
    check('q-leads-back', 'P R O G R A M S' in d.screen()[1])
    d.type(b'3', F4, DOWN, *[RIGHT] * 6, b'{NO}', F5)
    time.sleep(.3)
    s = d.screen()
    check('own-mistake-leads-to-the-source', 'undeclared' in s[0] and s[1].startswith('▮! {help}'), s[:3])
    d.type(DOWN, *[RIGHT] * 6, b'Mine', F5)
    time.sleep(.5)
    s = d.screen()
    check('mended-and-running', s[0].startswith(' Mine') and any('·' in r for r in s), s[:2])
    d.type(b'q')
    time.sleep(.2)
    d.type(F4, *[PGDN] * 3, UP, *[DOWN] * 0)
    row = next(i for i, l in enumerate(open(d.dir + '/programs/mine.cfg', encoding='utf8').read().split('\n'), 1) if l == ' 3  ...')
    d.type(*[DOWN] * (row - 30), *[RIGHT] * 4, b'walker', F6)
    time.sleep(.4)
    s = d.screen()
    check('F6-starts-anew-with-the-new-name', any(r.startswith(' 3  walker') for r in s) and '▮' not in ''.join(s), s[:9])
    d.done()


def bookmark(binary):
    menu = '#! {help}\n#help menu\n#program a a.cfg\n#control c load ../user/world.ansi\n^\n^Mcc\n=aMaM\n=cMcM\n@@@\n'
    d = Desk(binary, args=['programs/m.cfg', '--seed', '1'], m=menu, a=GROW + '#control Q return m.cfg\n=Q>q>\n@@@\n')
    d.type(b'c')
    check('no-bookmark-is-said', 'no such world' in d.screen()[0])
    shutil.rmtree(d.dir + '/user')
    d.type(b'a')
    time.sleep(.6)
    grown = max(r.count('-') for r in d.screen()[1:])
    d.type(b'q', b'c')
    time.sleep(.3)
    now = max(r.count('-') for r in d.screen()[1:])
    check('F12-is-a-bookmark', now > grown > 5, grown, now)
    d.done()


def itself(binary):
    d = Desk(binary, a=GROW)
    d.type(F4, F4)
    s = d.screen()
    check('editor-edits-itself', 'edit.cfg' in s[0] and s[1].startswith('▮! {help}') and '#transient' in s[5], s[:7])
    d.type(DOWN, DOWN, *[RIGHT] * 15, b'  ~F5 RUN!', F5)
    time.sleep(.3)
    s = d.screen()
    check('and-goes-on-improved', 'RUN!' in s[0] and 'a.cfg' in s[0] and s[2].startswith('#help grows'), s[:3])
    d.type(F5)
    time.sleep(.5)
    check('back-in-the-first-world', any('>' in r for r in d.screen()[1:]))
    shutil.rmtree(d.dir + '/changes')
    d.type(F4)
    check('reset-by-deleting-changes', 'F5 go on' in d.screen()[0], d.screen()[0])
    d.done()


if __name__ == '__main__':
    binary = sys.argv[1] if len(sys.argv) > 1 else './zahradnice'
    for part in (changing, keys, mistakes, large, beginning, bookmark, itself):
        part(binary)
    print('edit:', 'all passed' if not failed else f'{failed} failed')
    sys.exit(failed > 0)
