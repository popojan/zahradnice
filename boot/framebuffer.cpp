// The way of pixels to the card. Its memory is mapped like the registers of a
// device: each store goes alone, and the processor waits. A screen of 2560x1440
// takes long that way. Declared write-combining, stores are gathered by 64 bytes.
//
// This is set in the page tables (PWT of the pages of the framebuffer) and in
// the PAT register, whose entry 1 is made write-combining; it wins over an MTRR
// that says uncached (Intel SDM 3A, 13.5.2.2).
#include "firmware.h"

static efi_graphics *card;
static u32 *memory;                                 // null: only through the firmware
static u32 stride;

static u64 read_msr(u32 n) { u32 a, d; asm volatile("rdmsr" : "=a"(a), "=d"(d) : "c"(n)); return static_cast<u64>(d) << 32 | a; }
static void write_msr(u32 n, u64 x) { asm volatile("wrmsr" : : "a"(static_cast<u32>(x)), "d"(static_cast<u32>(x >> 32)), "c"(n)); }
static u64 control(int n) {
    u64 x;
    if (n == 0) asm volatile("mov %%cr0, %0" : "=r"(x));
    else if (n == 3) asm volatile("mov %%cr3, %0" : "=r"(x));
    else asm volatile("mov %%cr4, %0" : "=r"(x));
    return x;
}

static constexpr u64 PRESENT = 1, PWT = 8, PCD = 16, LARGE = 128, ADDRESS = 0x000ffffffffff000;

// The entry that maps `at`; a page of 1 GB is cut first, for it holds more than
// the framebuffer. `size` is what the entry covers.
static u64 *entry_of(u64 at, u64 &size) {
    u64 *table = reinterpret_cast<u64 *>(control(3) & ADDRESS);
    for (int shift = 39; ; shift -= 9) {
        u64 *e = table + (at >> shift & 511);
        size = 1ull << shift;
        if (!(*e & PRESENT)) return nullptr;
        if (shift == 12) return e;
        if (*e & LARGE) {
            if (shift == 21) return e;
            u64 page = 0;
            if (shift != 30 || EFI_ERROR(firmware->boot->allocate_pages(0, 4, 1, &page))) return nullptr;
            u64 *parts = reinterpret_cast<u64 *>(page);
            for (u64 i = 0; i < 512; ++i) parts[i] = *e + (i << 21);
            *e = page | (*e & 7);
        }
        table = reinterpret_cast<u64 *>(*e & ADDRESS);
    }
}

bool combine_writes(bool on) {
    if (!memory || control(4) & 1 << 12) return false;      // five levels of tables: not for us
    u64 flags;
    asm volatile("pushfq; pop %0; cli" : "=r"(flags));
    const u64 cr0 = control(0);
    asm volatile("mov %0, %%cr0" : : "r"(cr0 & ~(1ull << 16)));     // the tables may be read-only
    bool all = true;
    const u64 first = reinterpret_cast<u64>(memory), end = first + static_cast<u64>(stride) * card->mode->info->height * 4;
    asm volatile("wbinvd");
    write_msr(0x277, (read_msr(0x277) & ~0xff00ull) | 0x0100);
    u64 size;
    for (u64 at = first; at < end; at = (at & ~(size - 1)) + size) {
        u64 *e = entry_of(at, size);
        if (!e) { all = false; break; }
        *e = on ? (*e & ~PCD) | PWT : (*e & ~PWT) | PCD;
    }
    const u64 tables = control(3);
    asm volatile("mov %0, %%cr3; wbinvd" : : "r"(tables) : "memory");
    asm volatile("mov %0, %%cr0" : : "r"(cr0));
    asm volatile("push %0; popfq" : : "r"(flags) : "cc");
    return all;
}

void use_screen(efi_graphics *g) {
    card = g;
    const bool plain = g->mode->info->format == 1 && g->mode->base;    // blue first, as we have it
    memory = plain ? reinterpret_cast<u32 *>(g->mode->base) : nullptr;
    stride = g->mode->info->stride;
    combine_writes(true);
}

void paint(const u32 *from, u32 from_stride, u32 x, u32 y, u32 width, u32 height, bool by_firmware) {
    if (!memory || by_firmware) {
        card->blt(card, const_cast<u32 *>(from), BLT_TO_SCREEN, 0, 0, x, y, width, height, from_stride * 4ull);
        return;
    }
    for (u32 r = 0; r < height; ++r, from += from_stride) {
        u32 *to = memory + static_cast<u64>(y + r) * stride + x;
        u32 i = 0;
        if (reinterpret_cast<u64>(to) & 4 && width) { asm volatile("movnti %1, %0" : "=m"(to[0]) : "r"(from[0])); i = 1; }
        for (; i + 1 < width; i += 2) {
            const u64 two = from[i] | static_cast<u64>(from[i + 1]) << 32;
            asm volatile("movnti %1, %0" : "=m"(*reinterpret_cast<u64 *>(to + i)) : "r"(two));
        }
        if (i < width) asm volatile("movnti %1, %0" : "=m"(to[i]) : "r"(from[i]));
    }
    asm volatile("sfence" : : : "memory");
}
