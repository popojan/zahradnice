# What zahradnice can compute, and how short its programs are

Status: 2026-12-31. References checked online that day; the list at the end says how far.

## 1. The class

The state is the screen (a character per cell), the layer `$` restores from, colours, and
the random generator. The score is not state: no rule can read it. A program names finitely
many characters, so everything depends on what the screen is allowed to be.

| Setting | Class |
|---|---|
| Fixed program, infinite screen, finitely many marks | Turing machine |
| Fixed program, fixed screen | finite automaton; with weights a finite Markov chain driven by keys; with `print` a finite transducer |
| Fixed program, input drawn on a screen of *n* cells | linear bounded automaton |
| Fixed program, fixed screen, output queued back to input | Turing machine again |

**Infinite screen.** Tape in a row, the head's cell a nonterminal for the pair (state, symbol),
the neighbour as context: one rule per transition and neighbour. Random choice adds no
computable function as long as the odds are computable [1], and a decimal weight is.

**Screen of n cells.** A rule rewrites cells and cannot insert any, so a derivation never needs
more room than its input. If "accepts" means that *some* run accepts, the languages are exactly
the context-sensitive ones, Type-1, NSPACE(n) [2]. They are closed under complement [3, 4].
Whether determinism costs anything here is the first LBA problem, still open; Savitch gives
DSPACE(n²) as the upper bound [5].

- So "Type-0" is earned only on the infinite screen.
- "Can this screen ever become that one?" is in PSPACE, and PSPACE-complete for a suitable
  fixed program. Sokoban alone is [6].
- On a finite screen halting is decidable, by counting states: true and useless.

**Rewriting without insertion has a name.** `theoretical-background.md` calls spatial replacement
grammars "potentially new". They are *isotonic* or *isometric array grammars*: Rosenfeld, 1970 [7],
each rule replacing a subarray by a congruent one. Milgram and Rosenfeld [8] match array grammars
with Turing machines on an array, and those that never shrink with array-bounded ones: the first
and the third line of the table. What zahradnice adds is weights, clocks, keys and one draw per step.

**Countability.** Programs are countable. Screens are finitely many (fixed), countable (infinite,
finitely many marks) or uncountable (arbitrary infinite pictures).

## 2. A PC is the same thing

A PC with fixed memory is a finite automaton too; only the exponent differs. `primes.cfg` has at
most 80 characters on 23×80 cells: 11.6 kbit, 1.5 kB, about a ZX81, against some 10¹¹ bits.

Neither a PC program nor a `.cfg` says how large the memory is, which is why the unbounded
machine is the useful model of both. `primes.cfg` quits with *no room for more divisors,
--screen 45,80 has it*: an honest out of memory.

**The way out is a pipe.** A finite automaton with one unbounded queue is Turing complete [9],
and a filter whose output is appended to its input has one. A 2-tag system, a family that is
universal [10], here with the rules a→bc, b→a, c→aaa, which walk a Collatz sequence [11]:

```
#control 1 print bc
#control 2 print a
#control 3 print aaa

^Scc

==SaA
==SbB
==ScC
@@@

=1AaS
=1AbS
=1AcS
@@@

=2BaS
=2BbS
=2BcS
@@@

=3CaS
=3CbS
=3CcS
@@@
```

```sh
printf aaaaaaa > q
tail -c +1 -f q | ./zahradnice-headless tag.cfg >> q     # stop it by hand
```

One cell of screen is the whole finite state. From 7 the queue passes 7 11 17 26 13 20 10 5 8 4 2 1;
the file was byte for byte that of a reference simulator, for 3 and for 7. These three rules
compute one sequence; universality is that of the family, with more letters.

## 3. Locality: what "no signal faster than light" excludes

One rule per step, reading a bounded neighbourhood, is a fully asynchronous system. Synchronous
Life needs a global clock, so it is foreign here, but not impossible: any synchronous
q-state cellular automaton runs asynchronously with 3q² states, a cell waiting for neighbours
that are behind [12], later q²+2q [13]. For Life that is 12 or 8 states: a price, not a wall.

