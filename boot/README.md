# boot: zahradnice without an operating system

One file on a USB stick, started by the firmware of the PC: the menu is the shell, and programs can be written and saved there. The firmware stays alive and serves as the driver of keys, screen and disk.

- [JOURNAL.md](JOURNAL.md) what was tried, measured and decided, by date
- [HISTORY.md](HISTORY.md) how a PC starts, from BIOS to Secure Boot

## Roadmap

| | Build | Learn | Done when |
|---|---|---|---|
| **0** | `hello.efi`: print, read a key, list files | firmware, EFI partition, Secure Boot switch | runs in QEMU and on a real laptop |
| 1 | on Linux: platform layer, own font, glibc's `random()` | what an OS gives a program | tests pass, traces unchanged |
| 2 | the engine in UEFI, no display | memory, C++ without libc | same seed, same trace as on Linux |
| 3 | framebuffer, keys, timer, packed programs | graphics, events, clocks | menu and Snake playable from the stick |
| 4 | editor, glyph picker, saving to `user/` | FAT, safe writes | a program written there survives a reboot |
| 5 | tone synthesiser, HD Audio driver | PCI, DMA, a driver | Snake clicks on a real laptop |
| 6 | signing with an own key | chain of trust | boots with Secure Boot on |
| 7 | changing the rules of a running program | | rules change, the screen lives on |

The engine is shared with `src/`, not rewritten: equal traces are the test. An edition for the 386 and its BIOS would be a rewrite, and a repository of its own.

## Building

```
sudo dnf install clang lld qemu-system-x86-core qemu-ui-gtk
make -C boot            # build/esp/EFI/BOOT/BOOTX64.EFI
make -C boot run        # in a window
make -C boot run-text   # in this terminal, leave with Ctrl-a x
```

## Stage 0

`hello.c` boots as it is, says its name, and goes back to the firmware after five seconds. Four steps are to be filled in; try each with `run` before the next.

1. **Vendor, in colour.** A colour is `fore | back << 4`, numbered as on the PC of 1981: 0 black, 1 blue, 2 green, 4 red, +8 brighter. Text is UTF-16, so `u"..."`, and a new line is `\r\n`.
2. **Wait for a key.** `wait_for_event` takes a count and a pointer to the first event, and tells which one came. This is what `Terminal::key` will be.
3. **Echo until ESC.** `print` wants a string: two `efi_char`, the second 0.
4. **List files.** Each `handle_protocol` asks a handle for one of its interfaces. Before each `read`, set the size back to that of the buffer: the call overwrites it. The buffer has to be aligned to 8 bytes; 1024 bytes will do. The stick holds a few files to be found, among them `nihao.cfg`, and one with Czech letters in its name, to see what the font of the firmware can do.

Everything returns an `efi_status`; ask `EFI_ERROR` before using what came back. There is no libc, and no `printf`: numbers have to be turned to text by hand. If the linker misses `memset` or `memcpy`, the compiler made a call of a loop or an initialiser; write the function.

A crash shows registers on the serial line, so look at `run-text`.

### On a real PC

1. Copy the content of `build/esp` to a stick with a FAT file system, so that it holds `EFI/BOOT/BOOTX64.EFI`: `cp -r boot/build/esp/. <where it is mounted>/`. FAT32 is the safest; what else is on the stick does not matter.
2. Turn Secure Boot off in the firmware setup (F2 on a Dell), or the file is refused. If a disk is unlocked by the TPM (BitLocker, or LUKS with `systemd-cryptenroll`), have its recovery key or passphrase at hand first.
3. Choose the stick in the boot menu (F12 on a Dell).
4. Turn Secure Boot on again afterwards.

Use a PC of your own: the setup of somebody else's is theirs to change. Secure Boot is a setting of the PC, not of the stick, and while it is off it is off for everything that PC starts. After stage 6 it can stay on, once the PC has been told to trust our key.

Stage 0 only reads, and only from the stick; without the stick the PC starts as before.
