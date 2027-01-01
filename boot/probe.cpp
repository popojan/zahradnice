// What is there to build on: screens, mouse, graphics and sound cards. Told on
// the console and to probe-<time>.txt on the stick. Changes nothing for good.
#include "firmware.h"
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>
#include <SDL2/SDL_mixer.h>
#include "../src/synth.h"
#include "../src/wide_io.h"

static std::string report;

static void tell(const char *form, ...) {
    char line[400];
    va_list args;
    va_start(args, form);
    vsnprintf(line, sizeof(line), form, args);
    va_end(args);
    report += line;
    say(line);
}

struct Handles { efi_handle *at = nullptr; u64 n = 0; };
static Handles with(const efi_guid &what) {
    Handles h;
    if (EFI_ERROR(firmware->boot->locate_handles(2, &what, nullptr, &h.n, &h.at))) h.n = 0;
    return h;
}
template <typename T> static T *ask(efi_handle h, const efi_guid &what) {
    void *p = nullptr;
    return EFI_ERROR(firmware->boot->handle_protocol(h, &what, &p)) ? nullptr : static_cast<T *>(p);
}

static void screens() {
    static const efi_guid graphics = GRAPHICS_GUID, active = EDID_GUID, found = EDID_FOUND_GUID;
    const Handles h = with(graphics);
    tell("SCREENS: %d\n", static_cast<int>(h.n));
    for (u64 i = 0; i < h.n; ++i) {
        efi_graphics *g = ask<efi_graphics>(h.at[i], graphics);
        if (!g) continue;
        tell(" %d%s:", static_cast<int>(i), h.at[i] == firmware->out_handle ? " (console)" : "");
        for (u32 m = 0; m < g->mode->modes; ++m) {
            efi_graphics_info *info;
            u64 size;
            if (EFI_ERROR(g->query(g, m, &size, &info))) continue;
            tell(" %s%ux%u", m == g->mode->current ? "*" : "", info->width, info->height);
        }
        tell("\n");
    }
    for (const efi_guid *kind : {&active, &found}) {
        const Handles e = with(*kind);
        for (u64 i = 0; i < e.n; ++i) {
            const efi_edid *d = ask<efi_edid>(e.at[i], *kind);
            if (!d || d->size < 128 || !d->data) { tell(" monitor: nothing told (%s)\n", kind == &active ? "active" : "found"); continue; }
            const u8 *b = d->data, *t = b + 54;     // the first detailed timing is the preferred one
            tell(" monitor (%s): %c%c%c, %d x %d cm, likes %dx%d\n", kind == &active ? "active" : "found",
                 '@' + (b[8] >> 2 & 31), '@' + ((b[8] & 3) << 3 | b[9] >> 5), '@' + (b[9] & 31),
                 b[21], b[22], t[2] | (t[4] & 0xf0) << 4, t[5] | (t[7] & 0xf0) << 4);
        }
    }
}

// An option ROM holds one image for the BIOS and, on newer cards, one for UEFI.
static void rom_of(const efi_pci *p) {
    if (!p->rom || p->rom_size < 32) { tell("   its ROM: not shown by the firmware\n"); return; }
    tell("   its ROM, %u kB:", static_cast<unsigned>(p->rom_size / 1024));
    auto half = [&](u64 at) { return static_cast<unsigned>(p->rom[at] | p->rom[at + 1] << 8); };
    for (u64 at = 0; at + 0x1a < p->rom_size && half(at) == 0xaa55;) {
        const u64 data = at + half(at + 0x18);
        if (data + 0x16 > p->rom_size || p->rom[data] != 'P' || p->rom[data + 1] != 'C') break;
        const u8 type = p->rom[data + 0x14];
        if (type == 0) tell(" [BIOS]");
        else if (type == 3) tell(" [UEFI, machine %x%s]", half(at + 0x0a), half(at + 0x0c) ? ", compressed" : "");
        else tell(" [type %d]", type);
        const u64 length = half(data + 0x10) * 512ull;
        if (p->rom[data + 0x15] & 0x80 || !length) break;
        at += length;
    }
    tell("\n");
}

