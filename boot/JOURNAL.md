# Journal

Newest last. What was tried, what came out, what was decided and why.

## 2026-12-31: the design, and a first boot

**Wanted.** Zahradnice as its own operating system, from a USB stick, on PCs of today. Not read only: programs are to be written under it, as in the BASIC of a ZX80 or in Smalltalk.

**Decided**

- *UEFI, firmware kept alive.* A BIOS boot sector was the dearer idea, but new PCs do not start one. Driving the hardware ourselves would put the work into USB instead of zahradnice; a tiny Linux would do everything and be Linux.
- *One engine, in this repository.* The language still changes, and equal traces are the best test there is.
- *Own glyphs.* The programs use 640 characters beyond ASCII, 374 of them Canadian syllabics; no firmware font has those. 8x16 pixels each make about 10 kB.
- *First boot first*, before any work on the engine, to meet Secure Boot early.
- *An editor in C++, then live rules.* In the grammar it would take a rule for every key, and `@ & % ~ $` mean something there. The Smalltalk step looks cheap: the screen is the whole state already, so new rules can take over a living one.

**Measured**

- The engine calls about 64 functions of libc; those are to be replaced.
- Of 456 programs 227 fit 24 lines and 346 fit 50 (many are short levels of Sokoban), so a page of source may well be a screen, as in Forth.

**Sound.** First given up, then taken back. The PC speaker is no way out: on a Latitude 5400 the text console stays silent on `\a`. Not a proof against the hardware, as Fedora leaves the beep of the sound chip off (`CONFIG_SND_HDA_INPUT_BEEP_MODE=0`). The programs use six sounds, `clack click chime shot scream beep`; most can be computed, on Linux too, instead of loaded. Output through an HD Audio driver of our own, stage 5.

**First boot.** clang and lld make a UEFI program of 2 kB with no other tools. In QEMU with OVMF it is on the screen in about 1.5 s. All four steps of stage 0 were tried once and work with `efi.h` as it is: vendor (`EDK II`), keys, files, return to the firmware.

- `wchar_t` has 16 bits on the Windows target, but `-fno-short-wchar` makes it 32, as the engine expects. Whether C++ headers go along is a question for stage 2.
- On the serial line ESC arrives late, for it might be the beginning of an arrow.

**Next.** Fill in stage 0, then a real PC, another one than the Latitude, whose firmware setup is not to be touched. Its sound chip is not known yet, which matters for stage 5.

**The PC for trying it.** Gigabyte GA-Z68X-UD3H-B3 with an i5-2500K, of 2011. It came with an Award BIOS; the firmware in it now is U1n by American Megatrends, of July 2016, the last of Gigabyte's beta UEFI versions for this board ([list](https://www.gigabyte.com/us/Motherboard/GA-Z68X-UD3H-B3-rev-10/support)). So it should start `BOOTX64.EFI`, and boot sectors as well: Windows on it is started the old way. A PC on the very border of the two ages, good for a 386 edition too. Sound is HD Audio with a Realtek ALC889. Not tried yet: whether the stick shows up as `UEFI:` in the F12 menu, and whether the graphics card has a framebuffer for UEFI.

**First boot on a real PC.** The skeleton, on a stick freshly formatted as FAT32, runs on the Gigabyte. After its five seconds the firmware goes on to Windows, which still starts the old way.

- The setup had to allow both UEFI and Legacy; Legacy stays first, for the sake of Windows. F12 then offers `UEFI: USB`.
- With UEFI first the screen was black with the text in its corner. With Legacy first the text was in the corner of a smaller black window, and part of the maker's logo showed beneath. Seen once each. A guess: the text console is smaller than the picture, and clearing it clears no more than itself. If so, it is one more reason to draw the whole screen ourselves (stage 3).
- That text shows at all makes a usable framebuffer likely, but it has not been asked for yet.

## 2026-12-31, evening: the whole engine

**Result.** The menu, Snake, Zen, Cubes and the Chinese hello run in QEMU with no operating system. One file of 342 kB, a third of it font. Ten programs give the same traces and screens as on Linux, byte for byte, up to 3000 steps each.

**The blocker that was none.** C++ without a system was thought to be the hardest part. What helped is a target of clang that nobody would look for here:

