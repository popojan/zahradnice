#!/usr/bin/env python3
"""Generate a story to be typed: python3 tools/gen_story.py x.story > x.cfg

    == study            a new page
    -- wife             goes on below the text; all of that goes dim
    ++ desk             goes on below; the words that opened the page stay live,
                        and this paragraph can be reached only once
    Text with a [word], a [word -> paragraph], a [word if desk, not wife].
    > visitor if desk   goes there by itself, once, as soon as it may
    > end               the story may end here

`if` asks which paragraphs have been read. Under == all links and > hold for the
++ paragraphs of that page as well.

On the screen there is the text, which no rule reads, and blanks of several kinds:
    row 1       TOP, and a mark for every paragraph read that an `if` asks about
    the line    in the gap under the newest paragraph: LINE, which one it is, and a cursor,
                whose place tells what has been typed
Rules start from the line. One that needs row 1, or the words that opened the page,
has to be written for every distance between the two that can come about.
"""

import collections
import re
import sys
import textwrap

from gen_galton import rule

# None of these is white space to C, or the parser would lose them.
CURSOR, NEXT, BRUSH, SEED = '\u00a0\u2800\u2007\u2008'    # these are rewritten
KINDS = '\u2002\u2003\u2004\u2005\u2006'        # these are only looked at
TOP, OPENING, READ, LINE = KINDS[:4]
IDS, TYPED, WIDTH, PAGE = 24, 25, 80, 23        # columns of the line; the page
LEFT, MEASURE = 10, 60                          # the text
EDGE = WIDTH - 1                                # column of TOP and OPENING
BACKSPACE = '\u0107\x7f\b'      # curses calls the key 0x107; or it comes raw
LIVE, TYPING, DIM = '70', '30', 'd0'

Link = collections.namedtuple('Link', 'word cells to yes no')


