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
    'no way to an end': '== a\nTo [bog] or [road].\n== bog\nA hole.\n== road\nOut.\n> end',
    'never read': '== a\nHere.\n> end\n== b\nNobody comes.',
    'one first letter': '== a\nA [bed] and a [box].\n-- bed\nX\n> end\n-- box\nX\n> end',
    'no such paragraph': '== a\nA [bed].',
    'twice on one page': '== a\n[Go].\n++ go\nOr [stay].\n++ stay\n[Go].\n> end',
    'cannot type': '== a\nHe said “[go]”.\n== go\n> end',
    'stands in the same line': '== a\n[Go].\n== go\n[Go -> end].\n== end\nX\n> end',
}
# up, down, home, twice if something goes on by itself; and the longest wipe
WAIT = ('T' * 110 + 'MT' * 24) * 2 + 'T' * 110
BLANKS = gen.COUNT + gen.TOKEN + gen.DIMMER + gen.SIGN + gen.SEED + gen.DOOR


def screen(cfg, keys, before, after=None):
    """{(row, col): (char, colour)} without what is blank, from picture to picture."""
    out = subprocess.run(
        [os.path.join(REPO, 'zahradnice-headless'), '--seed', '1', '--screen', '24,80', '--input', '@-',
         '--dump-screen', '-.ansi', *(('--from', before) if before else ()),
         *(('--save', after) if after else ()), cfg], input=keys, capture_output=True, text=True).stdout
    cells = {}
    for r, line in enumerate(out.split('\n')):
        c, ink = 0, ''
        for esc, ch in re.findall(r'\x1b\[([\d;]*)m|(.)', line):
            if ch:
                if r and ch != ' ' and ch not in BLANKS:
                    cells[r, c] = ch, ink
                c += 1
            else:
                ink = '' if esc in ('', '0') else ink + ' ' + esc
    return cells


def model(story, path):
    """What should be there after `path`: [row above it, name, live?], and links used."""
    shown, pen, used = [[gen.TOP, story.start.name, True]], gen.TOP + story.start.height + 1, set()
    for to, word in path:
        q = story.all[to]
        used.add(word)
        full = pen + q.height + 1 > gen.PAGE
        if q.kind == '++' and full and story.all[shown[0][1]].kind == '==':
            shown = shown[:1]
            pen = gen.TOP + story.all[shown[0][1]].height + 1
        elif q.kind == '==' or full:
            shown, pen = [], gen.TOP
        if q.kind == '--':
            shown = [[r, n, False] for r, n, _ in shown]
        used = {u for u in used if u and u[0] != to and u[0] in [n for _, n, _ in shown]}
        shown.append([pen, to, True])
        pen += q.height + 1
    return shown, used