| Target | File format, calls | `long` | Headers of Linux |
|---|---|---|---|
| `x86_64-linux-gnu` | ELF, those of Linux | 64 bits | yes |
| `x86_64-windows` | PE, those of UEFI | 32 bits | no |
| `x86_64-cygwin` | PE, those of UEFI | 64 bits | **yes** |

So the engine compiles against glibc's and libstdc++'s own headers, unchanged but for one about 128-bit floats, and only what is behind them had to be written: some 900 lines.

**Where being the same took care**

- `random()` of glibc is a feedback of 31 numbers. The same algorithm, or every trace differs from the first draw on.
- Hash tables have to grow by the same primes, for the order of walking through them is an order of trying rules. The primes are asked of the libstdc++ at hand while building.

**Seen**

- `Terminal::key(ms)` is one call of `WaitForEvent`, on the keyboard and a timer. The menu idles at 1 to 2 % of a CPU.
- Unifont draws many syllabics 16 pixels wide, for which there is a cell of 8. Squeezed; on a large screen, where a cell has 16 pixels anyway, drawn as they are.
- The firmware shows `žluťoučký kůň.txt` as `luouký k.txt`: what its font lacks, it leaves out. Hence our own.
- About one start of QEMU in ten hung, inside the firmware and before anything of ours, busy with something like interrupts. With `kernel-irqchip=split` none of 80 did. Why is not known.

**Missing.** Mouse, sound, a Czech keyboard, compressed programs.

**What the Gigabyte offers.** `hello` says: UEFI 2.3 by American Megatrends, framebuffer in 640x480, 800x600 and 1024x768, the last in use. That makes 128 columns by 48 rows. Version 2.3 is one step older than Secure Boot, which came with 2.3.1.

**Not zahradnice yet.** What was on the stick was `hello` still: after `make hello`, `make` took the copy in place for the newer one. It copies always now. Two more found on the way:

- A stick mounted with `iocharset=ascii`, the default of `mount` here, refuses names beyond ASCII, so `žluťoučký kůň.txt` is `kun.txt` now.
- Without its programs the system left with a message that was cleared at once. Now it stays until a key, or ten seconds.

**Zahradnice on a real PC.** The menu and Flowers run on the Gigabyte, at 1024x768: garden, rain and flowers in colour, 2,634,634 steps on the status line when the photo was taken, and "very fast". The code is the one from QEMU, with nothing changed for the machine.

Snake turns at once, no worse than on Linux. Cubes make about 4000 steps a second by eye; on Linux it is 3200, since the program paces itself by a clock of 3 ms. After `q` all the way out Windows starts as before.

F12 on Cubes left both files on the stick, whole: 29 kB, a world of 48x128 after 5,121,755 steps. Linux goes on from it with `--from`. The first files written on a real machine without a system.

Two cells side by side are 16x16 pixels, a square, and yet look too wide: the firmware's 1024x768 is 4:3, and the monitor stretches it to 16:9, by a third. To be set in the monitor, if it can; otherwise cells of 8x21 would look right.

## 2027-01-01: slower, and looking around

**Decided.** The editor waits: programs come from generators mostly. Mouse and sound first.

**The stretching is the card's.** The monitor is sent 2560x1440, so its own aspect setting has nothing to correct. 640x480, 800x600 and 1024x768 are what a firmware offers when it drives the card through the BIOS of the card, by way of CSM. Were the card driven by a UEFI driver of its own, if it has one, there might be 2560x1440.

CSM is not to be switched off to find out: Windows on that PC starts by it, and a card without such a driver would leave the setup itself without a picture.

**`make -C boot probe`** asks instead: modes, the monitor's own data, whether the ROM of the card holds a driver for UEFI, the codecs of the sound chip, and ten seconds of mouse. The report goes to the stick. In QEMU the sound chip answered (`1af40022`), the first word with one. There is no mouse in QEMU's firmware.

**The report of the Gigabyte.**

| | |
|---|---|
| Graphics | GeForce RTX 4070, `10de:2786`; its ROM holds a driver for the BIOS **and one for UEFI**. The one of the CPU, `8086:0112`, has none |
| Monitor | 60 x 34 cm, prefers 2560x1440, and the firmware knows |
| Mouse | one, from the firmware: 876 reports in ten seconds, both buttons |
| Sound | Realtek ALC889 `10ec:0889` at 00:1b.0, as expected; further ones for the monitors |

So the firmware knows the card and the monitor, and yet takes the old way, for CSM is on.

