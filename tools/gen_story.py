#!/usr/bin/env python3
"""Generate a story to be typed: python3 tools/gen_story.py x.story > x.cfg

    == study            a new page
    -- wife             goes on below the text; all of that goes dim
    ++ desk             goes on below; all words above can still be typed
    Text with a [word], or a [word -> paragraph]. An empty line is an empty row.
    |a line drawn just as it stands
    :A MESSAGE          in dancing men (tools/dancing_men.py)
    ? done gone A MESSAGE | ANOTHER     nothing but these, to be read by the player;
                        then goes to `done`, or to `gone` if the player gives up
    ! done gone ABCD    a line to be written by the player, with the men of these letters
    > visitor if desk, not wife     goes there by itself, once, when these have
                        (not) been read; in force until the text goes dim
    > end               the story may end here

Rules only look around themselves; what is far is told by something that travels.
The blank before a word counts the letters typed. The last one sends off a courier,
a black sign in the margin that says which paragraph is wanted: up to row 1, where
is written what has been read; down to the pen, a mark under the newest paragraph,
where it writes its own. A token then goes up, to wait for the next courier. If the
page is full, the courier turns back from the pen and wipes all it passes.
"""

import collections
import re
import sys
import textwrap

import dancing_men
from gen_galton import rule

# Blanks, all different; none is white space to C, or the parser would lose them
COUNT = '\u00a0\u2002\u2003\u2004\u2005\u2006\u2008\u2009\u200a\u205f'      # letters typed
TOKEN, DIMMER, SIGN, SEED = '\u2800\u2007\u2000\u2001'
DOOR = '\u202f'                         # in the corner that no page wipes: F10 leaves, for q is a letter
MARK = COUNT[0]                         # where nobody counts letters: only looked at
COURIER = 0x1400                        # three signs for each paragraph: up, down, wiping
# Columns: end of the page, "this row is text", courier, end of the opening, token,
# signs; then the text, and the number of a paragraph
FLOOR, TEXT, WAY, OPENING, HOME, DIMS, LEFT, NUMBER = 0, 1, 2, 4, 5, 8, 10, 70
MEASURE, WIDTH, TOP, PAGE = 60, 80, 3, 23       # TOP: the first row for the pen
BACKSPACE = '\u0107\x7f\b'             # curses calls the key 0x107; or it comes raw
BEGUN, LAST = 2**20, 2**50      # weights: a new word has 1. No rule for letters sees a word end
LIVE, TYPING, DIM, BLACK = '70', '30', 'd0', '00'

Link = collections.namedtuple('Link', 'word cells to keys')
Auto = collections.namedtuple('Auto', 'to yes no')
# Live paragraphs, their links that are spent, what has been read, > in force, the
# row of the pen, and the one it had under the paragraph that opened the page
Place = collections.namedtuple('Place', 'live used read watch pen opening')


