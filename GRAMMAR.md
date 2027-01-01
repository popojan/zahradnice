# Language

Zahradnice programs are configuration files (`.cfg`, optionally gzip-compressed as `.cfg.gz`) interpreted as 2D grammar-driven transformations on a terminal screen. This document is a complete reference. Source of truth: `src/grammar.cpp` and `src/grammar.h`; runtime semantics in `src/zahradnice.cpp`.

Companion documents: `GRAMMAR-pitfalls.md` (engine quirks that bite in practice), `HEADLESS.md` (driving the engine without a terminal), `TRACING.md` (instrumentation).

## Main loop

1. **Load a program**, recursively processing `#include` directives as text substitution. The assembled text is parsed line by line.
2. **Acquire a trigger**: either a user keypress, or a timing event (when a `#timing` interval has elapsed since last firing), or `0` (no event) when nothing is pending.
3. **Find applicable rules** whose trigger key matches and whose LHS context matches the screen state at some position.
4. **Sample one rule** (cumulative-weight random selection): exactly one per event.
5. **Apply** it: write replacement cells, update score, queue sounds, fire engine actions, or trigger program switches.
6. **Repeat** from step 2.

Screen row 0 is reserved for the status line. Rule rows are 1..N-1.

Key case matters everywhere: triggers, non-terminals, and context characters are compared literally.

## Lexical structure

Each line of the assembled text is classified by its first character:

| First char | Meaning |
|---|---|
| `# ` (with space) | Comment — ignored. |
| `#!` (no space) | Status line template; **must be the very first line** of the program (after include resolution). |
| `#<keyword> ...` | Configuration directive (see below). |
| `^` | Initial symbol. |
| `=` | Rule header. |
| anything else | Body line, attached to the most recently seen rule header(s). |

> **Body-line escape**: a body line whose first character is `#`, `^`, or `=` is silently classified as comment / initial symbol / new rule header — its content is *not* added to the rule body. To author body cells whose leftmost column would land on `#`/`^`/`=`, indent the entire body uniformly by one space column (which preserves all anchor-relative offsets, since both `@` markers shift together). This is a load-time concern only; the engine itself never sees the dropped content.

> **Conversely**, any non-`=` line that *follows* a rule header is swallowed into that rule's body — including `^` seed lines and `#`-less text. Put every `^` initial symbol and every directive **before the first rule header**.

A line that begins with `#<keyword>` where the keyword is unknown is silently ignored. To comment out a keyword, prefix with a space (`# #timing B 500`) or `# `.

> **A comment is a whole line.** There is no trailing-comment syntax: `#`
> means "comment" only in column 0, and a directive's argument runs to the end
> of its line, whitespace included. `#parameter TICK 8   # ms per step` sets
> `TICK` to `8   # ms per step`, and `#include core.cfg  # shared` looks for a
> file whose name ends in `# shared`. Some of that survives by luck — the
> integer parsers stop at the first non-digit, so a poisoned `#parameter` used
> as a weight still works — and some does not: `#color B 2,BOLD  # laden`
> compares the attribute as `BOLD  # laden`, keeps the colour and silently
> drops the bold. Put commentary on its own line above.
>
> Positional lines (`^` seeds, `=` rule headers) read a fixed number of
> characters and ignore the rest, so trailing text there is harmless — but a
> rule header's score/weight tail *is* read, from column 10 on. Keeping the
> one rule (comments are whole lines) is simpler than remembering which lines
> forgive you.

### Encoding

Files are decoded as UTF-8 to wide characters. Non-ASCII characters are valid in rule bodies, replacements, and as non-terminals; ASCII characters that have special syntactic meaning (`=`, `^`, `#`, `@`, `&`, `!`, `%`, `*`, `$`, `~`, `?`) cannot be used naively as terminals if they would conflict with the role they play in the local context — see the per-position rules below.

### Includes

`#include <path>` substitutes the contents of another file at that point in the assembled text. Resolution rules:

- `<path>` is resolved relative to the directory of the **current including file** (not the top-level program). An absolute path does not resolve.
- The same path-completion logic as program loading applies: if `<path>` doesn't exist, try `<path>.gz`, or if `<path>` lacks a `.cfg`/`.cfg.gz` extension, try `<path>/index.cfg` and `<path>/index.cfg.gz`.
- A path that resolves to nothing is a **load error** naming the including file and line. (Circular includes are still skipped silently — each path is spliced at most once per top-level load.)
- Includes may be nested.
- `<path>` may contain `{NAME}` parameter references — see below.

Because includes are textual substitution, the order of declarations in the **assembled** text matters. Convention: include files containing only `#`-declarations early.

### Parameters

`#parameter <NAME> <value>` declares a named scalar with a default. `{NAME}` elsewhere in the file is replaced by its value while the program is assembled. `NAME` is `[A-Za-z_][A-Za-z0-9_]*`.

```
#parameter DRIVE 1500
#parameter G 0.0002
#timing d {DRIVE}
==⠁T120   0 {G}
@@@
```

