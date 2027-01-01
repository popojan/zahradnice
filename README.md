# Zahradnice

fun with type-0 grammars (or something like that)

![life](res/life.png)

## Requirements

* ascii
* 8 color terminal
* SDL2_mixer
* zlib

Or nothing at all: see [without an operating system](#without-an-operating-system).

## Build and run

```sh
make                      # or: make zahradnice-size, for the small binary
./zahradnice              # opens the main menu
./zahradnice programs/living/life.cfg --seed 42
make test                 # screen dumps, idle CPU, menu behaviour
```

In a menu: `w`/`s` choose, `e` runs, `q` goes back one level (and quits at
the top). A menu re-opens on the entry you left through. `SPACE` pauses
where a program wires it, `F12` writes a screenshot, `ESC` always exits. The
screenshot is a bookmark, too: *Continue* in the menu goes on from the last one.

`F4` shows the source of whatever is running. Change it, `F5`, and the same
world goes on under the new rules; `F6`, and it starts from the beginning. The editor is a zahradnice program, too
(`programs/edit.cfg`), and can change itself. Changes are kept in `changes/`,
apart from the originals; delete it, and all is as it was. Programs of your own
begin under *My programs* in the menu. More in
[GRAMMAR.md](GRAMMAR.md#changing-programs).

## Without an operating system

![flowers, with no operating system under it (in QEMU)](res/os.png)

Zahradnice also starts from a USB stick, by itself, with no Linux or Windows
under it: one file of 400 kB and the programs beside it, 4 MB with a font for all
of Unicode's first plane. Picture in the full resolution of the monitor, keys,
mouse, sound, and every program can be changed and saved on the spot.

**What it needs:** a PC with 64-bit UEFI, about 2012 or newer, and Secure Boot
off. Not a Mac with an Apple chip, nor a phone. It has run on one real PC so far,
of 2011, and in QEMU; reports from others are welcome.

**To make a stick**, either

* copy the content of `boot/build/esp` (`make -C boot`) to one with a FAT32 file
  system, keeping what is on it; or
* write the image `zahradnice-os.img.gz` (`make -C boot image`) to one. **This
  erases the whole stick.** With a program such as balenaEtcher, or on Linux, after
  a good look at `lsblk` for the right name in place of `sdX`:

  ```sh
  gzip -dc release/zahradnice-os.img.gz | sudo dd of=/dev/sdX bs=4M conv=fsync
  ```

Then start the PC from it: a key such as `F12`, `F11` or `F8` shows the boot
menu, and the stick is there as `UEFI: ...`. Nothing is written but to the stick.
`q` in the top menu, or `ESC`, leaves, and the PC starts as usual.

If its disk is encrypted with BitLocker, have the recovery key at hand before you
change anything about Secure Boot.

| There | |
|---|---|
| `Ctrl-K` | Czech keyboard and back |
| `Ctrl-U` and a code | any character: `2588` is a full block |
| `F12` | a screenshot, to the stick |

The font is [GNU Unifont](https://unifoundry.com/unifont/), under the SIL Open Font
License, whose text is on the stick and has to go along with it.

How it works, and how it came about: [boot/README.md](boot/README.md), and its
[journal](boot/JOURNAL.md).

## Programs

Access programs through the main menu (`programs/index.cfg`: games, places, living
worlds, mathematics, a story, your own) or run directly:

* **flowers** (`programs/places/flowers.cfg`)
  * original intention
  * colorful terminal scenery inspired by [Prune](https://apps.apple.com/us/app/prune/id972319818) and [Tree.Bonsai](https://store.steampowered.com/app/875240/Tree_Bonsai/)
* **snake** (`programs/games/snake/`)
  * take on the classic [Snake game genre](https://en.wikipedia.org/wiki/Snake_(video_game_genre))
* **life** (`programs/living/life-setup.cfg`)
  * asynchronous version of [Conway's Game of Life](https://en.wikipedia.org/wiki/Conway%27s_Game_of_Life)
* **sokoban** (`programs/games/sokoban/`)
  * classic [Sokoban](https://en.wikipedia.org/wiki/Sokoban) puzzle game
* **high noon** (`programs/games/highnoon.cfg`)
  * fake ZX Spectrum shoot 'em up [High Noon](https://spectrumcomputing.co.uk/entry/2315/ZX-Spectrum/High_Noon)
* **tetris** (`programs/games/tetris/`)
  * just to compare readability and sizes with [tinytetris](https://github.com/taylorconor/tinytetris)
* **zen garden** (`programs/places/zen.cfg`)
  * meditative visual experience
* **maze for two** (`programs/games/maze.cfg`)
  * two-player maze game
* **snow** (`programs/places/snow.cfg`)
  * a house, a wood and a chimney, and it is snowing
* **demos** (`demos/`)
  * the smallest programs there are, to be read; the last one knows what you draw a ring around
* **hex** (`programs/places/hex/`)
  * hex-grid world to walk around
* **cubes**
  * a heap of cubes in orthographic view, built and dug with the mouse; the
    screen wraps, so its stairs lead up to where they started
* **climb** (`programs/places/cubes/climb.cfg`)
  * walk those stairs yourself, while the heap grows
* **mines**
  * minesweeper; the mines are on the screen, in the ink of their cover
* **mathematics** (`programs/math/`): a local rule, a drawn lot, and a result that no
  rule mentions
  * a sandpile that ends up the same in whatever order it topples, water finding
    its way through vanishing stones, the fifteen puzzle and Loyd's impossible one,
    a drunkard whose walks, less their detours, make every maze equally likely, a Galton board, and a reader of digits drawn with
    the mouse: a thousand rules learned from MNIST, each with a few votes
* **primes** (`programs/math/primes/`)
  * six ways to sieve, below
* **evolution** (`experiments/`)
  * the research programs: forest fire, an evolving forest, a heritable
    trait, a Manna sandpile, a contact process, a petri dish

## Prime sieves

Six programs in `programs/math/primes/`, ordered by how far the divisor moves out
of the rule set — from a comb per divisor written into the grammar, to a
divisor that is nothing but the height of a band of rows, to two automata
that carry no notion of divisibility at all. The last two are implementations
of published constructions rather than inventions of this repository:

* `01-eratosthenes` — a comb per divisor; magnitude is the screen column
* `02-bands` — a divisor is a band of rows, so a wider terminal sieves further
* `03-counters` — positional counters, one row per divisor, base as a parameter
* `04-packed` — packed static counters; one record costs one rule
  application. Five digits in the menu; `primes.cfg` is the same with six, as a
  filter: `zahradnice-headless programs/math/primes/primes.cfg --param MAX=1000`
* `05-fischer` — P. C. Fischer, "Generation of Primes by a One-Dimensional
  Real-Time Iterative Array", JACM 12(3) (1965) 388–394. The verdict for *n*
  stands in column 3*n*.
* `06-umeo` — H. Umeo, K. Miyamoto, Y. Abe, "Real-Time Prime Generators
  Implemented on Small-State Cellular Automata", in *Automata, Universality,
  Computation*, ECC vol. 12, Springer 2015, 341–352. Their Fig. 15.7, in
  eight states, one column per number.

Each file is generated by its `tools/gen_primes*.py`; edit the generator, not
the `.cfg`.

## Papers

`paper/` holds five write-ups of experiments run inside this engine, on what a
rewriting system has to pay for before anything in it can be inherited, kept,
or lost.

What they can be trusted for is what they measured. Predictions were
registered before each sweep and scored afterwards including the ones that
failed — the last paper's scoreboard reads eighteen held, seven failed, two
partial, and five of its named laws *are* the failures. Runs are
seed-deterministic and replayed byte-for-byte against their event traces, and
the whole arc required no change to the engine.

They are self-published, and designed and checked by one human–model pair, so
read them as an instrument's log rather than as findings about biology — as
the first paper puts it in its own limits section, reproducing known laws
validates the instrument, not the science. Independent replication means
running the committed scripts.

* *Zahradnice: a Grammar Garden as an Experimental Substrate* — what the
  substrate is, what it costs to ask it a question, and what it cannot model
* *The Subtraction Ladder* — what falls out when ingredients are removed
  one at a time
* *Law Made of Matter* — rules written in the same stuff they act on
* *Machinery That Earns the Channels* — what inheritance costs to acquire
* *What Someone Can Keep* — selection sees only what someone can keep

The repository and its papers are archived at
[10.5281/zenodo.22059784](https://doi.org/10.5281/zenodo.22059784); see
[CITATION.cff](CITATION.cff).

## Grammar

See [GRAMMAR.md](GRAMMAR.md) for the language reference and a programming
intro, [GRAMMAR-pitfalls.md](GRAMMAR-pitfalls.md) for the quirks that bite in
practice, [HEADLESS.md](HEADLESS.md) for driving the engine without a
terminal or as a filter in a pipe, and [TRACING.md](TRACING.md) for instrumentation.

## License

Everything here is dedicated to the public domain under
[CC0 1.0](LICENSE) — no conditions. One non-binding request from
the authors: this garden was grown as a commons; if it proves
useful, tend it in that spirit. (Per the repository's own night-10
result, a rule could not enforce this anyway — what persists is
decided by what the commons feeds.)