def visit(args):
    # From the picture of the place before this one, and leaving one of its own.
    source, cfg, place, before, done, after = args
    story = gen.Story(source)
    path = story.path[place]
    def typed(word):
        return ''.join(c + 'TTTT' for c in word)
    keys = ''.join(typed(story.all[w[0]].links[w[1]].keys.replace(' ', '~')) for _, w in path[done:] if w) + WAIT
    shown, used = model(story, path)
    want, words = {}, []
    for r, name, live in shown:
        p = story.all[name]
        dim = {c for i, k in enumerate(p.links) if (name, i) in used for c, _ in k.cells}
        for (y, x), ch in p.cells.items():
            if ch != ' ':
                want[r + y, x] = ch, live and (y, x) not in dim
        words += [(k.word, [(r + y, x) for (y, x), _ in k.cells])
                  for i, k in enumerate(p.links) if live and (name, i) not in used and k.word]
    where = '%s after %s' % (path[-1][0] if path else 'start', ' '.join(n for n, _ in path[:-1]))
    got = screen(cfg, keys, before, after)
    if after and gen.DOOR not in open(after, encoding='utf8').read():
        return 'no way out at ' + where
    if {p: x[0] for p, x in got.items()} != {p: x[0] for p, x in want.items()}:
        return 'text differs at ' + where
    inks = {(want[p][1], x[1]) for p, x in got.items()}
    if story.all[shown[-1][1]].puzzle:      # one of the men is chosen, and shines
        return None
    if len(inks) != len({a for a, _ in inks}) or len({b for _, b in inks}) != len(inks):
        return 'colours differ at %s: %s' % (where, inks)
    if len(words) != len(story.words(place)):
        return 'the generator thinks otherwise of what is live at ' + where
    # type all but the last letter of each live word, look, and take it back
    for word, cells in words:
        half = screen(cfg, typed(word[:-1]), after)
        lit = {p for p in half if half[p] != got.get(p)}
        if lit != set(cells[:-1]) or {p: x[0] for p, x in half.items()} != {p: x[0] for p, x in got.items()}:
            return '"%s" lights up wrong at %s' % (word, where)
        if screen(cfg, typed(word[:-1]) + typed('\x7f') * len(word), after) != got:
            return 'backspace leaves a trace of "%s" at %s' % (word, where)
    # leave each word half typed, go for another, then finish the first
    letters = [set(w) for w, _ in words]
    for i, (one, _) in enumerate(words):
        for j, (two, _) in enumerate(words):
            if i != j and not letters[i] & letters[j]:
                a, b = (screen(cfg, typed(k), after) for k in (one[:2] + two[:-1] + one[2:-1],
                                                               one[:-1] + two[:-1] + '#%9'))
                if a != b or sum(a[p] != got[p] for p in got) != len(one) + len(two) - 2:
                    return '"%s" and "%s" get in the way of each other at %s' % (one, two, where)
    return None


def puzzle(cfg, story, name, before):
    """The page of the dancing men, from its picture: every letter goes under all who
    look alike and nowhere else, a wrong one can be taken back, Holmes asks about
    what is missing, and all right is told from nearly right."""
    p = story.all[name].puzzle

    def look(known, more=''):
        keys = ''.join(known.get(c, '').lower() + ' ' for c in p.letters) + more
        got = screen(cfg, ''.join(c + 'TTTT' for c in keys.replace(' ', '~')), before)
        at = lambda r, c: got.get((gen.TOP + r, gen.LEFT + c), (' ',))[0]
        slots = {c: {at(*s) for s in ps} for c, ps in p.slots.items()}
        men = all(at(*q) == ch for m in p.men.values() for q, ch in m.items())
        note = ' '.join(''.join(at(p.notes + y, x) for x in range(60)).strip() for y in range(3)).strip()
        if ''.join(at(p.notes + 3, x) for x in range(60)).strip() != p.CONTROL:
            note = 'the keys are not to be seen'
        return slots, men, note

    known = {}
    for letter, hint, more in p.HINTS + [(None, None, None)]:
        slots, men, note = look(known, '1')
        if not men or slots != {c: {known.get(c, '_')} for c in p.letters}:
            return 'letters go astray with %s known' % ''.join(known)
        if hint and note != ' '.join(hint.split()):
            return 'with %s known Holmes says: %s' % (''.join(known), note)
        if hint and (look(known, '11')[2] != ' '.join(more.split()) or look(known, '111')[2] != note):
            return 'with %s known Holmes does not help on' % ''.join(known)
        known.update({c: c for c in {'E': 'E', 'N': 'NVR', 'L': 'LSI', 'C': 'COM', 'A': 'AHBY'}.get(letter, 'TG')})
    if set(known) != set(p.letters) or look(known)[2] != p.SOLVED:
        return 'solved, and nobody says so'
    if look({**known, 'T': 'G', 'G': 'T'})[2] == p.SOLVED:
        return 'a wrong reading is taken for the right one'
    if look({}, 'q\x7f')[0] != {c: {'_'} for c in p.letters}:
        return 'a letter cannot be taken back'
    # from the first back to the last
    return None if look({}, ',x')[0][p.letters[-1]] == {'X'} else 'the round of men is broken'


