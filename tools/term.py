"""A program in a private tmux: type at it, read its screen, characters and colours.

    t = Term(['./zahradnice', 'demos/hello.cfg']); t.key('q'); t.grab(); t.close()

Works for any terminal program. tests/ptyharness.py is lighter and needs no tmux, but cannot
read the screen. `parse` also reads the headless `--dump-screen -.ansi`.
"""

import os
import re
import shlex
import subprocess
import uuid

BLANK = (' ', '-', '-', ())


class Term:
    def __init__(self, argv, cwd='.', rows=24, cols=80):
        self.rows, self.cols = rows, cols
        self.server = 'zg-' + uuid.uuid4().hex[:8]
        self.env = dict(os.environ, SDL_AUDIODRIVER='dummy', LC_ALL='C.UTF-8')
        self.env.pop('TMUX', None)
        size = ['-x', str(cols), '-y', str(rows)]
        subprocess.run(['tmux', '-L', self.server, '-f', '/dev/null', 'new-session', '-d', *size,
                        '-c', os.path.abspath(cwd), 'exec ' + ' '.join(map(shlex.quote, argv)),
                        ';', 'set', '-g', 'status', 'off', ';', 'resize-window', *size],
                       env=self.env, check=True, capture_output=True)

    def _tmux(self, *args):
        return subprocess.run(['tmux', '-L', self.server, *args], env=self.env,
                              capture_output=True, text=True)

    def key(self, k):
        self._tmux('send-keys', '-l', k)

    def alive(self):
        return self._tmux('has-session').returncode == 0

    def grab(self):
        return parse(self._tmux('capture-pane', '-p', '-e', '-N').stdout, self.rows, self.cols)

    def close(self):
        self._tmux('kill-server')


def _sgr(codes, fg, bg, at):
    p = [int(x or 0) for x in codes.replace(':', ';').split(';')]
    j = 0
    while j < len(p):
        x = p[j]
        if x == 0:
            fg, bg, at = '-', '-', frozenset()
        elif 30 <= x <= 37:
            fg = str(x - 30)
        elif 90 <= x <= 97:
            fg = str(x - 82)
        elif 40 <= x <= 47:
            bg = str(x - 40)
        elif 100 <= x <= 107:
            bg = str(x - 92)
        elif x == 39:
            fg = '-'
        elif x == 49:
            bg = '-'
        elif x in (38, 48):
            n = 3 if p[j + 1] == 5 else 5
            v = '.'.join(map(str, p[j + 2:j + n]))
            fg, bg = (v, bg) if x == 38 else (fg, v)
            j += n - 1
        elif x in (1, 2, 4, 7):
            at = at | {x}
        elif x == 22:
            at = at - {1, 2}
        elif x in (24, 27):
            at = at - {x - 20}
        j += 1
    return fg, bg, at


def parse(text, rows=24, cols=80):
    """Text with SGR codes to rows of (char, fg, bg, attrs); '-' is the default colour."""
    out = []
    fg, bg, at = '-', '-', frozenset()
    token = re.compile(r'\x1b\[([\d;:]*)m|\x1b[()].|[\x0e\x0f\x1b]|(\t)|(.)')
    for line in text.split('\n')[:rows]:
        row = []
        for m in token.finditer(line):
            if m[1] is not None:
                fg, bg, at = _sgr(m[1], fg, bg, at)
            elif m[2]:
                row += [(' ', fg, bg, tuple(sorted(at)))] * (8 - len(row) % 8)
            elif m[3]:
                row.append((m[3], fg, bg, tuple(sorted(at))))
        out.append((row + [BLANK] * cols)[:cols])
    return (out + [[BLANK] * cols] * rows)[:rows]


def look(cell):
    """What is seen: the ink of a blank is not."""
    c, fg, bg, at = cell
    return c, '-' if c == ' ' else fg, bg, () if c == ' ' else at


PALETTE = ['#000000', '#cd3131', '#0dbc79', '#e5e510', '#2472c8', '#bc3fbc', '#11a8cd', '#cccccc',
           '#666666', '#f14c4c', '#23d18b', '#f5f543', '#3b8eea', '#d670d6', '#29b8db', '#ffffff']


def rgb(v, default):
    if v == '-':
        return default
    if '.' in v:
        return '#%02x%02x%02x' % tuple(map(int, v.split('.')[-3:]))
    n = int(v)
    if n < 16:
        return PALETTE[n]
    if n > 231:
        return '#' + 3 * ('%02x' % (8 + 10 * (n - 232)))
    q = [0, 95, 135, 175, 215, 255]
    n -= 16
    return '#%02x%02x%02x' % (q[n // 36], q[n // 6 % 6], q[n % 6])


def picture(frames, columns=1):
    """[(caption, screen)] to one PIL image, a contact sheet."""
    import glob
    from PIL import Image, ImageDraw, ImageFont
    fonts = glob.glob('/usr/share/fonts/**/DejaVuSansMono.ttf', recursive=True) \
        or sorted(glob.glob('/usr/share/fonts/**/*Mono*-Regular.ttf', recursive=True))
    font = ImageFont.truetype(fonts[0], 13) if fonts else ImageFont.load_default()
    w, h, rows, cols = 8, 16, len(frames[0][1]), len(frames[0][1][0])
    W, H = cols * w + 12, rows * h + 30
    im = Image.new('RGB', (columns * W, -(-len(frames) // columns) * H), '#444')
    d = ImageDraw.Draw(im)
    for i, (caption, screen) in enumerate(frames):
        x, y = i % columns * W + 6, i // columns * H + 4
        d.text((x, y), caption, font=font, fill='white')
        y += 20
        for r, row in enumerate(screen):
            for c, (ch, fg, bg, at) in enumerate(row):
                if 1 in at and fg.isdigit() and int(fg) < 8:
                    fg = str(int(fg) + 8)
                ink, paper = rgb(fg, '#cccccc'), rgb(bg, '#000000')
                if 7 in at:
                    ink, paper = paper, ink
                d.rectangle((x + c * w, y + r * h, x + c * w + w - 1, y + r * h + h - 1), fill=paper)
                if ch != ' ':
                    d.text((x + c * w, y + r * h), ch, font=font, fill=ink)
    return im
