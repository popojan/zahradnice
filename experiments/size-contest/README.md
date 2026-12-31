# Program size contest, pilot

2026-12-31. Two agents, one per language, wrote the same two terminal games from `CARDS.md` under
`RULES.md`, as short as they could. The question behind it is in
`backlog/research/computational-power.md`, section 4. This pilot tests the method, not the languages.

| gzip -9, bytes | zahradnice | Lua 5.4 |
|---|---|---|
| sandpile | 158 | 294 |
| snake | 232 | 396 |
| **both in one gzip** | **320** | **560** |
| first round | 321, snake flawed | 517 |

All four pass `judge/test.py` (snake 9 games of 9 each). About 40 of Lua's bytes are a score and a key
hint it added after optional remarks of the judge; the bare games are about 520. The zahradnice engine
shows a score by itself.

Two judges saw recordings only. The second, after a revision round, accepted all four games and found the
sizes comparable, but would rather play the Lua ones: zahradnice leaks letters and half-cells of colour
while something moves.

**Interpreters are not in the table.** The smallest root file system the games run in has 492,536 bytes for
zahradnice and 233,444 for Lua, `tar.gz`, so zahradnice would catch up after some 2,200 games like these.
How that is counted, and the rules for a bigger round: `METHOD.md`.

What the method needs next time:

- Tests and a judge both. The tests passed a snake that littered the field with yellow half-cells, for
  they compared characters only; the judge saw it at once. Now they compare colours too.
- Remarks to authors marked *must* or not made at all: optional ones cost bytes.
- Judges without this project's notes. Both had them loaded; the first also saw the engine's status line.
- A quiet machine. Load made good programs fail.
- More games, and more than one author per language: an author's skill is not separated from the language.

## Files

- `judge/lang.py` starts a program of a language on `tools/term.py`, tmux and a reader of its screen. `look.py` prints one screen, `test.py` plays, `size.py` measures, `sheet.py` records a contact sheet (PIL).
  Run them from here: `python3 judge/test.py zahradnice/snake snake`.
- `mock/` correct games; `BUG=wrap|jump|nogrow|immortal` breaks them, to test the tests.
- `*/gen/` the authors' own scripts as they left them, paths included. Worth reuse: `lua/gen/opt.py`
  and `zahradnice/gen/opt.py` (search over equivalent spellings for the smallest gzip; `forms` in the
  latter gives all drawings of one rule body), `zahradnice/gen/shot.py` and `fz3.py`,
  now `tools/shot.py` (keys in, picture out) and `tools/sweep.py` (many seeds, tally of the final screens).
- `fair/make.sh` static builds and root file systems, in podman.
