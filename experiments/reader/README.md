# Reader: a trained recogniser as a grammar

`programs/math/reader.cfg` reads digits drawn with the mouse. It is what the keep
fabric (`experiments/fabric`, loom) comes to when its rows are not simulated but
*are* rules: "these cells are ink, those are not" is the left side of a rule, its
synapses are the weights, and the sum is a lottery.

- **Any cell of ink is a place to look from**, so there is no frame and no centring:
  the grammar tries every rule at every cell anyway.
- **No negative synapses**: a rule cannot take a vote back.
- **A lead has to be made larger**, since a vote is one draw. The judge counts three
  equal votes in a row, which is the share to the third power, and that is what
  training maximises.

Unlike the fabric this was trained outside, by gradient (`train.py`), not by the keep
law and not in matter. The keep law with synapses kept from going below zero reached
0.92 with 1000 rows as a plain sum (floats, 0.90 with 600 rows in 0..9), but its
shares are so even, 0.12 against 0.11, that no lottery can tell them apart.

| | right |
|---|---|
| this rule set by arithmetic, 5000 test digits, 8 to 20 cells high | 0.84 |

There is no frame, but there is a size: rows have fixed offsets. Trained on digits 9
to 14 cells high, it read nines of 20 cells as noughts. Now 8 to 20 are learned (1000
test digits each, by arithmetic; before that, in brackets):

| height | all | nines |
|---|---|---|
| 8 | 0.77 (0.73) | 0.80 (0.86) |
| 11 | 0.90 (0.92) | 0.88 (0.95) |
| 14 | 0.90 (0.85) | 0.84 (0.74) |
| 17 | 0.86 (0.67) | 0.76 (0.42) |
| 20 | 0.81 (0.54) | 0.58 (0.14) |

MNIST is American, so half of the sevens get a bar here, half of the ones a flag and
half of the nines a curled tail. An earlier rule set without the first two read 0.54
of the barred sevens and 0.35 of the flagged ones; with them, 0.79 and 0.95.

`reader.cfg` lays out the paper, `reader-votes.cfg` reads, `reader-read.cfg` shows the
answer and is still: when the first bar is full there is nothing left to vote on.

The digits are MNIST thinned to a line one cell wide (`digits.txt`), not drawings of
a real hand with a real mouse. That remains to be seen.

    python3 experiments/reader/train.py ~/github/loom/model/data
    python3 tools/gen_reader.py
    python3 tests/reader.py 80
