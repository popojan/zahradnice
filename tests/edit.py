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

F4, F5, F8, F10 = b'\x1bOS', b'\x1b[15~', b'\x1b[19~', b'\x1b[21~'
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

    def __init__(self, binary, **files):
        self.dir = tempfile.mkdtemp(dir=os.environ.get('TMPDIR'))
        os.mkdir(self.dir + '/programs')
        shutil.copy(REPO + '/programs/edit.cfg', self.dir + '/programs/')
        for name, text in files.items():
            open(f'{self.dir}/programs/{name}.cfg', 'w').write(text)
        self.run = Child(os.path.abspath(binary), ['programs/a.cfg', '--seed', '1'], cwd=self.dir, rows=52, cols=100)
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
    check('del', d.screen()[1].rstrip().startswith('▮   '[:2]), d.screen()[1])
    d.type(DOWN, RIGHT, ENTER, b'@~$&?*', HOME, UP)
    s = d.screen()
    check('enter-home-up', s[2].startswith('▮ef') and s[3].startswith('@~$&?*'), s[:4])
    d.type(DOWN, DOWN, 'žluťoučký'.encode(), F5)
    time.sleep(.3)
    text = d.file('changes/programs/a.cfg')
    check('letters-with-numbers-of-keys', text == 'a\ndef\n@~$&?*\nžluťoučký\n', repr(text))
    d.type(F4, *[LEFT] * 3, b'x')
    check('left-margin-holds', d.screen()[1].startswith('x▮'), d.screen()[1])
    d.type(*[RIGHT] * 110, b'y', b'y')
    s = d.screen()
    check('right-margin-holds', s[1].rstrip().endswith('▮│') and s[2].startswith('def'), s[1:3])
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

    d = Desk(binary, a=GROW + '# more\n' * 60)
    d.type(F4)
    s = d.screen()
    check('too-large-is-refused', 'too large' in s[0] and '▮' not in ''.join(s), s[0])
    d.done()


def itself(binary):
    lines = open(REPO + '/programs/edit.cfg', encoding='utf8').read().count('\n')
    check('editor-fits-45-rows', lines <= 44, lines)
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
    check('reset-by-deleting-changes', 'F5 run it' in d.screen()[0], d.screen()[0])
    d.done()


if __name__ == '__main__':
    binary = sys.argv[1] if len(sys.argv) > 1 else './zahradnice'
    for part in (changing, keys, mistakes, itself):
        part(binary)
    print('edit:', 'all passed' if not failed else f'{failed} failed')
    sys.exit(failed > 0)