**Waking the driver.** What the firmware does with a ROM can be done by a program as well: unpack the image, `LoadImage`, `StartImage`, `DisconnectController`, `ConnectController` with the new driver first. In QEMU, with the ROM of a network card on the graphics card for want of a better one, the whole sequence works, up to 3840x2160; it is the driver of QEMU's firmware that takes the card back then. Whether that of NVIDIA does, only the PC can tell.

In case it does not: every step is written to `native.txt` before it is taken, and a picture nobody answers for 20 seconds ends in a restart. So does leaving, since the firmware has lost its screen. No setting is changed.

**Mouse.** An arrow in the cell it points to, drawn only where a program listens. Tested with a scripted one: a field of Mines, a line of 44 cells in `09-mouse`. A count is a pixel; from way and time the mouse seems to make some 40 a millimetre, but that is a guess.

QEMU's disk made of a folder (`fat:rw:`) loses files that are written again and again. On a real image all is well.

**It works.** The driver of the RTX 4070 (86 kB packed, 164 kB unpacked) started at the first attempt, took the card, and offered 14 modes, 2560x1440 first of all. Zahradnice in the full resolution of the monitor, squares square, on a board of 2011 whose firmware does not go beyond 1024x768, and without touching its setup.

The mouse works, too. A gaming one is fast, a count being a pixel; its own switch of resolution helps. The wheel has not been tried.

**By itself.** The stick may go to other PCs, so now this happens only where the firmware offers no more than 1024x768, and `cards.txt` remembers each card: asked about once if good, never tried again if not. Elsewhere the mode the monitor prefers is set, and the card left to the firmware.

An ordinary mouse is just right.

**The visible water.** In the demo Ring a wave of characters was to be seen, which Linux does not show. The water of `demos/circle` runs from one kind of blank to another, and Unifont draws one of them, the empty braille cell, with faint dots. It is blank now.

**Slow in the full resolution.** The wave was slow as well, and so is Flowers, which had been fast at 1024x768. The engine is not to blame: a wave takes it 25 ms. Found on the way:

- All between the first and the last change of a row was painted. Now only what has changed or lies in gaps of up to three cells, and blanks that look the same are not painted at all: for Ring 1 to 2 million pixels in 13 seconds instead of 79, for Flowers 38 instead of 318.
- What remains is the way to the card. Its memory is uncached, as registers are; each store goes alone. Linux makes it write-combining, and here nobody did, for we are the system now. `framebuffer.cpp` does, in the page tables and the PAT register, and writes pixels itself. Whether that was it, is to be measured: `probe` times a screen and a cell in three ways, by the firmware, directly, and combined.

`--stats` is no way to measure speed: it makes the engine scan.

**That was it.** On the Gigabyte with the RTX 4070, at 2560x1440:

| | A screen | A cell of 16x32 | |
|---|---|---|---|
| by the firmware | 76.4 ms | 10.6 us | 190 MB/s |
| directly | 76.1 ms | 11.1 us | 190 MB/s |
| directly, combined | **2.8 ms** | **0.4 us** | 5.3 GB/s |

27 times faster, and it is all in the gathering: to go around the firmware alone gains nothing. At 76 ms a screen the engine, which draws every 16 ms, had a sixth of the time left to itself. By eye the speed is that of 1024x768 again.

**Sound.** The WAV files first, as on Linux, for that is parity; computing them can come later. The driver, some 300 lines, in the order it works:

1. Wake the controller, ask each codec for its tree of widgets.
2. From every jack for a line, a speaker or headphones go back through selectors and mixers to a converter, and switch on what is on the way, at 0 dB. `jack 4 < 02 < 03` reads: converter 02, pin 03, a green jack.
3. Give the controller a ring of one second in memory. It fetches the samples by itself (DMA), again and again.
4. Every 20 ms a timer of the firmware puts silence behind it and voices ahead, in the middle of whatever the engine does. So this file uses plain registers only, and allocates nothing.

A new sound is added to what lies ahead already, and is heard after some 10 ms however late the timer.

QEMU records what its sound chip plays. Click, clack and chime in the recording are the originals, likeness 1.0000; the menu clacks at each step, in High Noon sounds overlap.

Not covered: speakers in a monitor (they hang on the graphics card), laptops with amplifiers of their own, and the newest chips, which want commands by rings (CORB).

