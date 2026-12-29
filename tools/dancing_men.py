#!/usr/bin/env python3
"""The cipher of the Dancing Men: the figures, a page to break it on, and one to
write in it.

    python3 tools/dancing_men.py AM HERE ABE SLANEY

One man for a letter: nine ways to hold the arms, four to stand. Who ends a word
carries a flag, but for the last one. The figures are ours, not Conan Doyle's."""

import sys
import textwrap

ARMS = [(a, b) for a in ('up', 'out', 'down') for b in ('up', 'out', 'down')]
LEGS = '/ \\', '| |', '/ |', '| \\'
# common letters first, so that they differ by the arms, which are easier to see
LETTERS = 'EAHRSLNYMBTIGOCDPVWUFKXQJZ'
WIDE, ACROSS = 4, 60        # columns of a man, and of the page


def man(letter, flag=False):
    n = LETTERS.index(letter)
    left, right = ARMS[n % 9]
    hand = ' ▸'[flag]
    return ['\\ '[left != 'up'] + 'o' + ('/' + hand if right == 'up' else '  '),
            {'up': ' ', 'out': '-', 'down': '/'}[left] + '|'
            + {'up': '  ', 'out': '-' + hand, 'down': '\\' + hand}[right],
            LEGS[n // 9] + ' ']


def men(text):
    """[(letter, man)] of one message; `/` in it is only a line break."""
    words = text.replace('/', ' ').split()
    return [(c, man(c, i == len(w) - 1 and k < len(words) - 1))
            for k, w in enumerate(words) for i, c in enumerate(w)]


def lines(text):
    """The message as drawn lines."""
    out, all_men = [], men(text)
    for part in text.split('/'):
        n = len(part.replace(' ', ''))
        row, all_men = all_men[:n], all_men[n:]
        out += [''] * bool(out) + [''.join(r).rstrip() for r in zip(*(m for _, m in row))]
    return out


class Puzzle:
    """All messages on one page. One man is chosen, and with him all who look
    alike; a letter goes under every one of them. When all are right, on to
    `solved`; the player may leave it, on to `given`."""

    INTRO = 'A letter names a man wherever he dances. BACKSPACE takes it from him again.'
    CONTROL = 'SPACE next man   1 ask Holmes   2 leave it all to him'
    # Asked for in turn, as long as the letter is not there; the second one if
    # the first is asked for again.
    HINTS = [
        ('E', '“Which of them comes more often than any other?” says Holmes, without '
              'looking up. “And which letter does, in English?”',
         '“Count them on all the papers together,” says Holmes. “There is one who dances '
         'eleven times.”'),
        ('N', '“One of these is a single word,” says Holmes, “on another panel of the door, '
              'below an appeal. Who would answer so shortly? And what?”',
         '“Five letters,” says Holmes, “and two of them you have. I can think of three such '
         'words, and only one of them is an answer.”'),
        ('L', '“He has known her before,” says Holmes. “What would such a man be sure to '
              'write, if he wanted her to listen?”',
         '“Look how one of the messages ends,” says Holmes. “It is a word that begins and '
         'ends with the same man.”'),
        ('C', '“He calls her by her name,” says Holmes, “and she gives him that answer. '
              'What had he asked her to do?”',
         '“Four letters,” says Holmes, “and the last of them you have. It is what one says '
         'to somebody who is far away.”'),
        ('A', '“Go back to the oldest of them,” says Holmes. “It should almost read itself '
              'by now.”',
         '“It begins with a word of two letters,” says Holmes, “and one of them you have. It '
         'ends with a name.”'),
        ('T', '“And the one that is left,” says Holmes, “will tell her where.”',
         '“A word of two letters,” says Holmes, “and then the name of a house, or of whoever '
         'keeps it.”'),
    ]
    SOLVED = ('“Watson,” says Holmes. He has got up, and is reading over your shoulder. '
              'He must have been standing there for some time. (SPACE)')
    KEYS = [('NEXT', ' .\u0102\u0105'), ('PREV', ',\u0103\u0104')]     # and the arrows, as curses calls them

    def __init__(self, solved, given, messages):
        self.solved, self.given = solved, given
        rows, self.men, self.slots, self.cells = [], {}, {}, {}
        for text in messages:
            row = men(text)
            band = next((b for b, used in enumerate(rows) if used + WIDE * (len(row) + 1) <= ACROSS), len(rows))
            if band == len(rows):
                rows.append(-WIDE)
            at, rows[band] = rows[band] + WIDE, rows[band] + WIDE * (len(row) + 1)
            assert rows[band] <= ACROSS, text + ': too long'
            for i, (letter, drawing) in enumerate(row):
                r, c = 1 + 5 * band, at + WIDE * i
                self.men.setdefault(letter, {}).update(
                    {(r + y, c + x): ch for y, line in enumerate(drawing) for x, ch in enumerate(line) if ch != ' '})
                self.slots.setdefault(letter, []).append((r + 3, c + 1))
        assert len(rows) > 1
        self.notes = 5 * len(rows) + 1
        self.height = self.notes + 3
        self.letters = list(self.men)           # in the order they appear
        self.posts = len(self.letters)          # how far apart: this tells one page from another
        for m in self.men.values():
            self.cells.update(m)
        self.cells.update({p: '_' for ps in self.slots.values() for p in ps})
        self.cells.update(self.note(self.INTRO))
        # What does it: (paragraph, keys)
        self.exits = [(solved, ' '.join(self.letters).lower() + ' '), (given, '2')]

    def note(self, text):
        ls = textwrap.wrap(text, ACROSS)
        assert len(ls) <= 3, text
        ls += [''] * (3 - len(ls)) + [self.CONTROL]
        return {(self.notes + y, x): ch for y, line in enumerate(ls) for x, ch in enumerate(line.ljust(ACROSS))}

    def marks(self, blanks):
        """Row 5 is empty: the token walks there, a column for each letter,
        between two posts."""
        return {(5, -1): blanks[0], (5, len(self.letters)): blanks[0], (5, 0): blanks[4]}

    def rules(self, add, head, blanks, way, ups):
        """add(col, lhs, rhs, *heads), cells by (row from the anchor, column of the text);
        way: the column of couriers; ups: the couriers of the two exits.
        In the text the same blanks stand before words. So every rule here looks
        to the right: there is another blank, or the post, and never a letter."""
        post, chosen, after, before, coming, done = blanks[:6]
        step = {'NEXT': after, 'PREV': before}
        n = len(self.letters)
        up = lambda cells: {(r - 5, c): ch for (r, c), ch in cells.items()}
        add(0, {(0, 1): '~'}, {(0, 1): coming}, head(after, 'T'))
        add(0, {(0, 1): post}, {(0, 1 - n): coming}, head(after, 'T'))
        for right in '~', post:
            add(0, {(0, -1): '~', (0, 1): right}, {(0, -1): coming}, head(before, 'T'))
        add(0, {(0, -1): post, (0, 1): '~'}, {(0, n - 1): coming}, head(before, 'T'))
        for i, letter in enumerate(self.letters):
            here = {(0, -1): post, (0, i + 1): '~' if i + 1 < n else post}
            add(i, here, up(self.men[letter]), head(coming, 'T', chosen, '30'))
            add(i, here, up(self.men[letter]), *(head(chosen, k, step[way_], '70')
                                                 for way_, keys in self.KEYS for k in keys.replace(' ', '~')))
            add(i, here, up({p: '&' for p in self.slots[letter]}),
                *(head(chosen, c.lower(), chosen, '30', ' ', c) for c in sorted(LETTERS)),
                *(head(chosen, k, chosen, '70', ' ', '_') for k in '\u0107\x7f\b'))
        # these start from the left post, which is told by the right one
        posts = {(0, n): post, (0, n + 1): '~'}
        first = {c: (self.slots[c][0][0] - 5, self.slots[c][0][1]) for c in self.letters}
        known = {}
        for letter, text, more in self.HINTS:
            asked = {**posts, **known, first[letter]: '!'}
            add(-1, asked, up(self.note(text)), head(post, '1', post, '70', letter))
            told = {p: ch for p, ch in up(self.note(text)).items() if p[0] == self.notes - 5 and ch != ' '}
            add(-1, {**asked, **told}, up(self.note(more)), head(post, '1', post, '70', letter, ' ') + '  0 %d' % 2**50)
            known[first[letter]] = letter
        add(-1, {**posts, (0, way): '~'}, {(0, way): ups[1]}, head(post, '2', post))
        add(-1, {**posts, **up({p: c for c, ps in self.slots.items() for p in ps})},
            {**up(self.note(self.SOLVED)), (0, n): done}, head(post, 'T', post, '70'))
        add(n, {(0, way): '~', (0, n + 1): '~'}, {(0, way): ups[0]}, head(done, '~', '~', '00', ' ', ' ') + '  0 %d' % 2**50)


class Letter:
    """The other way round: above are the men that are known, below the player writes
    a line in them. A letter that has no man cannot be written. It is for `sent` if
    it begins with the word it must; or the player leaves it to Holmes, `given`."""

    FIRST = 'COME'
    INTRO = 'What you write is written in men. SPACE gives the last one a flag, and ends a word.'
    CONTROL = 'BACKSPACE takes back   1 it is ready   2 let Holmes write it'
    NO = ('“Would that bring him?” says Holmes. “Think what she would write to him, if she '
          'wanted him at that door. He has used the word himself.”')
    LINE = 11                   # the first row written on

    def __init__(self, sent, given, known):
        self.cells, half = {}, (len(known) + 1) // 2
        known = sorted(known)
        assert half * WIDE <= ACROSS and set(self.FIRST) <= set(known)
        for i, letter in enumerate(known):
            r, c = 1 + 5 * (i // half), WIDE * (i % half)
            self.cells.update({(r + y, c + x): ch for y, line in enumerate(man(letter))
                               for x, ch in enumerate(line) if ch != ' '})
            self.cells[r + 3, c + 1] = letter
        self.known, self.slots = known, self.LINE + 3
        self.posts = 10 + len(known)
        self.notes, self.height = self.slots + 2, self.slots + 5
        self.cells[self.slots, 1] = '_'
        self.cells.update(self.note(self.INTRO))
        self.exits = [(sent, 'come here at once1'), (given, '2')]

    note = Puzzle.note

    def marks(self, blanks):
        # the last post ends the line: its last place is only for the pen
        return {(5, -1): blanks[0], (5, self.posts): blanks[0], (self.slots, 0): blanks[1],
                (self.slots, ACROSS): blanks[0]}

    def rules(self, add, head, blanks, way, ups):
        """As for Puzzle. The pen is a blank before the `_`, which no text has."""
        post, pen = blanks[:2]
        here = {(0, 1): '_'}
        for letter in self.known:
            drawn = {(y - 3, x): ch for y, line in enumerate(man(letter)) for x, ch in enumerate(line) if ch != ' '}
            add(0, {**here, (0, WIDE): '~'},
                {**drawn, (0, 1): letter, (0, WIDE): pen, (0, WIDE + 1): '_'}, head(pen, letter.lower(), '~', '70'))
        wiped = {(y, x): '~' for y in range(-3, 1) for x in range(-WIDE, 2)}
        add(0, {**here, (0, 1 - WIDE): '!'}, {**{p: ch for p, ch in wiped.items() if p != (0, 0)},
                                              (0, -WIDE): pen, (0, 1 - WIDE): '_'},
            *(head(pen, k, '~', '70', '~') for k in '\u0107\x7f\b'))
        # the flag goes to the hand that is up, out or down
        for y, hand in (-3, '/'), (-2, '-'), (-2, '\\'):
            add(0, {**here, (y, -2): hand, (y, -1): '~'}, {(y, -1): '▸'}, head(pen, '~', pen, '70'))
        posts = {(0, self.posts): post, (0, self.posts + 1): '~'}
        up = lambda cells: {(r - 5, c): ch for (r, c), ch in cells.items()}
        word = {(self.slots, 1 + WIDE * i): ch for i, ch in enumerate(self.FIRST)}
        last = WIDE * len(self.FIRST)
        flag = {(self.LINE + ('▸' not in man(self.FIRST[-1], True)[0]), last - 1): '▸'}
        ready = head(post, '1', post, '00', ' ', ' ') + '  0 %d' % 2**50
        for end in flag, {(self.slots, last + 1): '_'}:
            add(-1, {**posts, (0, way): '~', **up({**word, **end})}, {(0, way): ups[0]}, ready)
        add(-1, posts, up(self.note(self.NO)), head(post, '1', post, '70'))
        add(-1, {**posts, (0, way): '~'}, {(0, way): ups[1]}, head(post, '2', post))


if __name__ == '__main__':
    print('\n'.join('|' + line for line in lines(' '.join(sys.argv[1:]).upper())))
