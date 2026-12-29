#!/usr/bin/env python3
"""tools/gen_story.py: every place of a story is reached by typing, and the screen
must be what a page would be if somebody wrote it by hand: the text, and in colours
what is live, what is half typed and what is over. Also: stories with a trap in
them are refused."""

import os
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ProcessPoolExecutor

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO, 'tools'))
import gen_story as gen  # noqa: E402

LONG = ' '.join(['and so on'] * 40)
# Pages that fill up, with the opening live and with it dead; a way back; a loop
FULL = '''
== hall
The [door], the [clock], a [mirror] and the [stairs]. So it was. %s
> bell if door, clock
++ door
Not [Now], says the door. %s
++ now
[Later], then. You try once more.
++ later
%s
++ clock
It stands. %s
++ mirror
You. %s
++ bell
It rings.
-- stairs
[Up] or [out]? %s
-- up
Dark. [Down] again. %s
-- down
[Up] or [out]? Something creaks.
== out
Cold. [Back] inside, or [home]?
== back
[Out] with you, says a voice.
== home
Good night.
> end
''' % (LONG[:200], LONG[:250], LONG, LONG[:300], LONG[:100], LONG, LONG)

TRAPS = {
    'no way to an end': '== a\nTo [b] or [c].\n> end if\n== b\nA hole.\n== c\nOut.\n> end'.replace('> end if\n', ''),
    'never read': '== a\nHere.\n> end\n== b\nNobody comes.',
    'one first letter': '== a\nA [bed] and a [box].\n-- bed\nX\n> end\n-- box\nX\n> end',
    'no such paragraph': '== a\nA [bed].',
    'dead by then': '== a\n[Go].\n-- go\nA [bed].\n++ bed\nX\n> end',
}
WAIT = 'T' * 3 + ('M' + 'T' * 2) * 24       # the longest wipe, and what follows


def screen(cfg, keys):
    """{(row, col): (char, colour)} without what is blank."""
    out = subprocess.run(
        [os.path.join(REPO, 'zahradnice-headless'), '--seed', '1', '--screen', '24,80', '--input', '@-',
         '--dump-screen', '-.ansi', cfg], input='TTT' + keys, capture_output=True, text=True).stdout
    cells = {}
    for r, line in enumerate(out.split('\n')):
        c, ink = 0, ''
        for esc, ch in re.findall(r'\x1b\[([\d;]*)m|(.)', line):
            if ch:
                if r and ch != ' ' and ch not in gen.KINDS + gen.CURSOR + gen.NEXT + gen.BRUSH:
                    cells[r, c] = ch, ink
                c += 1
            else:
                ink = '' if esc in ('', '0') else ink + ' ' + esc
    return cells


def model(story, path):
    """What should be there after `path`, by paragraph: (row, name, live?)."""
    at = (story.start.name, None, None)
    shown, row = [(1, at[0], True)], story.start.height + 2
    used = set()
    for k in path:
        q = story.all[k.to]
        for p in (story.all[n] for _, n, live in shown if live):
            for i, j in enumerate(p.links):
                if (j.word, j.to) == (k.word, k.to) and q.kind == '++':
                    used.add((p.name, i))
        room = row + q.height + 1 <= gen.PAGE
        if q.kind == '==' or not room and q.kind == '--':
            shown, row, used = [], 1, set()
        elif not room:
            shown, row = shown[:1], story.all[shown[0][1]].height + 2
        shown = [(r, n, live and q.kind == '++' and (i == 0)) for i, (r, n, live) in enumerate(shown)]
        shown.append((row, q.name, True))
        row += q.height + 1
    return shown, used


def visit(args):
    source, cfg, place = args
    story = gen.Story(source)
    path = story.path[place]
    keys = ''.join(''.join(c + 'T' for c in k.word) + WAIT for k in path)
    shown, used = model(story, path)
    want, lit = {}, {}
    for r, name, live in shown:
        p = story.all[name]
        dim = {c for i, k in enumerate(p.links) if (name, i) in used for c, _ in k.cells}
        for (y, x), ch in p.cells.items():
            if ch != ' ':
                want[r + y, x] = ch, live and (y, x) not in dim
    where = '%s after %s' % (place[0], ' '.join(k.word or '(%s)' % k.to for k in path))
    got = screen(cfg, keys)
    if {p: x[0] for p, x in got.items()} != {p: x[0] for p, x in want.items()}:
        return 'text differs at ' + where
    inks = {(want[p][1], x[1]) for p, x in got.items()}
    if len(inks) != len({a for a, _ in inks}) or len({b for _, b in inks}) != len(inks):
        return 'colours differ at %s: %s' % (where, inks)
    # type all but the last letter of each live word, look, and take it back
    for k, _ in story.live(story.all[place[0]])[0]:
        if len(k.word) < 2:
            continue
        may = k.yes <= place[1] and not k.no & place[1]
        half = screen(cfg, keys + ''.join(c + 'T' for c in k.word[:-1]))
        home = next((r for r, n, live in shown if live and k.cells in [j.cells for j in story.all[n].links]), None)
        cells = {(home + y, x) for (y, x), _ in k.cells[:-1]} if may else set()
        lit = {p for p in half if half[p] != got.get(p)}
        if lit != cells or {p: x[0] for p, x in half.items()} != {p: x[0] for p, x in got.items()}:
            return '"%s" lights up wrong at %s' % (k.word, where)
        if screen(cfg, keys + ''.join(c + 'T' for c in k.word[:-1]) + '\x7fT' * len(k.word)) != got:
            return 'backspace leaves a trace of "%s" at %s' % (k.word, where)
    return None


def main():
    ok = True
    for why, source in TRAPS.items():
        try:
            gen.generate(gen.Story(source))
            said = 'accepted'
        except AssertionError as e:
            said = str(e)
        good = why in said
        ok &= good
        print('%s refused: %s' % ('ok  ' if good else 'FAIL', said))
    study = open(os.path.join(REPO, 'demos', 'story', 'study.story')).read()
    with tempfile.TemporaryDirectory() as tmp, ProcessPoolExecutor(max(1, os.cpu_count() * 3 // 4)) as pool:
        for name, source in ('study', study), ('full pages', FULL):
            story = gen.Story(source)
            cfg = os.path.join(tmp, name + '.cfg')
            with open(cfg, 'w') as f:
                f.write(gen.generate(story) + '\n')
            # where a > is about to fire nobody stays
            places = [at for at, ways in story.ways.items() if not ways or ways[0][0].word]
            bad = [b for b in pool.map(visit, [(source, cfg, at) for at in places], chunksize=4) if b]
            ok &= not bad
            print('%s %s: %d places, each with a way to an end%s'
                  % ('FAIL' if bad else 'ok  ', name, len(places),
                     ''.join('\n     ' + b for b in bad[:6])))
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