**Heard.** On the Gigabyte the ALC889 plays through the green jack at the first attempt: click, clack, chime, and the sounds of the programs. Screen, keys, mouse, files and sound: what the programs use on Linux, they have here.

**Sounds in words.** `#sound K sine 2240 14 + noise 6000 8`, here and on Linux: `src/synth.cpp`, no libm, so the samples are the same. `demos/12-sounds.cfg` has the six sounds of the programs next to their recordings, drawn after their spectra: the chime is nearly a pure tone of 2242 Hz, the clack one of 2350 with neighbours. The recording of the click begins with 63 ms of silence, a computed one at once. 4 kB of program against 720 kB of WAV.

**No more files of sound.** Ears have decided, after some Tetris: a sound in words fits a language of characters, and need not be the same bit for bit. All programs have their sounds in themselves now, the recordings are gone (see the history of git), and `zahradnice-check lint` reports a sound that is misspelled. A WAV can still be named, for who wants one.

**Programming inside, without an editor in C++.** Asked whether an editor is needed at all if programs can be changed while they run and the screen can become a program, the answer was no. The engine got two actions, `save` and `load`; one meaning, `?` for the key that was pressed; one name, `{caller}`; and F4. The editor is `programs/edit.cfg`, 44 lines, and one rule in it does the typing. F12 had been the same thing all along: a picture of the world, and its characters.

- *Changes* are kept apart, as in Smalltalk: `changes/programs/...` is read in place of the original, and deleting `changes/` is the factory reset. Own programs go to `user/`.
- The same world goes on under the new rules: `save`, then `load` of the picture that F4 had put aside.
- *The name and the thing.* When the editor edited itself, its source came alive: the symbols it describes are those it acts on, and the text ran errands. A text on the screen is made of terminals now, a second copy of the alphabet that no rule touches. After that the editor edits itself, and goes on improved.
- It overwrites and never pushes: rules cannot copy a character they do not name, and a drawing is not to be pushed anyway.

The whole first plane of Unifont is on the stick now, 2.2 MB, read when a glyph is asked for that is not built in.

**A world larger than the screen.** At first a program had to fit on the screen to be changed, and two thirds did not. Pages were proposed and dropped: `save` would have had to know which part is shown, a state hidden in the engine for the sake of one program. Instead the world can be larger than the screen now, and the screen is a window on it: `#follow ▮`. It moves by the least that keeps the cursor visible; to go by ten rows is a rule of the editor. `load` and `save` stay what they were, the whole world. Any program can use it, for a maze larger than the monitor.

How large, a program says itself: `#world 300 60`, in tiles of `#grid`, so that it always wraps in whole ones. For a moment the engine measured a source and made the world to fit; now the editor has a `#world` of its own, 2000 lines, and the engine knows nothing of sources. What has no room is refused, and never cut.

Flowers, 302 lines, was opened in the OS, changed in line 221, and the same garden went on with the same flowers.

Characters no keyboard has: Ctrl-U and the code, `2588` for a full block. It is in the keyboard of `boot/`, for a terminal on Linux has its own way (Ctrl-Shift-U in kitty).

**Beginning one's own.** What is not there yet opens as an empty page: that is all the engine had to learn. *My programs*, `programs/mine.cfg`, leads to `user/1.cfg` to `9.cfg`, with their names as plain text to be written over, and `F2` puts a small program to begin with. Ctrl-K is a Czech keyboard, for about 1 kB, with dead keys.

**A stick in a file.** `make -C boot image`: 64 MB with one partition, 1.4 MB packed. It starts in QEMU from a USB disk; on a real PC only the copied stick has been tried.

`F6` beside `F5`: a name changed in *My programs* was not to be seen, for `F5` goes on with the world as it is, and what is drawn or planted at the start is not drawn again. `F6` begins anew. Four lines in the editor, none in the engine: `#program B {caller}`.

*Bookmark.* F12 leaves the world as `user/world.ansi`, too, and *Continue* in the menu is a `load` of it; so a story is put aside and gone on with after the PC was off. And the story can be left at last: by F10, for `q` is a letter there. What the rule hangs on, a blank in a corner, was first in one that a full page wipes; the test that walks to all 753 places of the stories found out.

The arrow of the mouse is where the mouse is, to the pixel; it used to stand in the corner of a cell, which misled in Mines.

**Next, an adventure:** the same on a microcontroller, a board that wakes up in the garden.