def letter(cfg, story, name, before):
    """The page where the player writes: the men are the right ones, flags go to the
    hand that is up, nothing is left of what is taken back, and it goes off only if
    it begins as it must."""
    p, D = story.all[name].puzzle, gen.dancing_men

    def look(keys):
        got = screen(cfg, ''.join(c + 'TT' for c in keys.replace(' ', '~')) + 'T' * 110 + 'MT' * 24 + 'T' * 110, before)
        at = lambda r, c: got.get((gen.TOP + r, gen.LEFT + c), (' ',))[0]
        return ([''.join(at(p.LINE + y, x) for x in range(60)).rstrip() for y in range(4)],
                ' '.join(''.join(at(p.notes + y, x) for x in range(60)).strip() for y in range(3)).strip(), got)

    def line(text):
        rows = [r.rstrip() for r in D.lines(text)]
        letters = text.replace(' ', '')
        return rows + [''.join(' %s  ' % c for c in letters) + ' _']

    empty = look('')
    for text in ('COME HERE AT ONCE', 'NEVER', 'SHE IS IN'):
        if look(text.lower())[0] != line(text):
            return '%s is written: %s' % (text, look(text.lower())[0])
    if look('come here at once ' + '\x7f' * 20)[2] != empty[2]:
        return 'something is left of a line that was taken back'
    if look('cxowmkezz')[0] != line('COME'):
        return 'a letter without a man was written'
    if look('nevergiveinmen')[0] != look('nevergiveinmenhere')[0]:
        return 'the line runs over its end'
    for text, goes in (('come', 1), ('come at once', 1), ('never', 0), ('comes', 0), ('here', 0), ('', 0)):
        note = look(text + '1')[1]
        if (note == p.NO) == bool(goes) or not goes and note != p.NO:
            return '"%s" %s' % (text, 'does not go off' if goes else 'goes off')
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
    shipped = [(n, open(os.path.join(REPO, 'demos', 'story', n + '.story')).read()) for n in ('study', 'dancing')]
    with tempfile.TemporaryDirectory() as tmp, ProcessPoolExecutor(max(1, os.cpu_count() * 3 // 4)) as pool:
        for name, source in (*shipped, ('full pages', FULL)):
            story = gen.Story(source)
            cfg = os.path.join(tmp, name + '.cfg')
            with open(cfg, 'w') as f:
                f.write(gen.generate(story) + '\n')
            if name in dict(shipped):
                same = open(os.path.join(REPO, 'demos', 'story', name + '.cfg')).read() == open(cfg).read()
                ok &= same
                print('%s %s.cfg is what its story gives' % ('ok  ' if same else 'FAIL', name))
            # where a > is about to fire nobody stays
            places = [at for at in story.ways if not story.autos(at)]
            bad, picture = [], {}
            for depth in range(1 + max(len(story.path[at]) for at in story.ways)):
                todo = []
                for i, at in enumerate(a for a in story.ways if len(story.path[a]) == depth):
                    came = tuple(story.path[at])
                    # the last picture on the way here, and how far on the way it is
                    before, done = picture.get(came[:-1], (None, 0))
                    if story.autos(at):
                        picture[came] = before, done
                        continue
                    picture[came] = '%s-%d-%d' % (cfg, depth, i), depth
                    todo.append((source, cfg, at, before, done, picture[came][0]))
                bad += [b for b in pool.map(visit, todo) if b]
            for n, p in story.all.items():
                if p.puzzle:
                    before = next(f for way, (f, _) in picture.items() if way and way[-1][0] == n)
                    check = letter if isinstance(p.puzzle, gen.dancing_men.Letter) else puzzle
                    bad += [b for b in [check(cfg, story, n, before)] if b]
            ok &= not bad
            print('%s %s: %d places, each with a way to an end%s'
                  % ('FAIL' if bad else 'ok  ', name, len(places),
                     ''.join('\n     ' + b for b in bad[:6])))
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