Override from the command line (both `zahradnice` and `zahradnice-headless`), repeatable:

```
./zahradnice-headless manna.cfg --param DRIVE=40 --param G=0.006
```

`--param` applies to the program **named on the command line** and to no other: a menu's entries are commonly wrappers differing only by the value they set (below), and a process-wide override would silently flatten all of them to the same thing. To parameterize a child, run the child.

Precedence: `--param` beats every declaration, and among declarations the **first** one wins — unlike every other directive, because a `#parameter` is a *default*, not a setting: "set unless already set". A `{NAME}` that was never declared is a **load error** naming the file and line — a value that silently fails to apply is the worst outcome for a sweep.

First-wins is what lets a short wrapper stand in for a whole variant, so one program template can serve several menu entries:

```
#! Forest fire (calm)  pop={score} steps={steps}
# this file decides ...
#parameter SPROUT 10
# ... and the included file's #parameter is the default
#include forest-core.cfg
```

(Both comments have to sit on their own lines: as a trailing comment the
first would make `SPROUT` the string `10      # this file decides ...`, and
the second would send the include looking for a file whose name ends in
`# ... and the included file's #parameter is the default`.)

The wrapper is a normal program: it has its own `#!` caption, runs standalone, and a menu reaches it with the ordinary `#program <char> calm.cfg`. With last-wins the included default would clobber its caller, and no value could be set before an `#include` line that depends on it.

**Where substitution happens** — only three places:

- a directive's arguments (`#timing`, `#include`, …);
- a starting symbol, `^{NAME}ur`;
- a rule header's score/weight tail, i.e. from column 10 on.

**Where it deliberately does not** — rule bodies, the single-character header fields (LHS, trigger, replacement, colours, context), the `#!` status template (whose `{steps}`/`{score}` share the syntax), and plain comments. Body geometry is positional: a variable-width value would shift columns. Braces in those places are left verbatim.

Substitution runs *during* include assembly, so an `#include` path may itself be parameterized:

```
#parameter READOUT consumptive
#include readout-{READOUT}.cfg
```

which is how one skeleton program can swap whole rule blocks. Because the include path may depend on a parameter, **a parameter must be declared before the line that uses it** — the same law `#sound`, `#program`, `#control` and `#color` already obey.

The `#parameter` line stays in the assembled text, so rule line numbers (the `src_line` a trace reports) are unaffected by substitution itself. A trace records the resolved values and the exact files that were spliced (`# param NAME=VALUE`, `# include PATH`), so a run stays reconstructible from its artifact.

## Configuration directives

All directives use the form `#<keyword> <args>` (no space between `#` and keyword). A directive must precede any code that depends on it — `#sound`, `#program`, `#control` and `#color` are resolved while rule headers are being parsed, so a rule referring to a character declared *later* in the file silently gets the wrong meaning (typically: registered as a sound that does not exist, i.e. a no-op).

### Status line template

`#!<template>` — defines the status line template. **Must be the very first line of the file** (after include resolution): a blank line or a comment before it is enough to disable it silently. Variables substituted at render time:

| Variable | Meaning |
|---|---|
| `{score}` | Cumulative score (preserved across program switches). |
| `{steps}` | Applied rules, cumulative across program switches. Same number as the trace's `step` column. |
| `{moves}` | Steps triggered by user input only (excludes timing events and ineffective keypresses). |
| `{help}` | Current program's `#help` text. |

If no program has declared a template, the default is:

```
Score: {score} Steps: {steps} {help}
```

**Inheritance.** The active template is a single global, not a stack: whenever a program with a non-empty `#!` is loaded it becomes the template for every subsequently loaded program that does not declare its own — including programs returned to via the call stack. `#help` is the opposite: it is re-read on every program load, so it is always local to the running program (and becomes empty if the program declares none).

The practical split: put inheritable branding in `#!` (`#! Sokoban: {score} | {help}` keeps "Sokoban:" across all subroutines), put contextual text in `#help`. Prefer `{help}` in the template over literal help text so subroutines can override it.

Template content is rendered left-aligned. The most recently applied rule's header text is always rendered right-aligned on the same line, truncating the template if necessary.

### Help text

`#help <text>` — local-only help text (not inherited across program switches). Substituted into `{help}` in the active template.

### Timing

`#timing <char> <interval-ms>` — declares `<char>` as a timing trigger that fires every `<interval-ms>` milliseconds when no user input is pending. Multiple timings are allowed. It may be a fraction. `<interval-ms>` of `0` means "fire whenever no other event is pending" (immediate timing).

At most one timing fires per main-loop iteration. Overdue interval-based timings are checked first; only if none is overdue does an immediate timing fire. Among overdue interval timings the one due earliest fires (the longer interval on a tie), so a fast clock cannot starve a slow one. Ticks missed while the engine was busy are caught up over the last 50 ms; older ones are dropped, so a pause releases no burst. Among several *immediate* timings the order is unspecified.

