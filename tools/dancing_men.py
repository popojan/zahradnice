#!/usr/bin/env python3
"""The cipher of the Dancing Men: the figures, and a page to break it on.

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


if __name__ == '__main__':
    print('\n'.join('|' + line for line in lines(' '.join(sys.argv[1:]).upper())))