// Wake the controller and ask each codec who it is, one command at a time.
static void codecs_of(efi_pci *p) {
    p->attributes(p, 2, 0x200, nullptr);
    u32 control = 0;
    p->read(p, AS_32, 0, 0x08, 1, &control);
    const u32 before = control;
    if (!(control & 1)) {
        control |= 1;
        p->write(p, AS_32, 0, 0x08, 1, &control);
        for (int i = 0; i < 100; ++i) {
            p->read(p, AS_32, 0, 0x08, 1, &control);
            if (control & 1) break;
            firmware->boot->stall(1000);
        }
        firmware->boot->stall(2000);                // codecs report within 521 microseconds
    }
    u16 present = 0;
    p->read(p, AS_16, 0, 0x0e, 1, &present);
    tell("   sound controller %s, codecs %x:", control & 1 ? "awake" : "does not wake", static_cast<unsigned>(present));
    for (u32 c = 0; c < 15; ++c) {
        if (!(present >> c & 1)) continue;
        u16 status = 2;                             // clear `valid`
        p->write(p, AS_16, 0, 0x68, 1, &status);
        u32 verb = c << 28 | 0xf0000;         // root node, parameter 0: vendor and device
        p->write(p, AS_32, 0, 0x60, 1, &verb);
        status = 1;
        p->write(p, AS_16, 0, 0x68, 1, &status);
        for (int i = 0; i < 100; ++i) {
            p->read(p, AS_16, 0, 0x68, 1, &status);
            if ((status & 3) == 2) break;
            firmware->boot->stall(100);
        }
        u32 who = 0;
        p->read(p, AS_32, 0, 0x64, 1, &who);
        if ((status & 3) == 2) tell(" %d=%08x", static_cast<int>(c), who);
        else tell(" %d=no answer", static_cast<int>(c));
    }
    tell("\n");
    if (!(before & 1)) p->write(p, AS_32, 0, 0x08, 1, const_cast<u32 *>(&before));
}

static void cards() {
    static const efi_guid pci = PCI_GUID;
    const Handles h = with(pci);
    tell("CARDS: graphics, sound and USB, of %d devices\n", static_cast<int>(h.n));
    for (u64 i = 0; i < h.n; ++i) {
        efi_pci *p = ask<efi_pci>(h.at[i], pci);
        u32 id[3];
        if (!p || EFI_ERROR(p->read_config(p, AS_32, 0, 3, id))) continue;
        const u32 kind = id[2] >> 16, interface = id[2] >> 8 & 0xff;
        const bool graphics = kind >> 8 == 3, sound = kind == 0x403, usb = kind == 0xc03;
        if (!graphics && !sound && !usb) continue;
        u64 segment = 0, bus = 0, device = 0, function = 0;
        p->location(p, &segment, &bus, &device, &function);
        tell(" %02x:%02x.%d %04x:%04x %s", static_cast<unsigned>(bus), static_cast<unsigned>(device), static_cast<int>(function),
             id[0] & 0xffff, id[0] >> 16, graphics ? "graphics" : sound ? "HD Audio" : "USB");
        if (usb) tell(" %s", interface == 0x30 ? "3" : interface == 0x20 ? "2" : "1");
        tell("\n");
        if (graphics) rom_of(p);
        if (sound) codecs_of(p);
    }
}

static void mouse() {
    static const efi_guid pointer = POINTER_GUID, tablet = TABLET_GUID;
    const Handles h = with(pointer), t = with(tablet);
    // The console always has one, that stands for all the others.
    int real = 0;
    for (u64 i = 0; i < h.n; ++i) real += h.at[i] != firmware->in_handle;
    tell("MOUSE: %d told of, %d real; tablets %d\n", static_cast<int>(h.n), real, static_cast<int>(t.n));
    if (!h.n) return;
    tell(" Now move it and press its buttons, for ten seconds; a key ends it sooner.\n");
    u64 heard[8] = {}, way[8] = {};
    u8 buttons[8] = {};
    for (int i = 0; i < 1000; ++i) {
        for (u64 k = 0; k < h.n && k < 8; ++k) {
            efi_pointer *p = ask<efi_pointer>(h.at[k], pointer);
            efi_motion m = {};
            if (!p || EFI_ERROR(p->state(p, &m))) continue;
            ++heard[k];
            way[k] += static_cast<u64>(m.x < 0 ? -static_cast<long>(m.x) : m.x) + static_cast<u64>(m.y < 0 ? -static_cast<long>(m.y) : m.y);
            buttons[k] |= static_cast<u8>((m.left ? 1 : 0) | (m.right ? 2 : 0));
        }
        efi_key key;
        if (!EFI_ERROR(firmware->in->read_key(firmware->in, &key))) break;
        firmware->boot->stall(10000);
    }
    for (u64 k = 0; k < h.n && k < 8; ++k)
        tell(" %d%s: heard %llu times, way %llu, buttons%s%s\n", static_cast<int>(k), h.at[k] == firmware->in_handle ? " (console)" : "",
             heard[k], way[k], buttons[k] & 1 ? " left" : "", buttons[k] & 2 ? " right" : "");
}

