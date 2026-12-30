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
| this rule set by arithmetic, 5000 test digits | 0.86 |
| the first 80 of them by arithmetic | 0.91 |
| the same by `reader.cfg`, headless | 0.89 |

MNIST is American, so half of the sevens get a bar here and half of the ones a flag.
Without that, 0.54 of the barred sevens were read and 0.35 of the flagged ones; with
it, 0.79 and 0.95 (150 test digits each).

`reader.cfg` lays out the paper, `reader-votes.cfg` reads, `reader-read.cfg` shows the
answer and is still: when the first bar is full there is nothing left to vote on.

The digits are MNIST thinned to a line one cell wide (`digits.txt`), not drawings of
a real hand with a real mouse. That remains to be seen.

    python3 experiments/reader/train.py ~/github/loom/model/data
    python3 tools/gen_reader.py
    python3 tests/reader.py 80