`0` means as fast as the engine goes, which depends on the machine, the screen and the engine version. If an immediate timing never runs out of work *and* the program cares how much of it happens per tick of another clock, give it an interval instead (`1` is up to 1000 rules a second, `0.05` up to 20000). An immediate timing that settles between ticks — the usual case — needs nothing.

An immediate timing stops firing once it has applied nothing: whether a rule matches depends only on the screen, so the same trigger against the same screen would fail again. The engine sleeps instead — until a keypress or the next interval timing, either of which can change the screen and re-arms the immediate trigger. A program of nothing but `#timing T 0` that runs out of applicable rules therefore costs no CPU, and resumes the moment a key arrives. Nothing observable changes for a program that always has work.

### Frames

Steps and drawing are separate. A change waits up to 16 ms before it reaches the terminal, and is drawn at once if the engine is about to go idle for longer than that. There is no "swap" rule and nothing to declare: a burst of immediate (`0`) steps that settles within a frame is seen only settled, while one that runs longer is shown as it goes, about 60 times a second.

### Mouse

`#mouse <event> <char>` — makes a mouse event fire `<char>` as a trigger *at the pointer*. Events: `left`, `middle`, `right` (presses), `drag` and `rightdrag` (moving with that button held), `wheelup`, `wheeldown`.

A key asks for one matching rule anywhere; a mouse event asks for one matching rule **here**: the same rules, weights and single random draw, but only anchors inside the `#grid` tile under the pointer take part. If none matches, nothing happens. The mouse writes nothing itself, so the shape of a brush is the shape of a rule body:

```
#mouse left b
#mouse drag b
^
^.**
==.bA20
 .   A
.@.@A@A
 .   A
```

- An anchor must have been painted by the program; the never-written background holds none, hence the `^.**` fill.
- `#mouse <event> <char> <width> <height>` aims with a tile of that size instead of the `#grid` one, for a program whose world must wrap in larger tiles than it wants to point at.
- `drag` fires once per tile entered. Cells the pointer skipped on a quick drag are filled in along a straight line.
- `<char>` stays an ordinary trigger: typing it fires the rule anywhere. Pick a character nobody types if that matters.
- A stroke goes on when the program changes in the middle of it, if the new one wires the mouse the same way.
- Mouse events always apply one rule, count as `{moves}`, and work while paused, like keys.
- While such a program runs, most terminals select text only with Shift held.

### Sounds

`#sound <char> <words>` — registers `<char>` as a sound, told in words. Reference `<char>` in rule header field `S` (sound) to play it when the rule fires.

```
#sound K sine 2240 12
#sound B noise 900 290 80
#sound C sine 523 150, sine 659 150, sine 784 400
#sound U saw 300>900 400 20 flat + sine 150 400
```

A tone is `<wave> <Hz> <ms> [<loudness>] [flat]`:

- The wave is `sine`, `square`, `saw` or `noise`. For noise, Hz says where it ends: low is a rumble, high a hiss.
- `300>900` glides from one pitch to the other.
- Loudness is in percent, 30 unless said otherwise.
- A tone fades away like something struck; with `flat` it stays as loud as it began.

Tones joined by `+` sound together, those after `,` follow when all before have ended. `rest <ms>` is silence.

`#sound <char> <path>` loads a WAV file instead, from a path relative to the program file's directory (or else to the current one). No program of ours does.

### Programs

`#program <char> <path>` — maps `<char>` to another program file. When a rule with `<char>` in header field `S` fires, `<path>` is loaded and goes on with the screen as it is. Path resolution is the same as for `#include`. If a character is mapped twice, the later line holds.

### Engine actions

`#control <char> <action>` — registers `<char>` as an engine action. When a rule with `<char>` in header field `S` fires, the action runs. Recognised actions:

| Action | Behaviour |
|---|---|
| `pause` | Toggle pause/unpause. |
| `clear` | Clear screen and re-apply the program's starting symbols. |
| `return [<path>]` | Go to `<path>`, the program this one belongs under. Quits if this is the program the run began with. Without a path, goes to that program. |
| `reset` | Go to the program the run began with. |
| `quit [<why>]` | Quit the application. With `<why>`, as a failure: it goes to stderr and the exit status is 1. |
| `save <path>` | Save the screen. To a `.cfg`, as plain characters, without what is transient: a program. To an `.ansi`, as a [picture](#saving): a world put aside. Always into `changes/` or `user/`, see [Changing programs](#changing-programs). |
| `load <path>` | The other way: shows the characters of a `.cfg` and plants the starting symbols over them, or brings a world back from its `.ansi`, under its own program. |
| `print <text>` | Write `<text>` to stdout, `\n` being a new line. Headless only; under curses it does nothing. |

Any other action word is accepted by the parser and then silently ignored at runtime.

A `#control` declaration on its own does nothing: engine actions are fired *by rules*, so the key must also be a rule trigger, and that rule needs an anchor that exists in every state the key must work from (scenery is the usual choice). For clearing at program **load** time use a bare `^` starting symbol; `#control <c> clear` is the runtime equivalent.

`print` is to text what the score is to numbers: what each applied rule contributes, in the order of the derivation. A program that declares it runs headless as a filter, see `HEADLESS.md`, "Filters". A rule has one `S`, so it prints or plays a sound, not both.

### Colour aliases

`#color <char> <color-spec>` — defines `<char>` as a colour alias usable in header fields `4` (foreground) and `5` (background). `<color-spec>` is `<digit>` or `<digit>,<attr>` where:

- `<digit>` is a colour code (see Colours below).
- `<attr>` is `BOLD` or `DIM` (curses attributes).

Example: `#color M 1,BOLD` makes `M` bold red.

When header field `4` or `5` contains a character that is not a digit, the engine looks it up in the colour-alias dictionary. Unknown aliases fall back to the default colour for that field. An alias may also override a digit, since the dictionary is consulted first.

### The window

`#follow <char>` — the screen is a window on a world that may be larger, and goes along with this character: by no more than keeps it visible, wherever it is written. For larger steps, let the character make them.

`#world <width> <height>` — the size of the world, in tiles of `#grid`, so that it always wraps in whole ones; without `#grid` a tile is a cell. The status line is not counted. A program that does not say has a world as large as the screen, which is the terminal or `--screen R,C`.

```
#world 300 60
#follow H
```

The size is fixed while the program runs, and a switch to a program with a world of another size begins on an empty one. A [picture](#saving) brings its own size. `load` refuses a text that the world has no room for.

### Transient characters

`#transient <chars>` — lists characters whose writes do **not** update the saved character in local memory (only the saved background is updated). Every character not listed is "sticky": writing it stores it in memory, so a later `$` restores it.

This is what moving sprites need. A non-terminal walking across scenery must be declared transient, or the trail it leaves behind is itself — see [Local memory](#local-memory) and the sprite pattern below.

### Grid

`#grid <width> <height>` — declares grid alignment for toroidal wrapping. Default is `1 1` (no alignment). Affects:

- The effective screen area used for wrapping: `(col / width) * width` columns by `((row - 1) / height) * height` rows.
- Initial-symbol placement when the position char is one of the uppercase variants `L`/`C`/`R`/`X` (grid-aligned).

## Initial symbols

`^<char><v-pos><h-pos>[?]` — places `<char>` on the screen at program start. With both positions given, it may be a whole word, `^<word><v-pos><h-pos>[?]`: from the left edge or a random column it runs rightwards, at the right edge it ends there, and it is centred in the centre.

- `<char>` defaults to `s` if absent.
- `<v-pos>`: vertical position. Default `c` (centre).
- `<h-pos>`: horizontal position. Default `c` (centre).
- `?`: optional flag — this symbol is the *caller's* to choose. See [Caller-supplied starting symbols](#caller-supplied-starting-symbols).

A word may hold a [parameter](#parameters), which is how a number given on the command line becomes matter. Later symbols overwrite earlier ones, so a word over zeros is a padded number:

```
#parameter MAX 99999
^00000ur
^{MAX}ur
```

A bare `^` (single character, no payload) is a special **clear marker**: it requests that the screen be cleared before placing the rest of the starting symbols. Place it as the first `^` line:

```
# Clear the screen first, then place S at centre
^
^Scc
```

Starting symbols write the screen but **not** local memory — a `$` restore over a cell that was only ever painted by a `^` seed yields a blank, not the seeded character.

### Caller-supplied starting symbols

A trailing `?` marks a starting symbol as supplied by the program we come back from:

```
# plant `5` at centre — unless a returning child says otherwise
^5cc?
```

When a `return` or `reset` leads here, the engine plants the `#program` character under which this program launches the one just left. If there is none, but just one entry leads to the same folder, it is that one: from any level of a collection the menu opens on the collection. On every other load — first entry, `clear`, or nothing found — `<char>` is planted as usual, so it reads as the default.

Nothing is remembered for this. The two programs are enough to tell the key, at any depth.

This is what lets a menu re-open on the entry you left through. The menu declares the slot, and one rule per entry decodes the key into a cursor position:

```
#program 6 06-umeo.cfg
# the caller's key lands here; `1` on first entry
^1cc?

# key `6` → the frame anchor Z, and the cursor in Umeo's row
==6TZ
              ~@~
              @
              @
x
```

Two things are worth pinning down when writing such a rule:

- **The plant happens after `start()`**, so a bare `^` clear in the same program does not wipe it.
- **Pin the key as standing alone** (the `~` either side above) if the program paints its own key characters anywhere — a menu whose frame reads `Fischer 1965` will otherwise fire the `1` rule again on the `1` it just painted, and re-draw itself from there.

A program may flag more than one starting symbol; each flagged one receives the key.

### Position characters

Vertical:

| Char | Position |
|---|---|
| `u` | Top row (row 1). |
| `l` | Bottom row (row N-1). |
| `c` | Approximate middle. |
| `L` | Bottom row aligned to grid height. |
| `C` | Approximate middle aligned to grid height. |
| `X` | Random row aligned to grid height. |
| `*` | **All** rows (fill marker, see below). |
| (anything else) | Random row. |

Horizontal:

| Char | Position |
|---|---|
| `l` | Left edge (column 0). |
| `r` | Right edge of what rules can reach, see [Wrapping](#wrapping). |
| `c` | Approximate centre. |
| `R` | Right edge aligned to grid width. |
| `C` | Approximate centre aligned to grid width. |
| `X` | Random column aligned to grid width. |
| `*` | **All** columns (fill marker, see below). |
| (anything else) | Random column. |

Uppercase variants (`L`/`C`/`R`/`X`) require `#grid` to give meaningful results other than the defaults; with the default `#grid 1 1` they behave the same as their lowercase counterparts. They exist to support full-block (double-width) grammars where columns must be even-aligned.

### Fill marker `*`

A `*` in a position fills that whole axis: `^g**` floods the entire
field with `g`, `^gc*` writes a full row of `g` at the centre row,
`^g*l` a full column at the left edge. This is the dual of the bare
`^` clear marker (clear/fill duality) and replaces the common
"materialize the background with a one-shot spread cascade" idiom —
needed because rules cannot anchor on empty cells, erased ones included, so a background
symbol is the way to make emptiness matchable.

## Rules

A rule consists of one or more **headers** (lines starting with `=`) followed by a multi-line **body**. All headers immediately preceding a body share that body — equivalent to writing one rule per header with a copied body.

A rule is **applicable** at a screen position when:

1. Its trigger character matches the current trigger.
2. The screen character at the rule's anchor position equals the LHS non-terminal.
3. Every non-space cell of the rule body's LHS region matches the corresponding screen cell (per the matching rules below).

When multiple rules are applicable across all positions and rules, one is selected by cumulative-weight random sampling, then applied.

### Header

A header is a single line of the form:

```
=S1234567 <score> <weight>
```

The labels `=`, `S`, `1`–`7` correspond directly to the character positions in the header string. The reference table below uses the same labels in its **Pos** column. Trailing fields may be omitted by leaving the header shorter; missing fields take their defaults.

| Pos | Field | Default |
|---|---|---|
| `=` | Header marker — always `=`, identifies the line as a rule header. | required |
| `S` | Sound / program / engine-action character. One of: `=` for silent; a `#sound` char to play that sound; a `#program` char to switch programs; a `#control` char to fire that engine action. (Resolution order: `#program` → `#control` → otherwise registered as a sound.) | `=` (silent) |
| `1` | LHS non-terminal — the character that this rule rewrites. Becomes a member of the non-terminal set V. | `s` |
| `2` | Trigger key. `~` is normalised to space (the SPACE key). `?` matches any trigger (wildcard). With `?` in field 3 as well, it matches any key that is a character, and writes that character. | `?` (wildcard) |
| `3` | RHS non-terminal replacement — the character written at the third `@` in the body (the LHS-anchor `@` is not written). The default is space, which is a **no-op write** (preserves whatever's at the LHS-anchor cell): if you want to *erase* the LHS-anchor cell to empty, use `~` here, not space. See "Body characters" for the space-vs-`~` distinction. | space (no-op) |
| `4` | Foreground colour. A digit `0`–`7` or a `#color` alias. | `7` (white) |
| `5` | Background colour. A digit `0`–`7`, `8` for transparent, or a `#color` alias. | `8` (transparent) |
| `6` | Extra context match — the character that `&` cells in the body's LHS region must equal, and that `!` and `%` cells are tested against. | (none) |
| `7` | Extra context replacement — character written at `&` cells in the body's RHS region. | space (no-op) |
| (space) | Separator between the field block and score/weight. | — |
| `<score> <weight>` | Whitespace-separated: an integer score and a weight. The weight may be a decimal (e.g. `0.01`) so rare events need not inflate every other weight; scores are always integers. A weight of 0 or less switches the rule off, which is how a `#parameter` turns a mechanism off. | `0` `1` |

The score/weight tail is read from a **fixed offset**: character 10 of the header line, i.e. immediately after the full nine-character field block `=S1234567` plus one separator space. A header that omits trailing fields and then appends a tail (`==ATB 5 2`) misparses silently — pad the field block out to full width first.

#### Special tokens

In field `2` (trigger):
- `~` → SPACE key.
- `?` → wildcard; rule fires regardless of trigger character.
- Any other character is a literal trigger key.

In fields `4` (foreground) and `5` (background):
- `0`–`7` are direct colour codes.
- `8` (background only) is transparent — the actual background at apply time is read from the cell's saved memory (see [Local memory](#local-memory)).
- Any other character is looked up in the colour-alias dictionary (`#color`).
- An unknown alias falls back to the field's default.

In field `6` (context match):
- `~` → matches an empty (space) cell. This is the token for "must be blank"; conversely `!` with field `6` set to `~` means "must be non-blank".
- `?`, a literal space, or an omitted field → **no context character is defined**. It does *not* mean "any character": a `&` cell can then never match, so the rule never fires. `!` cells, by contrast, match everything (nothing is equal to "no character"), and `%` cells match only field `7`. A space reads as "nothing" here for the same reason it does in a body cell, and because that is what a header padded out to reach the score/weight offset means by it.
- `*` → the LHS non-terminal (substituted at parse time, as in field `7` and in body cells). `&` then means "this neighbour is another one of me", `!` means "this neighbour is anything but me".
- Otherwise: a literal character.

In field `7` (context replacement):
- `*` → the LHS non-terminal (substituted at parse time).
- `~` → writes a space.
- An omitted field (or a literal space) → no-op: `&` cells in the RHS region write nothing.
- Otherwise: a literal character.

There is only one context pair per rule, shared by every `&`, `!` and `%` cell in the body. A rule needing two different context characters must be split into two rules.

An unset field `6` makes a `&` cell — and a `%` cell whose field `7` is also unset — impossible to match, so the rule silently never fires. `./zahradnice-check lint CFG...` reports those, and warns about a `!` cell with no field `6` (which matches every cell, i.e. does nothing). `make test` runs it over the whole shipped corpus.

### Body

The body is one or more lines of text following a header (or a stack of headers). It contains exactly **three `@` markers**:

1. **First `@`** — the anchor: the rule's LHS non-terminal position. The body cell here must equal the LHS character (field `1`) for the rule to apply.
2. **Second `@`** — the boundary marker: separates the LHS region (matched against the screen) from the RHS region (written to the screen). This cell is never matched and never written.
3. **Third `@`** — the RHS anchor: the position where the LHS non-terminal's replacement (field `3`) is written.

The body is parsed cell-by-cell. Each non-newline character occupies one cell; newlines advance to the next row. Body cells are resolved relative to the non-terminal's screen position, but the LHS and RHS regions use **different body-coordinate origins**:

- **LHS region** (dry-run, matched against screen): a cell at body position `(br, bc)` is checked at screen offset `(br − ro, bc − co)` from the non-terminal, where `(ro, co)` is `@1`'s position in the body.
- **RHS region** (apply, written to screen): a cell at body position `(br, bc)` is written at screen offset `(br − rq, bc − cq)` from the non-terminal, where `(rq, cq)` is `@3`'s position in the body.

For horizontal rules all three `@` markers are on the same body row (`ro = rq`), so row offsets are identical across the two regions. Column offsets differ by `cq − co` (the gap between `@1` and `@3`). A LHS cell at body column `co + Δ` and an RHS cell at body column `cq + Δ` both resolve to screen column offset `+Δ` — they reference the **same screen column** despite occupying different body columns. This is the standard idiom for writing to the same neighbour that was checked in dry-run.

The boundary direction is inferred from the layout: if the third `@` is to the right of the first `@`, the body is **horizontal** (LHS is to the left of the boundary, RHS to the right); otherwise **vertical** (LHS above, RHS below). Mixed layouts are not supported.

`./zahradnice-check explain CFG --line N` prints a rule's resolved geometry — which cells it reads and writes, at which offsets — and settles layout questions faster than counting columns by hand.

#### Body characters

| Char | Role in LHS region (matching) | Role in RHS region (writing) |
|---|---|---|
| (space) | No-op — neither matches nor writes. | No-op. |
| `~` | Matches a screen cell containing space. | Writes a space. |
| `@` | First/second/third occurrence have positional roles (see above); other `@`s are illegal. | — |
| `&` | Matches against field `6` (never matches if field `6` is unset). | Writes field `7` (with `*` meaning LHS non-terminal). |
| `*` | At parse time, replaced by the LHS non-terminal. | Same. |
| `!` | Matches any cell whose contents are **not** equal to field `6`. | Written literally (likely unintended; avoid in RHS). |
| `%` | Matches any cell whose contents are **either** field `6` **or** field `7`. | Written literally (likely unintended; avoid in RHS). |
| `$` | Treated as a literal `$` for matching. | Restores the cell from local memory (the `G` struct previously saved at this position). |
| any other | Literal match against the screen cell. | Literal write to the screen, with the rule's foreground/background. |

**Spaces are always no-ops.** A literal space in the body neither matches nor writes anything. To match a space cell, use `~`. To write a space, use `~` (which is rewritten to space at apply time).

The boundary `@` cell is special: it is never matched in dry-run and never written in apply.

### Examples

Minimal silent rule:

```
# On any trigger, replace A with B.
==A?B
@@@
```

Context-aware rule:

```
# When the user presses 'e' and A is surrounded by 'x', replace A with B
# and replace each 'x' with 'o', play sound C, foreground red, background yellow.
=CAeB13
   x   o
  x@x@o@o
   x   o
```

Multi-header shortcut combining two complementary rules:

```
=CAeB13xo
==BeA34ox
   &   &
  &@&@&@&
   &   &
```

## Rule application semantics

### Selection

For trigger key `K`:

1. The set of non-terminals reachable by any rule with key `K` or `?` is computed.
2. The current screen positions of any of those non-terminals are gathered.
3. For each (position, rule) pair where the rule's key is `K` or `?` and the rule's LHS non-terminal equals the screen char at the position, the body's LHS region is dry-run matched against the screen.
4. The set of (position, rule) pairs that pass the dry-run is the **applicable set**.

If the applicable set is empty, the step is a no-op.

Otherwise, one applicable pair is sampled with probability proportional to `rule.weight`. The selected rule is applied: the body's RHS region is written to the screen, score is incremented by `rule.reward`, the rule's sound (if any) is queued, and the rule's program-switch / engine-action effect (if any) is fired.

Weights are relative *within one step's applicable set*. A tiny weight does not make an event rare when it is the only rule that matches — it will fire every step until something else becomes applicable.

### Wrapping

All coordinate writes and reads are wrapped toroidally over the effective screen area:

- Rows wrap modulo `effective_max_row = ((row - 1) / grid_height) * grid_height`, mapping into `[1, effective_max_row]` (row 0 is reserved for status).
- Columns wrap modulo `effective_max_col = (col / grid_width) * grid_width`, mapping into `[0, effective_max_col - 1]`.

Cells beyond the effective area are not accessible; rules that anchor to wrapped positions implicitly operate on the wrapped cell. There is no off-screen: a walker that leaves an edge reappears on the opposite one, so no edge-handling rules are needed — and none can detect an edge either.

## Colours

Eight base colour codes (foreground 0–7; background 0–8 with 8 = transparent):

| Code | Colour |
|---|---|
| 0 | Black |
| 1 | Red |
| 2 | Green |
| 3 | Yellow |
| 4 | Blue |
| 5 | Magenta |
| 6 | Cyan |
| 7 | White |
| 8 | Transparent (background only) |

**Transparent background.** When a rule writes a cell with background `8`, the actual background written is the one previously saved in local memory at that position (see below). This allows sprites to preserve the underlying scenery's background.

## Local memory

The engine maintains, for every screen cell, a saved `G` struct holding `(char, fore, back, fore_attrs, back_attrs)`. Initial values are `(' ', 7, 0, 0, 0)`.

Memory is updated as a side effect of writing cells:

- By default **every** rule write stores the full `G` struct (the just-written char and colours) as the new memory value at that cell — non-terminals included. Memory is "sticky".
- For a character listed in `#transient <chars>`, only the **background** of the memory `G` is updated; the character and the rest of the saved struct are preserved. This is the overlay semantic that lets a sprite move through scenery without destroying it.
- Starting symbols (`^` lines) bypass memory entirely: they paint the screen only.

Memory is read as a side effect of:

- A rule body cell containing `$` in the RHS region — restores the cell to the saved `G`. This is the standard "restore the scenery" pattern when a sprite leaves a cell.
- A rule writing a cell whose background field is `8` (transparent) — the saved background is used.

The direct consequence: a moving non-terminal that is *not* declared transient overwrites memory as it goes, so restoring behind it reproduces the sprite instead of the scenery, painting a solid trail. Declare the sprite's characters `#transient`.

## Program switching

A `#program <char> <path>` directive maps a character to a program. A rule whose field `S` is that character loads the target program. The derivation state (screen contents) carries across the switch — programs are compositional, which also means a launched program inherits the screen unless it clears (bare `^`) or floods (`^g**`) it.

**There is no call stack.** The state is the screen and the name of the running program; nobody remembers who launched whom. A program says itself where it belongs:

```
#control Q return ../index.cfg
```

`return` goes there, and the program that is gone to can tell where from by a [caller-supplied starting symbol](#caller-supplied-starting-symbols). In the program named on the command line `return` quits instead, so a game run by itself ends where it began. `reset` goes to that program from anywhere.

A program that serves several others need not know them. Each has a wrapper of its own, which names the way on:

```
# lock-in-forest.cfg
#include lock.cfg
#program N forest.cfg
```

The wrapper's file name is the return address. If the served program does not clear the screen, a glyph left on it will do as well, with one rule for each.

ESC is always available as an emergency exit, regardless of declarations.

## Saving

The state of a program is what is on the screen, so a coloured screenshot under one line saying of which program is all it takes to go on:

- `--save FILE` goes on from `FILE` if it is there, and leaves a new one at the end, also when the terminal is closed. The one before stays as `FILE~`.
- `--from FILE` only starts from it. The `.ansi` of F12 will do as well.

The program given on the command line stays the one that `return` quits and `reset` goes to; without any it is the one in the picture. The picture has a size of its own: a larger terminal shows it in the middle, a smaller one refuses it. Parameters given by `--param` are not in it, and neither is the luck of the draw.

What a sprite covers, the `$` of local memory, is struck over as on a typewriter: the covered character, `\b`, the sprite. `cat` shows the picture as it was.

A picture does not know whether its program has changed since. One from an older version is taken for what it says in the new one.

## Changing programs

**F4** puts the world aside and shows the source of its program to `programs/edit.cfg`, which is a program like any other, and can be changed by itself. There, a key overwrites; **F5** saves the source and goes on with the same world under the new rules, in which nothing is planted or drawn again; **F6** saves it and starts the program from the beginning; **F10** goes on without saving; **F8** shows the source as last saved. A source that cannot be read leads back to the editor.

- What is changed is saved under `changes/`, at the same path, and read in place of the original, by `#include` as well. Deleting `changes/` brings the originals back. Programs of your own belong into `user/`; one that is not there yet opens as an empty page, where **F2** puts a start. `programs/mine.cfg`, *My programs* in the menu, has room for nine.
- Only the interactive front end reads `changes/`; headless runs and tests see the originals, and ignore `save` and `load`.
- `{caller}` is the program that was left for this one, as a path from here. It needs a default: `#parameter caller edit.cfg`.
- The source is shown whole, in the `#world` of the editor, and the window [follows](#the-window) the cursor. Should 2000 lines not do, change the editor.
- Typing overwrites and nothing is pushed aside. A new rule is as good at the end as in the middle; directives have to come before they are used.

A text on the screen names symbols and is not them. So characters that `load` shows or a `?` rule writes are *terminals*: no rule of the running program reads or rewrites them, even if it has a symbol that looks the same. Inside they are a second copy of the alphabet, 0x100000 further on.

## Default keys

The engine itself reserves only:

- **ESC** — emergency exit (always).
- **F4** — [change this program](#changing-programs).
- **F12** — capture two screenshots of the current screen (plain text and ANSI-coloured) named `screenshot_<timestamp>.txt` / `.ansi` in the current working directory. The coloured one can be [gone on from](#saving). A copy of it is `user/world.ansi`, the last one only: *Continue* in the menu brings it back.

All other keys, including space, `q`, `x`, `B`, `M`, `T`, must be wired through `#control` (for engine actions) or appear as a rule trigger (for program-defined behaviour). Programs start **unpaused**; SPACE pauses only if a rule wires `#control <c> pause`.

## Worked patterns

The bodies below are complete and were run against the engine; each can be pasted into a `.cfg` as-is.

### Sprite shifting with scenery preserved

A sprite `S` moves one cell right on `d`, restoring whatever scenery (`.`) it covered.

```
#transient S
==Sd$77.*
@&@@&
```

Reading the header: rewrite `S` on `d`; field `3` is `$`, so the cell the sprite vacates is restored from memory; fields `4`/`5` are white-on-white; field `6` is `.`, so the `&` cell to the right must be scenery; field `7` is `*`, which resolves to the LHS non-terminal `S`, so that neighbour becomes the sprite.

The body places `@1` and its `&` neighbour in the LHS region, and `@3` with its `&` neighbour in the RHS region; because both `&` cells sit at offset +1 from their own anchor, they address the same screen cell — the one being checked and then written.

`#transient S` is what makes the trail scenery rather than a line of `S`. Without it, memory records the sprite at each cell it passes and `$` faithfully restores it.

### Conditional move via `!`

A block `B` falls one row per tick, but only while the cell below is not a wall `W`:

```
#timing T 0
==BT~77W
@
!
@
@
B
```

Field `6` is `W` and the LHS cell below the anchor is `!`, which matches anything *other than* `W`. Field `3` is `~`, erasing the vacated cell; the literal `B` in the RHS region writes the block one row down. The body is vertical (the third `@` is below the first), so rows 0–1 are the LHS region, row 2 is the boundary, and rows 3–4 are the RHS region.

### Either-of via `%`

`%` matches a cell holding either field `6` or field `7`, which is how a rule accepts two alternatives without being split in two:

```
==ATB77xy
@%@@%
```

Here the neighbour may be `x` or `y`. Note that `%` and `!` are LHS-only: in the RHS region they are written to the screen literally.

## Not implemented

The following appeared in earlier documentation but are not implemented in current code:

- `$` as a context-match token (field `6`) — only `$` as a body **replacement** char is meaningful (memory restore).
- `#` as an "out-of-screen" context-match token — the toroidal wrapping leaves no cell out of screen, and the matching code does not specially recognise `#`.
- `?` in field `6` as a wildcard that makes `&` match anything — it disables the context character, and `&` cells then never match.
- `restart` engine action — `#control` accepts the keyword but the runtime has no handler; only `pause`, `clear`, `reset`, `return`, `quit` fire. Use `clear` or program switching for restart-like behaviours.
- `#control <old-key> <new-key>` as a control-key remapping mechanism — `#control`'s second argument is an action name, never a key. Remapping is done by changing the rule's trigger character.
- `B`/`M`/`T` as built-in "manual step" keys with long/medium/instant semantics — the engine attaches no meaning to them. They are ordinary keys, conventionally used as `#timing` characters.