class Paragraph:
    def __init__(self, kind, name, number):
        self.kind, self.name, self.text, self.links, self.auto = kind, name, '', [], []
        self.ending, self.hub = False, None
        self.id = {(0, 1 + number % IDS): KINDS[number // IDS]}

    def set(self):
        """Break the lines; cells are counted from the row above the text."""
        spans, plain, at = [], '', 0
        for m in re.finditer(r'\[([^\]]*?)(?:\s*->\s*(\w+))?(?:\s+if\s+([^\]]+))?\]', self.text):
            plain += self.text[at:m.start()]
            spans.append((len(plain), m))
            plain += m[1]
            at = m.end()
        plain += self.text[at:]
        assert not set('[]@&*$~') & set(plain), '%s: a character with a meaning' % self.name
        self.lines = textwrap.wrap(plain, MEASURE, break_long_words=False, break_on_hyphens=False)
        where, at = {}, 0
        for r, line in enumerate(self.lines):
            at = plain.index(line, at)
            where.update({at + i: (r + 1, LEFT + i) for i in range(len(line))})
            at += len(line)
        self.cells = {p: plain[i] for i, p in where.items()}
        for at, m in spans:
            cells = [(where.get(at + i), ch) for i, ch in enumerate(m[1])]
            assert m[1].isalpha() and None not in dict(cells), '%s: cannot type "%s"' % (self.name, m[1])
            self.links.append(Link(m[1].lower(), cells, m[2] or m[1].lower(), *conditions(m[3])))

    @property
    def height(self):
        return len(self.lines)


def conditions(text):
    words = [w.split() for w in (text or '').split(',') if w.strip()]
    return (frozenset(w[0] for w in words if len(w) == 1),
            frozenset(w[1] for w in words if len(w) == 2 and w[0] == 'not'))


class Story:
    def __init__(self, source):
        self.all, p = collections.OrderedDict(), None
        for line in source.split('\n'):
            m = re.match(r'(==|--|\+\+)\s*(\w+)\s*$', line)
            if m:
                assert m[2] not in self.all, m[2] + ': there are two'
                p = self.all[m[2]] = Paragraph(m[1], m[2], len(self.all))
            elif re.match(r'>\s*end\s*$', line):
                p.ending = True
            elif line.startswith('>'):
                m = re.match(r'>\s*(\w+)(?:\s+if\s+(.+))?$', line)
                yes, no = conditions(m[2])
                p.auto.append(Link('', [], m[1], yes, no | {m[1]}))
            elif line.strip() and not line.startswith('#'):
                p.text += (' ' if p.text else '') + line.strip()
        self.start = next(iter(self.all.values()))
        assert self.start.kind == '==', 'a story begins with =='
        assert len(self.all) <= IDS * len(KINDS), 'too many paragraphs'
        for p in self.all.values():
            p.set()
        links = [k for p in self.all.values() for k in p.links + p.auto]
        for k in links:
            for name in {k.to} | k.yes | k.no:
                assert name in self.all, name + ': no such paragraph'
        asked = {n for k in links for n in k.yes | k.no} | {n for n, p in self.all.items() if p.kind == '++'}
        self.facts = {n: (0, TYPED + i) for i, n in enumerate(n for n in self.all if n in asked)}
        assert TYPED + len(asked) < EDGE, 'too many things to remember'
        self.explore()

    def live(self, p):
        """(link, the paragraph it stands in), automatic ones apart."""
        hubs = [p] + ([self.all[p.hub]] if p.kind == '++' else [])
        def once(k):
            return k._replace(no=k.no | {k.to}) if self.all[k.to].kind == '++' else k
        return [(once(k), h) for h in hubs for k in h.links], [(k, h) for h in hubs for k in h.auto]

    def step(self, place, k):
        """Where a link leads: (paragraph, what has been read, row of the line)."""
        name, read, row = place
        q = self.all[k.to]
        if q.kind == '++':
            p = self.all[name]
            hub = p.name if p.kind == '==' else p.hub if p.kind == '++' else None
            assert hub, '%s ++ %s: what opened the page is dead by then' % (name, k.to)
            assert q.hub in (None, hub), '%s: ++ on two pages' % q.name
            if q.hub is None:
                q.hub, self.again = hub, True
        above = row
        if q.kind == '==' or row + q.height + 1 > PAGE:
            above = 1 + (self.all[q.hub].height + 1 if q.kind == '++' else 0)
        assert above + q.height + 1 <= PAGE, k.to + ': too long for a page'
        self.next_at[k.to].add(row if q.kind != '==' else 1)
        self.next_at[k.to].add(above)
        return k.to, read | ({k.to} & set(self.facts)), above + q.height + 1

    def moves(self, place):
        words, auto = self.live(self.all[place[0]])
        def may(k):
            return k.yes <= place[1] and not k.no & place[1]
        for k, _ in auto:
            if may(k):
                return [k]
        return [k for k, _ in words if may(k)]

    def explore(self):
        """Walk every place there is; from each there must be a way to an end."""
        self.again = True
        while self.again:       # until all ++ know their page
            self.again = False
            self.next_at = collections.defaultdict(set)
            self.next_at[self.start.name].add(1)
            first = (self.start.name, frozenset({self.start.name} & set(self.facts)), self.start.height + 2)
            self.ways, self.path, todo = {}, {first: []}, collections.deque([first])
            while todo:
                at = todo.popleft()
                self.ways[at] = [(k, self.step(at, k)) for k in self.moves(at)]
                for k, to in self.ways[at]:
                    if to not in self.path:
                        self.path[to] = self.path[at] + [k]
                        todo.append(to)
        good = {at for at in self.ways if self.all[at[0]].ending}
        before = collections.defaultdict(set)
        for at, ways in self.ways.items():
            for _, to in ways:
                before[to].add(at)
        todo = list(good)
        while todo:
            more = before[todo.pop()] - good
            good |= more
            todo += more
        for at in self.ways:
            assert at in good, 'no way to an end: ' + ' '.join(k.to for k in self.path[at])
        unseen = set(self.all) - {at[0] for at in self.ways}
        assert not unseen, 'never read: ' + ', '.join(sorted(unseen))
        self.rows = {n: sorted({at[2] for at in self.ways if at[0] == n}) for n in self.all}


def shift(cells, dr, dc=0):
    return {(r + dr, c + dc): ch for (r, c), ch in cells.items()}


def draw(cells):
    return {p: '~' if ch == ' ' else ch for p, ch in cells.items()}


def generate(story, wipe=20):
    out = ['#! {help}', '#help type a word of the story   < leave', '# GENERATED by tools/gen_story.py',
           '#color d 7,DIM', '#timing T 0', '#timing M %s' % wipe,
           '#control < reset', '^', '^%suc' % SEED, '']

    def add(col, lhs, rhs, *heads):
        """Cells as (row from the line, column); the anchor is in column col."""
        out.append(rule(shift(lhs, 0, -col), draw(shift({p: c for p, c in rhs.items() if p != (0, col)}, 0, -col)),
                        *heads))

    add(WIDTH // 2, {}, {(0, EDGE): TOP, (0, 0): NEXT, **story.start.id,
                         **{p: READ for n, p in story.facts.items() if n == story.start.name}}, '==%sT~%s' % (SEED, LIVE))
    add(0, {}, {}, '=<%s<%s70' % (CURSOR, CURSOR))

    for p in story.all.values():
        words, auto = story.live(p)
        firsts = collections.Counter(k.word[0] for k, _ in words)
        assert not firsts or max(firsts.values()) == 1, \
            '%s: words with one first letter: %s' % (p.name, ' '.join(k.word for k, _ in words))
        nodes = [''] + [k.word[:i] for k, _ in words for i in range(1, len(k.word))]
        assert TYPED + len(nodes) <= EDGE, p.name + ': too many letters to type'
        col = {n: TYPED + i for i, n in enumerate(nodes)}
        gone = {**{c: '~' for c in p.id}, (0, 0): '~'}
        # LINE as well, or two places could be told only by their distance
        line = {**p.id, (0, 0): LINE}
        own = shift(p.cells, -p.height - 1)
        for k, home in words + auto:
            q = story.all[k.to]
            far = home is not p
            for row in story.rows[p.name] if far or k.yes or k.no else [None]:
                # row 1, and the words that opened the page, are this far up
                up = 1 - (row or 1)
                top = {(up, EDGE): TOP} if row else {}
                asks = {**top, **{shift({story.facts[n]: 0}, up).popitem()[0]: READ for n in k.yes},
                        **{shift({story.facts[n]: 0}, up).popitem()[0]: '~' for n in k.no}}
                put = up if far else -p.height - 1
                cells = [((r + put, c), ch) for (r, c), ch in k.cells]
                for i, (cell, ch) in enumerate(cells[:-1]):
                    a, b = col[k.word[:i]], col[k.word[:i + 1]]
                    add(a, {**line, **asks}, {cell: ch, (0, b): CURSOR}, '==%s%s~%s' % (CURSOR, ch.lower(), TYPING))
                    add(b, {**line, **asks}, {cell: ch, (0, a): CURSOR},
                        *('==%s%s~%s' % (CURSOR, key, LIVE) for key in BACKSPACE))
                # The word is finished: the line says where to go, the old text goes dim
                fact = story.facts.get(q.name)
                for r in [row] if row or not (fact or (p.kind, q.kind) == ('++', '--')) else story.rows[p.name]:
                    up = 1 - (r or 1)
                    rhs = {**gone, **dict(cells)}
                    if q.kind != '==':
                        if q.kind == '--' or p.kind != '==':
                            rhs.update(own)
                        if q.kind == '--' and p.kind == '++':
                            rhs.update(shift(story.all[p.hub].cells, up))
                    if fact:
                        rhs[up, fact[1]] = READ
                    rhs.update({**q.id, (0, 0): BRUSH if q.kind == '==' else NEXT})
                    add(col[k.word[:-1]], {**line, **asks, **({(up, EDGE): TOP} if r else {})}, rhs,
                        '==%s%s~%s' % (CURSOR, k.word[-1:] or 'T', DIM))

        # Write it down under the line, if there is room for it
        below = {**gone, **p.cells, **shift(line, p.height + 1), (p.height + 1, TYPED): CURSOR,
                 **({(p.height + 1, EDGE): OPENING} if p.kind == '==' else {})}
        full = [r for r in story.next_at[p.name] if r + p.height + 1 > PAGE]
        for r in sorted(story.next_at[p.name] - set(full)) if full else [1]:
            add(0, {**p.id, **({(1 - r, EDGE): TOP} if full else {})}, below, '==%sT~%s' % (NEXT, LIVE))
        for r in sorted(full):
            add(0, {**p.id, (1 - r, EDGE): TOP}, {}, '==%sT%s%s' % (NEXT, BRUSH, LIVE))
        # If not, or on a new page, the line goes up and wipes all it passes
        if full or p.kind == '==' and p is not story.start or any(
                k.to == p.name for ways in story.ways.values() for k, _ in ways if p.kind == '=='):
            row = {(0, c): '~' for c in range(WIDTH)}
            up = {**shift(p.id, -1), (-1, 0): BRUSH}
            stop = OPENING if p.kind == '++' else TOP
            for mark in '~' if p.kind == '++' else '~' + OPENING:
                add(0, {**p.id, (-1, EDGE): mark}, {**row, **shift(row, -1), **up}, '==%sM~%s' % (BRUSH, LIVE))
            add(0, {**p.id, (-1, EDGE): stop}, {**row, **up, (-1, 0): NEXT}, '==%sM~%s' % (BRUSH, LIVE))
    return '\n'.join(out)


if __name__ == '__main__':
    print(generate(Story(open(sys.argv[1]).read())))