class Paragraph:
    def __init__(self, kind, name, number):
        self.kind, self.name, self.text, self.links, self.auto = kind, name, [], [], []
        self.ending, self.puzzle = False, None
        self.up, self.down, self.wipe = (chr(COURIER + 3 * number + i) for i in range(3))
        # in blanks that no puzzle rewrites
        self.number = {(0, NUMBER + i): COUNT[6 + number // 4 ** i % 4] for i in range(4)}

    def set(self):
        """Break the lines; cells are counted from the row above the text."""
        if self.puzzle:
            assert self.kind == '==' and not self.text and not self.auto, self.name + ': a puzzle has a page of its own'
            self.height = self.puzzle.height
            self.cells = {(r, LEFT + c): ch for (r, c), ch in self.puzzle.cells.items()}
            self.links = [Link('', [], to, keys) for to, keys in self.puzzle.exits]
            return
        while self.text and not self.text[-1]:
            self.text.pop()
        blocks = []             # prose, an empty row, or a drawn line
        for line in self.text:
            if line and line[0] != '|' and blocks and blocks[-1] and blocks[-1][0] != '|':
                blocks[-1] += ' ' + line
            else:
                blocks.append(line)
        self.height, self.cells = 0, {}
        for block in blocks:
            drawn = block[:1] == '|'
            plain, spans, at = '', [], 0
            for m in () if drawn else re.finditer(r'\[([^\]]*?)(?:\s*->\s*(\w+))?\]', block):
                plain += block[at:m.start()]
                spans.append((len(plain), m))
                plain += m[1]
                at = m.end()
            plain += block[drawn or at:]
            assert not set('[]@&*$~') & set(plain), '%s: a character with a meaning' % self.name
            lines = [plain] if drawn else textwrap.wrap(
                plain, MEASURE, break_long_words=False, break_on_hyphens=False) or ['']
            assert max(map(len, lines)) <= MEASURE, self.name + ': too wide'
            where, at = {}, 0
            for line in lines:
                self.height += 1
                at = plain.index(line, at)
                where.update({at + i: (self.height, LEFT + i) for i in range(len(line))})
                at += len(line)
            self.cells.update({p: plain[i] for i, p in where.items()})
            for at, m in spans:
                word = m[1]
                assert word.isalpha() and 1 < len(word) <= len(COUNT) and plain[at - 1:at] in ('', ' '), \
                    '%s: cannot type "%s"' % (self.name, word)
                self.links.append(Link(word.lower(), [(where[at + i], ch) for i, ch in enumerate(word)],
                                       m[2] or word.lower(), word.lower()))


class Story:
    def __init__(self, source):
        self.all, p = {}, None
        for line in source.split('\n'):
            m = re.match(r'(==|--|\+\+)\s*(\w+)\s*$', line)
            if m:
                assert m[2] not in self.all, m[2] + ': there are two'
                p = self.all[m[2]] = Paragraph(m[1], m[2], len(self.all))
            elif re.match(r'>\s*end\s*$', line):
                p.ending = True
            elif line.startswith('>'):
                m = re.match(r'>\s*(\w+)(?:\s+if\s+(.+))?$', line)
                asks = [w.split() for w in (m[2] or '').split(',') if w.strip()]
                p.auto.append(Auto(m[1], frozenset(w[-1] for w in asks if w[0] != 'not'),
                                   frozenset(w[-1] for w in asks if w[0] == 'not') | {m[1]}))
            elif line.startswith('?'):
                done, gone, texts = line[1:].split(None, 2)
                p.puzzle = dancing_men.Puzzle(done, gone, [m.strip() for m in texts.split('|')])
            elif line.startswith('!'):
                done, gone, known = line[1:].split()
                p.puzzle = dancing_men.Letter(done, gone, known)
            elif line.startswith(':'):
                p.text += ['|' + row for row in dancing_men.lines(line[1:].strip())]
            elif p and not line.startswith('#') and (line.strip() or p.text):
                p.text.append(line.rstrip() if line[:1] == '|' else line.strip())
        self.start = next(iter(self.all.values()))
        assert self.start.kind == '==', 'a story begins with =='
        assert len(self.all) <= 200, 'too many paragraphs'
        for p in self.all.values():
            p.set()
        autos = [a for p in self.all.values() for a in p.auto]
        asked = set().union(*(a.yes | a.no for a in autos))
        for name in asked | {k.to for p in self.all.values() for k in p.links}:
            assert name in self.all, name + ': no such paragraph'
        # columns of row 1
        row = iter(range(LEFT, WIDTH))
        self.read = {n: next(row) for n in self.all if n in asked}
        self.watch = {n: next(row) for n, p in self.all.items() if p.auto}
        self.explore()

    def words(self, place):
        return [(n, i, k) for n in self.all if n in place.live
                for i, k in enumerate(self.all[n].links) if (n, i) not in place.used]

    def autos(self, place):
        return [a for n in self.all if n in place.watch for a in self.all[n].auto
                if a.yes <= place.read and not a.no & place.read]

    def step(self, at, to, word=None):
        """The place after `at`; `word` is (paragraph, number of the link)."""
        q = self.all[to]
        live, pen, opening = at.live, at.pen, at.opening
        full = pen + q.height + 1 > PAGE
        if q.kind != '++':
            if q.kind == '--' and not full:
                self.dims |= live
            live = frozenset()
        if q.kind == '==' or full:
            if q.kind != '==':
                self.full[to].add(pen)
            if q.kind == '++' and opening:
                live, pen = frozenset(n for n in live if self.all[n].kind == '=='), opening
            else:
                live, pen, opening = frozenset(), TOP, None
        assert pen + q.height + 1 <= PAGE, to + ': too long for a page'
        assert to not in live, to + ': twice on one page'
        pen += q.height + 1
        used = frozenset(u for u in at.used | {word} if u and u[0] in live)
        live |= {to}
        return Place(live, used,
                     at.read | ({to} & set(self.read)),
                     (at.watch if q.kind == '++' else frozenset()) | ({to} & set(self.watch)),
                     pen, pen if q.kind == '==' else opening)

    def explore(self):
        """Walk every place there is; from each there must be a way to an end."""
        self.full, self.dims = collections.defaultdict(set), frozenset()
        none = frozenset()
        first = self.step(Place(none, none, none, none, TOP, None), self.start.name)
        self.ways, self.path, todo = {}, {first: []}, collections.deque([first])
        ends = lambda at: any(self.all[n].ending for n in at.live)
        while todo:
            at = todo.popleft()
            story = ' '.join(n for n, _ in self.path[at])
            autos, words = self.autos(at), self.words(at)
            assert len(autos) < 2, 'two > at once: %s after %s' % (' '.join(a.to for a in autos), story)
            firsts = collections.Counter(k.word[0] for _, _, k in words if k.word)
            assert not firsts or max(firsts.values()) == 1, 'words with one first letter: %s after %s' % (
                ' '.join(k.word for _, _, k in words), story)
            self.ways[at] = [((a.to, None), self.step(at, a.to)) for a in autos] or [
                ((k.to, (n, i)), self.step(at, k.to, (n, i))) for n, i, k in words]
            for move, to in self.ways[at]:
                if to not in self.path:
                    self.path[to] = self.path[at] + [move]
                    todo.append(to)
        good, before = {at for at in self.ways if ends(at)}, collections.defaultdict(set)
        for at, ways in self.ways.items():
            for _, to in ways:
                before[to].add(at)
        todo = list(good)
        while todo:
            more = before[todo.pop()] - good
            good |= more
            todo += more
        # the trap itself first, not all the places that lead to it
        for at in sorted(set(self.ways) - good, key=lambda at: (len(self.ways[at]), len(self.path[at]))):
            raise AssertionError('no way to an end: ' + ' '.join(n for n, _ in self.path[at]))
        unseen = set(self.all).difference(*(at.live for at in self.ways))
        assert not unseen, 'never read: ' + ', '.join(sorted(unseen))


def generate(story, wipe=20):
    out = ['#! {help}', '#help type a word of the story   F12 a bookmark   F10 leave', '# GENERATED by tools/gen_story.py',
           '#color d 7,DIM', '#timing T 0', '#timing M %s' % wipe, '#control Q return ../../programs/index.cfg',
           '^', '^%suc' % SEED, '^%sur' % DOOR, '', '=Q%s\u0112%s' % (DOOR, DOOR), '@@@']
    every, said = list(story.all.values()), set()
    posts = [p.puzzle.posts for p in every if p.puzzle]
    assert len(posts) == len(set(posts)), 'two pages of men with their posts equally far apart'

    def say(text):
        out.append('\n# ' + text)

    def add(col, lhs, rhs, *heads):
        """Cells as (row from the anchor, column); the anchor is in column `col`."""
        if heads:
            lhs, rhs = ({(r, c - col): '~' if ch == ' ' else ch for (r, c), ch in side.items()}
                        for side in (lhs, rhs))
            text = rule(lhs, rhs, *heads)
            if text not in said:
                out.append(text)
                said.add(text)

    def head(anchor, key, new='~', ink=BLACK, see='', put=''):
        return '==%s%s%s%s%s%s' % (anchor, key, new, ink, see or ' ' * bool(put), put)

    first = story.start
    say('row 1, and the first paragraph on its way')
    add(WIDTH // 2, {}, {(0, WAY): MARK, (0, HOME): MARK, (1, WAY): first.down, (2, WAY): MARK,
                         **{(0, story.read[n]): MARK for n in [first.name] if n in story.read},
                         **{(0, story.watch[n]): MARK for n in [first.name] if n in story.watch},
                         **({(PAGE - 1, FLOOR): MARK} if story.full else {})}, head(SEED, 'T'))

    say('typing: the n-th letter of any word, and back; a word begun goes first')
    letters = collections.defaultdict(set)
    for p in every:
        for k in p.links:
            for i, (_, ch) in enumerate(k.cells[:-1]):
                letters[i].add(ch)
    for i, chars in sorted(letters.items()):
        add(0, {(0, i + 1): '&'}, {(0, i + 1): '&'}, *(
            '%s  0 %d' % (head(*h, ch, ch), BEGUN << i if i else 1) for ch in sorted(chars) for h in
            [(COUNT[i], ch.lower(), COUNT[i + 1], TYPING)] + [(COUNT[i + 1], b, COUNT[i], LIVE) for b in BACKSPACE]))
    say('the last letter: send off a courier. The whole line is read, to tell the word\n# from the same one elsewhere')
    sent = {}
    for p in every:
        for k in p.links:
            if not k.word:
                continue
            (r, start), n = k.cells[0][0], len(k.word)
            line = tuple(sorted((c, ch) for (y, c), ch in p.cells.items() if y == r and ch not in ' !%'))
            to = sent.setdefault((start, n, line), k.to)
            assert to == k.to, '%s: "%s" stands in the same line elsewhere, and leads to %s' % (p.name, k.word, to)
    for (start, n, line), to in sent.items():
        word = [(c, ch) for c, ch in line if start <= c < start + n]
        add(start - 1, {**{(0, c): ch for c, ch in line}, (0, TEXT): MARK, (0, WAY): '~'},
            {**{(0, c): ch for c, ch in word}, (0, WAY): story.all[to].up},
            head(COUNT[n - 1], word[-1][1].lower(), ink=DIM, see=' ', put=' ') + '  0 %d' % LAST)

    say('the courier goes up; there, if the token is back, it is written down who came')
    called = [p for p in every if any(m[0] == p.name for ways in story.ways.values() for m, _ in ways)]
    add(WAY, {(-1, WAY): '~'}, {(-1, WAY): '*'}, *(head(p.up, 'T') for p in called))
    alike = collections.defaultdict(list)
    for p in called:
        row = {} if p.kind == '++' else {(-1, c): '~' for c in story.watch.values()}
        row.update({(-1, c): MARK for d in (story.read, story.watch) for n, c in d.items() if n == p.name})
        alike[tuple(sorted(row.items()))].append(p)
    for row, ps in alike.items():
        add(WAY, {(-1, WAY): MARK, (0, HOME): TOKEN}, {**dict(row), (0, HOME): '~'},
            *(head(p.up, 'T', p.down) for p in ps))
    say('down to the pen')
    add(WAY, {(1, WAY): '~'}, {(1, WAY): '*'}, *(head(p.down, 'T') for p in every))

    say('no room, or a new page: wipe on the way up, to row 1 or, after ++, to the opening')
    pages = [p for p in called if p.kind == '==']
    add(WAY, {(-1, WAY): '~', (1, WAY): '&'}, {(1, WAY): '&'}, *(head(p.down, 'T', see=MARK, put=p.wipe) for p in pages))
    turns = collections.defaultdict(list)
    for n, pens in story.full.items():
        for pen in pens:
            turns[pen].append(story.all[n])
    for pen, ps in sorted(turns.items()):
        add(WAY, {(1, WAY): '&', (PAGE - pen + 1, FLOOR): MARK}, {(1, WAY): '&'},
            *(head(p.down, 'T', see=MARK, put=p.wipe) for p in ps))
    row = {(0, c): '~' for c in range(WIDTH) if c not in (WAY, FLOOR)}     # the floor stays
    whole = pages + [p for p in every if p.kind == '--' and p.name in story.full]
    part = [p for p in every if p.kind == '++' and p.name in story.full]
    add(WAY, {(-1, WAY): '!'}, {**row, (-1, WAY): '*'}, *(head(p.wipe, 'M', see=MARK) for p in whole))
    add(WAY, {(-1, WAY): '!', (-1, OPENING): '~'}, {**row, (-1, WAY): '*'}, *(head(p.wipe, 'M', see=MARK) for p in part))
    add(WAY, {(-1, WAY): MARK}, {**row, (1, WAY): MARK}, *(head(p.wipe, 'M', p.down) for p in whole + part))
    add(WAY, {(-1, OPENING): MARK}, {**row, (-1, WAY): MARK, (-2, WAY): '&'},
        *(head(p.wipe, 'M', put=p.down) for p in part))

    say('the paragraphs')
    for p in every:
        end = p.height + 2      # the new row of the pen, from the courier
        cells = {(r + 1, c): ch for (r, c), ch in p.cells.items()}
        cells.update({(r + 2, TEXT): MARK for r in range(p.height) if p.links and not p.puzzle})
        cells.update({(r + 1, c - 1): COUNT[0] for k in p.links for (r, c), _ in k.cells[:1]})
        cells.update({(1, WAY): '~', (end, WAY): MARK,
                      **({(1, HOME): DIMMER} if p.kind == '--' else {(end, HOME): TOKEN})})
        if p.kind == '==':
            cells[end, OPENING] = MARK
        if p.puzzle:
            cells.update({(r + 1, LEFT + c): ch for (r, c), ch in p.puzzle.marks(COUNT).items()})
        if p.name in story.dims:
            cells.update({(end, c): ch for (_, c), ch in p.number.items()})
        room = {(r + 1, FLOOR): '~' for r in range(p.height + 1)} if p.name in story.full else {}
        add(WAY, {(1, WAY): MARK, **room, **({(-1, WAY): MARK} if p.kind == '==' else {})}, cells,
            head(p.down, 'T', ink=LIVE))

    for p in every:
        if p.puzzle:
            say('the dancing men: ' + p.name)
            for name in p.puzzle.exits:
                assert story.all[name[0]].kind == '==', name[0] + ': after a puzzle comes a new page'
            p.puzzle.rules(add, head, COUNT, WAY - LEFT, [story.all[to].up for to, _ in p.puzzle.exits])

    say('the token goes home; after -- it leaves signs, which turn the text dim')
    add(HOME, {(-1, HOME): '~'}, {(-1, HOME): '*'}, head(TOKEN, 'T'))
    if any(p.kind == '--' for p in every):
        add(HOME, {(-1, HOME): '~'}, {(-1, HOME): '*', (0, DIMS): SIGN}, head(DIMMER, 'T'))
        add(HOME, {(-1, HOME): MARK}, {}, head(DIMMER, 'T', TOKEN))
        add(DIMS, {(0, NUMBER): '~'}, {}, head(SIGN, 'T'))
    for n in story.all:
        p = story.all[n]
        if n in story.dims:
            cells = {(r - p.height - 1, c): ch for (r, c), ch in p.cells.items()}
            cells.update({(r - p.height - 1, c - 1): '~' for k in p.links for (r, c), _ in k.cells[:1]})
            add(DIMS, p.number, {**cells, **{c: '~' for c in p.number}}, head(SIGN, 'T', ink=DIM))
    if story.watch:
        say('what goes on by itself')
    for n, c in story.watch.items():
        for a in story.all[n].auto:
            add(HOME, {(-1, HOME): MARK, (-1, c): MARK, (0, WAY): '~',
                       **{(-1, story.read[m]): MARK for m in a.yes}, **{(-1, story.read[m]): '~' for m in a.no}},
                {(0, WAY): story.all[a.to].up}, head(TOKEN, 'T', TOKEN))
    return '\n'.join(out)


if __name__ == '__main__':
    print(generate(Story(open(sys.argv[1]).read())))
