# How to compare languages by size fairly

A language pays twice: once for its runtime, *S*, and for every program, *P*. Report both, never
only one, and never only their sum.

## S, the runtime

**The smallest root file system in which the program runs on a bare Linux kernel**, as `tar | gzip -9`.
Whoever needs a shell, a terminal database or a library puts it in, so nothing has to be argued
about. It is proven, not estimated: the contest's tests are run in it, no network, read-only.

- Static, stripped, musl, the same compiler, the same flags (`-Os`, LTO, sections collected).
  Upstream sources of a fixed release; build options may be chosen, source is not edited.
- A library no task needs is left out or stubbed. No task has sound, so the engine is built with
  `fair/stub`. If one task gets sound, every language pays for sound.
- Not counted, being the same for all: kernel, terminal, gzip, compiler.
- A language that runs on another (PuzzleScript on JavaScript) brings that too, the smallest there is.
- Two classes, each with its own S: games on a terminal, and filters, which need no terminal.

`fair/make.sh` does this. 2026-12-31, bytes:

| | binary, gzip | with it | **root, tar.gz** |
|---|---|---|---|
| zahradnice, games | 177,112 | nothing | **177,247** |
| Lua 5.4.8, games | 150,824 | `sh` and `stty` 82,386 | **233,444** |
| zahradnice-headless, filters | 146,194 | nothing | not packed |
| Lua 5.4.8, filters | 150,824 | nothing | not packed |

Lua uses no ncurses: the games write escape codes themselves and call `stty` for raw keys. Since
2026-12-31 the engine does the same, without the `stty`. On that day it went from 492,536 through
278,047 (no C++ streams, no compressor of zlib, no demangler of libstdc++) to 177,247 (no ncurses).

**Lua's number is not its minimum.** Nobody worked on it as on the engine's: the shell is there only
because `os.execute` starts one, and a tiny program in its place that sets the terminal would bring Lua near
its bare 150,824. By the definition above that would be fair. So the two are equal for all we know,
and whoever puts in the next day of work is ahead.

## P, the programs

- All programs of a language in one `gzip -9`, shared libraries once. Scripts that generate them are free.
- Also the growth: P after 1, 2, 3, … tasks, averaged over orders. Common text is paid once, so
  the mean flatters nobody only when the number of tasks is the same.

## The verdict

Languages cross at N = (S₁ − S₂) / (p₂ − p₁), p being bytes per further program. If the smaller runtime
also has the shorter programs there is no crossing, and in the pilot zahradnice has both. Should Lua
come down to its bare 150,824, the crossing would be at about 26,000 / 120 ≈ 220 games.

**What needs no contest.** Lua may carry a zahradnice interpreter as a library of *c* bytes and use
zahradnice's own programs from then on. So with the best authors Lua's total is at most
S(Lua) + *c* + P(zahradnice), whatever the tasks, and zahradnice can win in the long run only if
**S(zahradnice) < S(Lua) + c**. With the numbers of the table it does; against bare Lua it would take a *c*
above some 26 kB, and the core of the engine is 21 kB of gzipped C++. One program, the interpreter in
Lua, would tell.
A contest is still needed for what theory cannot give: how much shorter the programs are, *p*.

Give p an interval, by resampling the tasks, and N the interval that follows from it.

## Tasks, authors, judges

1. Freeze the runtimes, then choose the tasks. Say what class they stand for: here local, interactive
   grid worlds, where the result does not depend on the order of independent events. Take some
   from a list nobody here wrote, and keep controls from outside the class.
2. At least two authors per language, the same budget, all the documentation of their language, no
   existing versions of the tasks. Report best and median.
3. Cards state facts, tests check them, colours included, the rest is the author's.
4. A judge who sees recordings only, with no notes of this project, decides what is a proper game. Only
   what *must* be mended goes back to the author; a wish costs bytes.
5. The programs run on a quiet machine, in the root file system of S.
