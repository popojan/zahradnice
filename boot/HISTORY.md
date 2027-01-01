# From BIOS to Secure Boot

## 1981: the BIOS

The IBM PC came with a program in ROM, the Basic Input/Output System. After testing the machine it read the first sector of the disk, 512 bytes, to address `0x7C00` and jumped there, provided the sector ended with `55 AA`. Everything else was up to those 512 bytes.

It also stayed around as a library, called through interrupts: `INT 10h` for the screen, `13h` for disks, `16h` for keys. DOS stood on it.

On a hard disk that sector is the master boot record: about 446 bytes of code, four partitions of 16 bytes each, the signature. Sectors are counted in 32 bits, hence the limit of 2 TB.

## 1985: the 386

The CPU got a 32-bit mode with protected memory; the BIOS stayed 16-bit. Systems that left the 16-bit mode could not easily call it any more, so they brought drivers of their own, and used the BIOS only to get loaded.

The past is still there. An x86 CPU wakes up in a 16-bit mode even now, and the firmware takes it from there to 64 bits. Intel proposed to drop this (X86S, 2023) and gave the proposal up in 2024.

## Late 1990s: EFI

Intel needed firmware for Itanium, which was not an x86 at all. The Extensible Firmware Interface was a new start, written in C. In 2005 it was handed over to an industry forum and became UEFI.

- The firmware **understands a file system**, FAT. No magic sector: it opens a file on the *EFI system partition*.
- That file is **a program in the format of Windows** (PE), started in 64-bit mode and called as a function with two arguments: its own handle, and a table of everything the firmware can do.
- What it can do comes as **protocols**: structures of function pointers, asked for by a 128-bit name. Keys, text, framebuffer, files, network.
- **GPT** replaces the master boot record: 64-bit sector numbers, many partitions.
- The boot menu is a list of paths kept in the firmware's own memory. A stick it has never seen has none, so there is one agreed path, `\EFI\BOOT\BOOTX64.EFI`.

An operating system calls `ExitBootServices` when it is ready to drive the hardware itself; most protocols end there. We never call it: **zahradnice stands on UEFI as DOS stood on the BIOS**.

## The transition: CSM

For years UEFI carried an imitation of the BIOS, the Compatibility Support Module, so that old systems would start. Intel ended its support with the client platforms of 2020 ([advisory](https://cdrdv2-public.intel.com/630266/630266_WW31_2023.pdf)). Some boards still have it, new ones often do not. This is why a boot sector will not do for a stick meant for today's PCs.

## About 2012: Secure Boot

Whoever replaces the boot loader owns everything started after it, unseen. So the firmware checks the signature of a program before running it. It came with UEFI 2.3.1, and to most PCs with Windows 8.

| | |
|---|---|
| **PK** | platform key, the owner of the machine: usually its maker |
| **KEK** | key exchange keys: who may change the two lists below |
| **db** | what may run: certificates, or hashes of single files |
| **dbx** | what may not, although db would allow it |

Nearly every PC trusts Microsoft's keys. Linux therefore starts with **shim**, a small loader signed by Microsoft, which carries the key of the distribution and a list of its own, the *machine owner keys* (MOK), that the user may add to.

- The certificates of 2011 ran out in 2026 and are replaced by those of 2023. Firmware looks into its lists and not at the calendar, so what was signed before goes on working ([Red Hat](https://access.redhat.com/articles/7128933)).
- Some PCs with Windows 11 are said to come without trust in the key that signs shim, until it is allowed in the setup ([Help Net Security](https://www.helpnetsecurity.com/2026/07/14/eset-uefi-secure-boot-bypass/)).

Secure Boot says who signed a program, not that it is harmless: signed loaders with holes are what dbx is for.

For us: turn it off, put an own key into db, or go through shim and MOK. That is stage 6.

## The PC speaker

A loudspeaker on one wire. Channel 2 of the timer chip makes a square wave, port `0x61` lets it through; its pitch is all there is to set. Boards may still have pins for it, laptops have none, though some mix the signal into the sound chip. Sound since the middle of the 2000s is mostly Intel HD Audio: samples in memory, fetched by the chip itself (DMA). Many newer laptops hide the speakers behind a signal processor and amplifiers with drivers of their own.
