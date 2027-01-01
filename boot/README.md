# boot: zahradnice without an operating system

One file on a USB stick, started by the firmware of the PC: the menu is the shell, and programs can be written and saved there. The firmware stays alive and serves as the driver of keys, screen and disk.

- [JOURNAL.md](JOURNAL.md) what was tried, measured and decided, by date
- [HISTORY.md](HISTORY.md) how a PC starts, from BIOS to Secure Boot

## Roadmap

| | Build | Learn | Done when |
|---|---|---|---|
| 0, done | `hello.efi`: print, read a key, list files | firmware, EFI partition, Secure Boot switch | runs in QEMU and on a real PC |
| 1, done | screen apart from the terminal, own font, glibc's `random()` | what an OS gives a program | tests pass, traces unchanged |
| 2, done | the engine in UEFI, no display | memory, C++ without libc | same seed, same trace as on Linux |
| 3, done | framebuffer, keys, timer, mouse | graphics, events, clocks | menu and Snake playable from the stick |
| 4, done | changing programs, saving to `changes/` and `user/`; the editor is a program | FAT, safe writes | a program written there survives a reboot |
| 5, done | tone synthesiser, HD Audio driver | PCI, DMA, a driver | Snake clicks on a real laptop |
| 6 | signing with an own key | chain of trust | boots with Secure Boot on |
| 7, done | changing the rules of a running program | | rules change, the screen lives on |

The engine is shared with `src/`, not rewritten: equal traces are the test. An edition for the 386 and its BIOS would be a rewrite, and a repository of its own.

## Building

```
sudo dnf install clang lld mtools qemu-system-x86-core qemu-ui-gtk
make -C boot            # build/esp: what belongs on the stick
make -C boot run        # in a window
make -C boot test       # traces and screens against those of Linux
make -C boot image      # the stick as a file to be written to one
make -C boot probe      # the same, and it begins with a report to probe-*.txt
make -C boot hello      # what the firmware has to offer, in the place of zahradnice
```

The first build downloads GNU Unifont. Some 4600 glyphs go into the program, and all of them into `font.bin`. Its license, the SIL Open Font License, asks that its text goes along: `stick/FONT-LICENSE.txt`.

## What is what

| | |
|---|---|
| `start.cpp` | from the firmware to `main()` and back; a stack of 1 MB, for UEFI promises only 128 kB |
| `libc.cpp` | the functions of C the engine calls, on the services of UEFI |
| `libcxx.cpp` | what libstdc++ keeps out of its headers |
| `terminal.cpp` | the class `Terminal` of `src/` on the framebuffer |
| `probe.cpp` | a report of screens, mouse, graphics and sound cards |
| `framebuffer.cpp` | pixels straight to the card, gathered on the way |
| `sound.cpp`, `mixer.cpp` | a driver for Intel HD Audio, and SDL_mixer as far as the engine knows it |
| `native.cpp` | wakes the driver for UEFI in the ROM of a graphics card that the firmware left asleep |
| `tables.cpp`, `font.py` | run while building: prime numbers, widths of characters, glyphs |
| `include/` | two headers in place of those of the system |
| `efi.h`, `hello.c` | UEFI written out by hand, and the smallest program on it |

The sources of the engine are compiled as they are, `main()` included.

**`boot.args`** on the stick stands for the command line, a run per line: `programs/places/zen.cfg --seed 4`. Without it `native` is run, for the best picture, and then the menu.

**`cards.txt`** is written by `native`: graphics cards whose own driver was tried, `good` or `failed`. A failed one is not tried again until its line is deleted. `poweroff` switches off.

F12 saves a screenshot to the stick. ESC leaves; the PC goes on starting as if nothing had happened.

### On a real PC

1. Copy the content of `build/esp` to a stick with a FAT file system, so that it holds `EFI/BOOT/BOOTX64.EFI`: `cp -r boot/build/esp/. <where it is mounted>/`. FAT32 is the safest; what else is on the stick does not matter.
2. Turn Secure Boot off in the firmware setup (F2 on a Dell), or the file is refused. If a disk is unlocked by the TPM (BitLocker, or LUKS with `systemd-cryptenroll`), have its recovery key or passphrase at hand first.
3. Choose the stick in the boot menu (F12 on a Dell).
4. Turn Secure Boot on again afterwards.

Use a PC of your own: the setup of somebody else's is theirs to change. Secure Boot is a setting of the PC, not of the stick, and while it is off it is off for everything that PC starts. After stage 6 it can stay on, once the PC has been told to trust our key.

It writes to the stick only, and only what is asked for (F12, `--save`, `--trace`); without the stick the PC starts as before.
