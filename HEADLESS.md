# Headless mode

Run the engine without ncurses. Drives the LLM-authoring loop ("edit
rule → bash one-shot → read text → adjust") and removes the
`pty.fork` shim previously needed to drive `--replay` from a
non-interactive context.

The engine state lives in `screen_chars[]` + `memory[]` regardless of
backend, so headless dumps reflect exactly what a curses run would
have shown.

## Quick start

```sh
# Drive a program with a script of triggers; print the final screen
./zahradnice --headless --input "BBBBBB" --seed 42 programs/games/snake/index.cfg

# Pipe stdin → triggers (no flag needed)
printf 'B%.0s' {1..100} | ./zahradnice --headless --seed 42 programs/games/snake/index.cfg

# Replay a recorded trace deterministically (no terminal needed)
./zahradnice --headless --replay foo.trace

# Take a screenshot at trace step 1174 without launching a terminal
./zahradnice --headless --replay foo.trace --replay-snapshot 1174

# Capture screen + per-rule stats; suppress the dump itself
./zahradnice --headless --input "BBB" --stats out.stats prog >/dev/null
```

## CLI

```
--headless              Skip ncurses init/render.
--input STR             Drive engine with STR (one byte per event).
                        Use `~` for SPACE (raw spaces are stripped).
--input @PATH           Read trigger string from PATH (whitespace stripped).
--input @-              Read trigger string from stdin (whitespace stripped).
                        Implicit default in --headless when stdin is not a TTY.
--max-steps N           Stop after N applied rules (matches trace `step`).
--dump-screen PATH      Write final screen on exit. Format dispatch:
                          `-`         → stdout, isatty auto (TTY=ansi, pipe=txt)
                          `-.ansi`    → stdout, force ANSI
                          `-.txt`     → stdout, force plain
                          `*.ansi`    → file, ANSI
                          everything else → file, plain text
                        Default in headless mode: `-` (stdout).
                        Suppress with `>/dev/null`. A filter dumps nothing
                        unless asked, see "Filters".
--from FILE             Start from a picture instead of the seeds; it brings its
                        own size, and its program if none is given.
--save FILE             Go on from FILE if it is there; leave a new one at the end.
--reseed-after N        Seed again after N events: the run that one resumed
                        there with the same --seed has to equal (tests/picture.py).
```

Composes with `--replay`, `--replay-snapshot`, `--mem-snapshot`,
`--trace`, `--trace-cell`, `--stats`, `--seed`, `--screen`. See
TRACING.md for those flags.

In a program that declares `#mouse`, `@R,C;` before a trigger gives it a
place: `@4,7;b` is `b` fired by the pointer at row 4, column 7 (row 0 is the
status line). Since `--input @…` names a file, pipe an input that *starts*
with a place. Elsewhere `@` is an ordinary key.

`--scan` matches by rescanning the whole screen on every step. The default
matcher keeps the applicable set and repairs it around written cells: same
candidates in the same order, one draw from the same RNG, hence the same
trace (`tests/matcher.py`). The scan is kept as the reference those tests
compare against, and `--stats` uses it, to count attempted matches.

`--param NAME=VALUE` (repeatable) overrides a `#parameter` declared by
the program — the sweep knob that does not need a regenerated file. It
applies to the program named on the command line only, not to programs it
launches. The resolved vector and the spliced include paths are recorded
in the trace header (`# param`, `# include`). See GRAMMAR.md,
"Parameters".

## Control actions and program switching

A rule that fires a `#control` action (`pause`, `clear`, `reset`, `return`,
`quit`) or a `#program` switch does here what it does under curses, and the
trace records the transitions as `program_unload` / `program_load` pairs. So a
menu is drivable end to end:

```sh
# walk down to Ants, run it for 400 ticks, come back; the menu re-opens on
# the entry it left through
./zahradnice-headless programs/index.cfg --seed 1 \
    --input "TTsseTTse$(printf 'T%.0s' {1..400})qTTTTTT"
```

`pause` has the only mapping that needs stating: interactively it blocks on the
keyboard, so timing events stop happening while keys still arrive. Headless it
means the same thing — a `#timing` trigger in the input script is skipped while
paused, a key is not — which is what lets a script unpause.

`quit`, and `return` in the program the run began with, end the run: remaining input is
not consumed, and the event count in the summary reflects that.

Sounds are the exception: `#sound` is parsed and the rule's sound character is
resolved, but nothing is played and no audio device is opened.

Until 2026-09 none of this worked. The runner applied the rule and dropped
everything but the screen write, silently — and because a headless run also
ends when no rule is applicable, a program that merely settled looked exactly
like one that quit on cue. `tests/control_actions.py` pins the difference
using programs that never run out of applicable rules.

## Defaults (Unix-symmetric)

`--headless` mode is symmetric on both ends, both gated by
`isatty(2)`:

| | TTY | pipe / redirect |
|---|---|---|
| stdin (input)  | error: no input source | implicit `--input @-` |
| stdout (dump)  | ANSI                   | plain text             |

So a one-shot becomes:

```sh
printf 'B%.0s' {1..100} | ./zahradnice --headless --seed 42 prog/x.cfg
#                       ^ stdin pipe → triggers   ^ stdout pipe → plain
```

Or, fully written out:

```sh
./zahradnice --headless --input @- --dump-screen - --seed 42 prog/x.cfg < ticks.txt
```

Suppress the implicit dump with `>/dev/null` if you only care about
the trace/stats. Override the implicit input by passing `--input STR`
or `--replay PATH`.

## Allowed combinations

```
--headless --input STR    [--max-steps N]  [--dump-screen P]   live-style drive
--headless --replay TRACE [--max-steps N]  [--dump-screen P]   deterministic replay
                          [--replay-snapshot S]                screenshot at step S
                          [--mem-snapshot S]                   memsnap_step<N>.txt
```

Rejected:
- `--headless` on a terminal without `--replay` and without `--input` (no input
  source), unless the program is a filter.
- `--input` with `--replay` (two input sources).
- `--input` without `--headless` (live mode uses keyboard).

## --input details

The string is consumed byte-by-byte; each byte is one trigger lookup
in `Grammar2D::R`. Engine treats keypress and timing triggers
uniformly, so `BBBaBBB` mixes timing ticks (`B`) and keypresses (`a`)
without special-casing. For `--input @PATH` the file content has all
whitespace (spaces, tabs, newlines) stripped after load — write
multi-line readable scripts.

For long sequences, use the shell:

```sh
# 1000 ticks via printf
./zahradnice --headless --input "$(printf 'B%.0s' {1..1000})" prog

# Or build a script file
printf 'B\n%.0s' {1..1000} > /tmp/ticks
./zahradnice --headless --input @/tmp/ticks prog
```

## Closed loop: `--stream` and `--until`

`--input` is open-loop: the whole script is fixed before the run. Two
flags make the headless runner drivable from a program that decides the
next byte from what the last one did:

```sh
# bytes are consumed as they arrive on stdin; the trace is line-buffered,
# so a driver can tail it between writes. EOF ends the run.
./zahradnice-headless prog.cfg --stream --trace run.trace --seed 1

# one byte runs a whole phase: each trigger in CHARS is re-fed while it
# applies something (a control action or program switch ends the expansion)
./zahradnice-headless prog.cfg --input 'b10110010ionc' --until iofc
```

`--until` is the "feed until no rule applies" the experiment harnesses
used to approximate with over-long budgets — and a budget that came out
short corrupted a protocol silently. A trigger that never quiesces is cut
by `--max-steps`, or by a 10⁷-application guard with an error. Both flags
are exercised by `tests/stream_input.py` (`make test-stream`).

## Filters

A program that declares `#control <c> print <text>` is a unix filter:

```sh
echo '(()()). ((). ' | ./zahradnice-headless demos/11-filter.cfg
# balanced
# no
```

- Its `#timing` clocks run by themselves, in the order of their intervals but
  without waiting. When no clock has anything left to do, stdout is flushed and
  the next key is read from stdin: a byte is a key, whitespace is skipped, `~` is
  SPACE. End of input ends the run.
- A program whose clocks never run out of work never reads. It is a generator,
  for `| head`. An immediate clock (`#timing T 0`) that never settles leaves no
  turn to the others either, since rewriting takes no time here.
- Output is written by the line, into a pipe too, so that `| head` ends the program
  as soon as it has enough (by SIGPIPE, exit status 141).
- stdout is what the rules print. The screen is dumped only if `--dump-screen`
  asks, and there is no summary on stderr.
- `--input` and `--stream` spell the ticks out as ever; rules still print.

Read the whole record before answering. A program that answers as soon as it can
leaves the rest of the record to be taken for the next one.

The learning fabric (`experiments/fabric/filter.cfg`) takes eight bits and a label,
answers before it reads the label, and keeps what it learned in a picture:

```sh
./zahradnice-headless experiments/fabric/filter.cfg --screen 36,30 --save xor.ansi < train.txt
echo '01101011 .' | ./zahradnice-headless experiments/fabric/filter.cfg --from xor.ansi
```

The packed prime sieve never reads. It prints up to a limit and quits:

```sh
./zahradnice-headless programs/math/primes/primes.cfg --param MAX=1000 | wc -l
# 168
```

It has six digits. A screen of 24x80 holds the divisors for `MAX` up to 159999,
`--screen 45,80` for all of them (some 20 minutes). What it cannot do it says on
stderr, with exit status 1: `#control F quit <why>`.

`tests/filter.py` (`make test-stream`) covers all of this.

## Status row in dumps

Engine row 0 is reserved for the status line (game writes go through
`wrap_row` which maps to rows 1..rows−1). Headless dumps overlay the
captured status into row 0 — visually 1:1 with ncurses screenshots.
The dump includes `HEADLESS: <program> ev=<N> score=<N>` (or
`REPLAY` for replay mode).

## Headless-only build (`zahradnice-headless`)

```sh
make zahradnice-headless     # 76 KB; no ncurses, no SDL
./zahradnice-headless --input "BBBB" --seed 42 prog/x.cfg
```

Validates the architectural seam: `libgrammar.a` carries no terminal
dependency. Not built by `make install`. Useful when you want a
small, dependency-free binary for CI or LLM authoring; the full
`zahradnice` binary remains the default.

## Determinism

`--seed` (or implicit time-based) seeds both `srand` and `srandom`.
Replay re-feeds the recorded trigger sequence
bit-for-bit until engine logic actually changes — divergence is
reported on stderr.

## Many seeds, and a real screen

```sh
# 200 random runs: which looks (character, colours) are on the final screens, in how many runs
tools/sweep.py snake.cfg '3 (w (0 3)*18 a 0 3)*20-60' --until 3 --seeds 200 --expect G=0
# keys in, picture out, on the curses binary (tmux; PNG needs PIL)
tools/shot.py programs/games/mines.cfg -k 'aad' -o mines.png
```

`tests/tools.py` tests both.

## See also

- `TRACING.md` — record / replay / stats for live curses mode.
- `backlog/pending/headless-mode.md` — design notes and rationale.
- `GRAMMAR.md` — the `.cfg` rule language.