The engine itself is not local in two places, and programs lean on both:

- the draw is over the whole screen;
- "a clock has nothing left to do" is a global fact, delivered at once. An interval clock beside
  an immediate one sees only settled screens, and a filter reads its next key by the same signal.

The clean class is tasks whose *result* does not depend on the order of independent events. The
abelian sandpile is the model case [14].

## 4. Program size

By the invariance theorem the shortest programs of two languages differ by at most a constant,
the size of an interpreter of one in the other [15]. The fair number is therefore
**interpreter + sum of programs** over a fixed set, not the size of one program.

Measured 2026-12-31, bytes, `gzip -9`:

| | |
|---|---|
| engine, curses / headless, dynamic | 70,609 / 53,876 |
| gawk / liblua 5.4, dynamic | 459,350 / 140,541 |
| all a game needs on a bare kernel, zahradnice / Lua | 278,047 / 233,444 |
| `primes.cfg`, as is / without comments | 2,866 / 1,669 |
| `snake.cfg` / `tetris.cfg`, without comments | 1,096 / 2,381 |
| primes to 1000 in awk / Python, not compressed | 70 / 66 |

- That `primes.cfg` shrinks to a third is no merit: it has 416 similar rules. Only the final size counts.
- The verdict hangs on the boundary. Main binaries alone say the engine is half of Lua; linked
  statically, with everything a game needs, it is a fifth larger. Only the latter is a fair count:
  `experiments/size-contest/METHOD.md`.
- **A break-even point need not exist.** Totals are lines, *interpreter + N × mean program*. They
  cross only if the larger interpreter has the shorter programs.
- But an advantage is bounded. Lua can carry a zahradnice interpreter as a library, paid once, and
  from then on be no longer than zahradnice. Zahradnice on a finite screen cannot return the favour.

**Is there an O-notation for this?** The invariance theorem is it: K is defined up to + O(1), so for
large objects all universal languages are equally good, and what a contest measures is exactly the
constant that the notation throws away. Two things remain of it:

- *The rate.* Bytes per further program have a floor. If tasks come from a computable distribution
  P, the expected K is its entropy up to a constant that depends on P [21]. A language is a guess of P: its programs of length
  *l* get probability 2^-*l*, and what it pays above the floor is the divergence of its guess from P.
  "Good for grid worlds" means precisely that.
- *Which language is best* therefore has no answer without P, and K itself is not computable. Theory
  gives the form of the answer and bounds, a few tasks have to give the number.

**Where does the minimum end?** Nowhere by itself: under the kernel is firmware, then microcode, then
gates, each an interpreter of the one above. It is the same constant again. But a layer both languages
stand on cancels in the difference, so the place to stop is the last layer they share. "No kernel" is
only another such choice:

- SectorLISP boots from the BIOS in 436 bytes, with a garbage collector [22].
- Ingalls on Smalltalk: "An operating system is a collection of things that don't fit into a
  language. There shouldn't be one." [23]
- Zahradnice asks little of a machine: a grid of cells, keys, a clock, random numbers, a place to read
  programs from. No processes, no files to write. The text mode of a PC is that grid already, a
  character and two colours per cell, though of 256 characters.

## 5. Relatives

| Language | Kinship | Difference |
|---|---|---|
| Thue, 2000 [16] | an arbitrary matching rule at an arbitrary place; Type-0 by design | strings, which grow; no time, no colour |
| MarkovJunior [17] | rewriting on a grid, random matches, both sides of a rule the same size | an *ordered* list of rules; built to generate, not to be played |
| PuzzleScript [18] | patterns on a grid as game rules | turns; rules repeat until none matches |
| Binary lambda calculus | the floor for pure computation: a 383-byte interpreter [19], a sieve in 167 bits [20] | no grid, no clock |

PuzzleScript is called Turing complete in the press; I found no proof. MarkovJunior's author says
it *loses* Turing completeness by not being deterministic, a narrower use of the term than in section 1.

## References

Read at the source, or the relevant passage of it:

- [11] Tag system, Wikipedia: rules and trace, after De Mol 2008. https://en.wikipedia.org/wiki/Tag_system
- [12] K. Nakamura, *Asynchronous cellular automata and their computational ability*, Systems, Computers, Controls 5(5), 58–66, 1974; as described in N. Fatès, *A guided tour of asynchronous cellular automata*, sec. 5.1, https://arxiv.org/pdf/1406.0792
- [13] Lee, Peper et al., also after Fatès, sec. 5.1
- [16] https://esolangs.org/wiki/Thue
- [17] https://github.com/mxgmn/MarkovJunior
- [19] https://jart.dev/lambda/ (moved from justine.lol)
- [20] J. Tromp, IOCCC 2012, https://www.ioccc.org/2012/tromp/

Bibliography confirmed, the result taken from secondary sources:

- [1] K. de Leeuw, E. F. Moore, C. E. Shannon, N. Shapiro, *Computability by probabilistic machines*, Automata Studies, 183–212, 1956. The condition on the odds is from memory. https://doi.org/10.1515/9781400882618-010
- [2] S.-Y. Kuroda, *Classes of languages and linear-bounded automata*, Information and Control 7(2), 207–223, 1964. https://doi.org/10.1016/s0019-9958(64)90120-2
- [3] N. Immerman, *Nondeterministic space is closed under complementation*, SIAM J. Comput. 17(5), 935–938, 1988. https://doi.org/10.1137/0217058
- [4] R. Szelepcsényi, *The method of forced enumeration for nondeterministic automata*, Acta Informatica 26(3), 279–284, 1988. https://doi.org/10.1007/BF00299636
- [5] W. J. Savitch, *Relationships between nondeterministic and deterministic tape complexities*, JCSS 4(2), 177–192, 1970. https://doi.org/10.1016/S0022-0000(70)80006-X
- [6] J. C. Culberson, *Sokoban is PSPACE-complete*, 1997, by reduction from LBAs. https://doi.org/10.7939/R3JM23K33
- [9] Queue automaton, Wikipedia; the statement has no inline citation there. https://en.wikipedia.org/wiki/Queue_automaton
- [10] J. Cocke, M. Minsky, *Universality of tag systems with P = 2*, J. ACM 11, 15–20, 1964. https://doi.org/10.1145/321203.321206
- [14] D. Dhar, *Self-organized critical state of sandpile automaton models*, Phys. Rev. Lett. 64, 1613–1616, 1990; proof in https://arxiv.org/abs/cond-mat/0301481
- [15] Li and Vitányi, Theorem 2.1.1; survey: https://arxiv.org/pdf/0809.2754
- [21] P. Grünwald, P. Vitányi, *Shannon information and Kolmogorov complexity*, Theorem 2.10. https://homepages.cwi.nl/~paulv/papers/info.pdf
- [22] https://justine.lol/sectorlisp2/
- [23] D. H. H. Ingalls, *Design principles behind Smalltalk*, Byte 6(8), 1981. https://www.cs.virginia.edu/~evans/cs655/readings/smalltalk.html
- [18] https://www.puzzlescript.net/Documentation/rules.html for the patterns; "until none matches" after https://dl.acm.org/doi/fullHtml/10.1145/3582437.3582467

Seen only as search excerpts (DTIC refuses scripts). **Read before citing in a paper**, above all
whether [8] states its theorems for isotonic grammars or only for monotonic ones:

- [7] A. Rosenfeld, *Isotonic grammars, parallel grammars, and picture grammars*, Univ. of Maryland TR 70-111, 1970. https://apps.dtic.mil/sti/trecms/pdf/AD0708402.pdf
- [8] D. L. Milgram, A. Rosenfeld, *Array automata and array grammars*, IFIP Congress 71. https://apps.dtic.mil/sti/tr/pdf/AD0740142.pdf
- For the isotonic case also C. R. Cook, P. S.-P. Wang, *A Chomsky hierarchy of isotonic array grammars and languages*, CGIP 8, 144–152, 1978. https://doi.org/10.1016/S0146-664X(78)80022-7
