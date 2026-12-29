#!/usr/bin/env python3
"""The cipher of the Dancing Men, for a .story file:

    python3 tools/dancing_men.py AM HERE ABE SLANEY

One man for a letter: nine ways to hold the arms, four to stand. Who ends a word
carries a flag, but for the last one. The figures are ours, not Conan Doyle's."""

import sys

ARMS = [(a, b) for a in ('up', 'out', 'down') for b in ('up', 'out', 'down')]
LEGS = '/ \\', '| |', '/ |', '| \\'
# common letters first, so that they differ by the arms, which are easier to see
LETTERS = 'EAHRSLNYMBTIGOCDPVWUFKXQJZ'


def man(letter, flag=False):
    n = LETTERS.index(letter)
    left, right = ARMS[n % 9]
    hand = ' ▸'[flag]
    return ['\\ '[left != 'up'] + 'o' + ('/' + hand if right == 'up' else '  '),
            {'up': ' ', 'out': '-', 'down': '/'}[left] + '|'
            + {'up': '  ', 'out': '-' + hand, 'down': '\\' + hand}[right],
            LEGS[n // 9] + ' ']


def message(words):
    men = [man(c, i == len(w) - 1 and k < len(words) - 1) for k, w in enumerate(words) for i, c in enumerate(w)]
    return ['|' + ''.join(row).rstrip() for row in zip(*men)]


if __name__ == '__main__':
    print('\n'.join(message([w.upper() for w in sys.argv[1:]])))