// What the things done over and over take, in microseconds.
template <typename F> static void time_of(const char *what, int times, F f) {
    const u64 from = microseconds();
    for (int i = 0; i < times; ++i) f();
    const u64 all = microseconds() - from;
    tell(" %s: %llu.%llu\n", what, all / static_cast<u64>(times), all * 10 / static_cast<u64>(times) % 10);
}

static void times() {
    static const efi_guid graphics = GRAPHICS_GUID, pointer = POINTER_GUID;
    efi_graphics *g = own_screen;
    if (!g && EFI_ERROR(firmware->boot->locate_protocol(&graphics, nullptr, reinterpret_cast<void **>(&g)))) return;
    const u32 w = g->mode->info->width, h = g->mode->info->height;
    std::vector<u32> pixels(static_cast<size_t>(w) * 16, 0x202040);
    tell("MICROSECONDS, on a screen of %ux%u\n", w, h);
    use_screen(g);
    for (const int way : {0, 1, 2}) {
        const char *name[] = {"by the firmware", "directly", "directly, combined"};
        const bool can = combine_writes(way == 2);
        tell(" %s%s\n", name[way], way == 2 && !can ? " (NOT POSSIBLE)" : "");
        time_of("  a screen", 3, [&] {
            for (u32 y = 0; y + 16 <= h; y += 16) paint(pixels.data(), w, 0, y, w, 16, !way);
        });
        time_of("  a cell of 16x32", 300, [&] { paint(pixels.data(), 16, 64, h / 2, 16, 32, !way); });
    }
    efi_key key;
    time_of("asking for a key", 500, [&] { firmware->in->read_key(firmware->in, &key); });
    const Handles p = with(pointer);
    for (u64 i = 0; i < p.n; ++i) {
        efi_pointer *m = ask<efi_pointer>(p.at[i], pointer);
        efi_motion way;
        if (m) time_of("asking for the mouse", 200, [&] { m->state(m, &way); });
    }
}

static void sounds() {
    const bool on = sound_on();
    tell("SOUND: %s\n", sound_story);
    if (!on) return;
    tell(" Now a click, a clack and a chime.\n");
    const u64 from = sound_played();
    for (const char *name : {"sine 2240 14 11 + noise 6000 8 10", "sine 2350 130 30 + noise 4000 15 30", "sine 2242 1600 37"}) {
        const std::string wav = zg::tone_wav(name);
        Mix_Chunk *c = Mix_LoadWAV_RW(SDL_RWFromConstMem(wav.data(), static_cast<int>(wav.size())), 1);
        if (!c || Mix_PlayChannel(-1, c, 0) < 0) tell(" %s does not play\n", name);
        firmware->boot->stall(700000);
    }
    firmware->boot->stall(900000);
    tell(" in 3.0 s the chip played %llu ms\n", (sound_played() - from) / 48);
    sound_off();
}

int probe() {
    report.clear();
    firmware->out->clear(firmware->out);
    tell("UEFI %u.%u by %s\n", firmware->header.revision >> 16, (firmware->header.revision & 0xffff) / 10,
         [] { static std::string s; for (const efi_char *c = firmware->vendor; *c; ++c) s += static_cast<char>(*c); return s.c_str(); }());
    screens();
    cards();
    times();
    sounds();
    mouse();
    char name[40];
    const time_t now = time(nullptr);
    strftime(name, sizeof(name), "probe-%H%M%S.txt", localtime(&now));
    say(write_file(name, report) ? "Written to " : "CANNOT WRITE ");
    say(name);
    say(". A key, or fifteen seconds.\n");
    efi_key key;
    for (int i = 0; i < 150 && EFI_ERROR(firmware->in->read_key(firmware->in, &key)); ++i) firmware->boot->stall(100000);
    return 0;
}
