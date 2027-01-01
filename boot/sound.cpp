// Intel HD Audio: a controller on the PCI bus, and behind it codecs, small trees
// of widgets. A converter takes a numbered stream from the controller, mixers and
// selectors lead it on, a pin gives it to a jack. Widgets are spoken to by verbs.
// (High Definition Audio Specification 1.0a)
//
// The controller itself reads a ring of one second from memory, again and again.
// A timer adds the voices ahead of it; a new one is added to what lies ahead
// already, so it is heard at once however seldom the timer comes.
#include "firmware.h"

char sound_story[400];
static u64 story_at;
static void story(const char *s) { while (*s && story_at + 1 < sizeof(sound_story)) sound_story[story_at++] = *s++; sound_story[story_at] = 0; }
static void story(u32 x, int digits) {
    char s[9] = {};
    for (int i = digits; i--; x >>= 4) s[i] = "0123456789abcdef"[x & 15];
    story(s);
}

// --- the controller ---

static efi_pci *chip;                               // null: silence
template <typename T> static constexpr int width = sizeof(T) == 4 ? AS_32 : sizeof(T) == 2 ? AS_16 : AS_8;
template <typename T> static T get(u32 at) { T x = 0; chip->read(chip, width<T>, 0, at, 1, &x); return x; }
template <typename T> static void set(u32 at, T x) { chip->write(chip, width<T>, 0, at, 1, &x); }
template <typename F> static bool await(F f) {
    for (int i = 0; i < 1000; ++i) { if (f()) return true; firmware->boot->stall(10); }
    return false;
}

// A verb to a widget, and its answer; the immediate way, without rings of commands.
static u32 ask(u32 codec, u32 node, u32 verb) {
    if (!await([] { return !(get<u16>(0x68) & 1); })) return 0;
    set<u16>(0x68, 2);
    set<u32>(0x60, codec << 28 | node << 20 | verb);
    set<u16>(0x68, 1);
    return await([] { return (get<u16>(0x68) & 3) == 2; }) ? get<u32>(0x64) : 0;
}
static u32 know(u32 codec, u32 node, u32 what) { return ask(codec, node, 0xf0000 | what); }

// --- the codec ---

enum { DAC = 0, MIXER = 2, SELECTOR = 3, PIN = 4 };
static u32 caps[256], group;
static constexpr u32 STREAM = 1, FORMAT = 0x0011;   // 48000 frames a second, 16 bits, two channels

// Loudness 0 dB, neither more nor less; `side` is 0x8000 out, 0x4000 in.
static void open_amp(u32 codec, u32 node, u32 side, u32 index, bool on) {
    if (!(caps[node] & (side == 0x8000 ? 4 : 2))) return;
    const u32 amp = know(codec, caps[node] & 8 ? node : group, side == 0x8000 ? 0x12 : 0x0d);
    ask(codec, node, 0x30000 | side | 0x3000 | index << 8 | (on ? amp & 0x7f : 0x80));
}

static u32 sources_of(u32 codec, u32 node, u32 *to, u32 most) {
    const u32 length = know(codec, node, 0x0e), n = length & 0x7f, per = length & 0x80 ? 2 : 4, bits = 32 / per;
    u32 found = 0, before = 0;
    for (u32 i = 0; i < n; i += per) {
        const u32 some = ask(codec, node, 0xf0200 | i);
        for (u32 k = 0; k < per && i + k < n; ++k) {
            const u32 x = some >> (k * bits), to_here = x & ((1u << (bits - 1)) - 1);
            if (x >> (bits - 1) & 1) while (++before < to_here && found < most) to[found++] = before;       // a range
            if (found < most) to[found++] = to_here;
            before = to_here;
        }
    }
    return found;
}

// From `node` back to a converter; what is on the way is switched on.
static bool route(u32 codec, u32 node, int depth) {
    if (node >= 256 || depth > 6 || !caps[node]) return false;
    const u32 type = caps[node] >> 20 & 15;
    if (type == DAC) {
        if (caps[node] & 0x200) return false;       // digital
        ask(codec, node, 0x70500);
        ask(codec, node, 0x20000 | FORMAT);
        ask(codec, node, 0x70600 | STREAM << 4);
        open_amp(codec, node, 0x8000, 0, true);
        story(" < ");
        story(node, 2);
        return true;
    }
    if (type != MIXER && type != SELECTOR && type != PIN) return false;
    u32 from[32];
    const u32 n = sources_of(codec, node, from, 32);
    for (u32 i = 0; i < n; ++i) {
        if (!route(codec, from[i], depth + 1)) continue;
        ask(codec, node, 0x70500);                  // full power
        if (type == MIXER) for (u32 k = 0; k < n && k < 16; ++k) open_amp(codec, node, 0x4000, k, k == i);
        else {
            if (n > 1) ask(codec, node, 0x70100 | i);
            if (type == SELECTOR) open_amp(codec, node, 0x4000, i, true);
        }
        open_amp(codec, node, 0x8000, 0, true);
        story(" < ");
        story(node, 2);
        return true;
    }
    return false;
}

static u32 use_codec(u32 codec) {
    const u32 groups = know(codec, 0, 4);
    u32 jacks = 0;
    for (u32 g = groups >> 16 & 0xff, end = g + (groups & 0xff); g < end; ++g) {
        if ((know(codec, g, 5) & 0xff) != 1) continue;
        group = g;
        ask(codec, g, 0x70500);
        firmware->boot->stall(10000);
        const u32 nodes = know(codec, g, 4), first = nodes >> 16 & 0xff, last = first + (nodes & 0xff);
        for (u32 n = 0; n < 256; ++n) caps[n] = n >= first && n < last ? know(codec, n, 9) | 1u << 31 : 0;
        for (u32 n = first; n < last && n < 256; ++n) {
            if ((caps[n] >> 20 & 15) != PIN) continue;
            const u32 able = know(codec, n, 0x0c), wired = ask(codec, n, 0xf1c00), device = wired >> 20 & 15;
            // Out, something there, and a line, a speaker or headphones.
            if (!(able & 0x10) || wired >> 30 == 1 || device > 2) continue;
            const u64 mark = story_at;
            story(jacks ? "; jack " : " jack ");
            story(wired >> 12 & 15, 1);             // colour, 4 is green
            if (!route(codec, n, 0)) { story_at = mark; sound_story[mark] = 0; continue; }
            ask(codec, n, 0x70740 | (able & 8 && device == 2 ? 0x80 : 0));
            if (able & 0x10000) ask(codec, n, 0x70c02);     // an amplifier of its own
            ++jacks;
        }
    }
    return jacks;
}

// --- the ring ---

static constexpr u64 RING = 48000, PIECES = 4, LEAD = RING / 4, SOON = 480;
struct Piece { u64 at; u32 bytes, flags; };
static short *ring;
static Piece *pieces;
static u64 ring_seen, pieces_seen, room_pages;      // where the device finds them
static void *room, *mapping;
static efi_event timer;
static u32 stream;                                  // its registers
static u64 played, written, last;                   // in frames; `last` in the ring

struct Voice { const short *frames; u64 n, at; int volume; };
static Voice voices[32];

static void add(Voice &v, u64 from, u64 to) {
    for (; from < to && v.at < v.n; ++from, ++v.at) {
        short *out = ring + from % RING * 2;
        for (int k = 0; k < 2; ++k) {
            const int x = out[k] + v.frames[2 * v.at + static_cast<u64>(k)] * v.volume / 128;
            out[k] = static_cast<short>(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
        }
        asm volatile("clflush %0" : "+m"(*out));
    }
}

// Silence behind the chip, voices ahead of it.
static void go_on() {
    const u64 now = get<u32>(stream + 4) / 4 % RING;
    for (; last != now; last = (last + 1) % RING, ++played) {
        ring[2 * last] = ring[2 * last + 1] = 0;
        asm volatile("clflush %0" : "+m"(ring[2 * last]));
    }
    if (written < played + SOON) written = played + SOON;
    const u64 to = played + LEAD;
    if (written >= to) return;
    for (Voice &v : voices) if (v.at < v.n) add(v, written, to);
    written = to;
}
static void on_timer(efi_event, void *) { if (chip) go_on(); }

bool sound_play(const Sound &s) {
    if (!chip || !s.n) return false;
    const u64 level = firmware->boot->raise_tpl(16);
    go_on();
    bool found = false;
    for (Voice &v : voices) {
        if (v.at < v.n) continue;
        v = {s.frames, s.n, 0, s.volume};
        add(v, played + SOON, written);
        found = true;
        break;
    }
    firmware->boot->restore_tpl(level);
    return found;
}

u64 sound_played() {
    if (!chip) return 0;
    const u64 level = firmware->boot->raise_tpl(16);
    go_on();
    const u64 n = played;
    firmware->boot->restore_tpl(level);
    return n;
}

static bool start_ring() {
    room_pages = (RING * 4 + 4095) / 4096 + 1;
    u64 bytes = room_pages * 4096, seen = 0;
    if (EFI_ERROR(chip->allocate(chip, 0, 4, room_pages, &room, 0))) { room = nullptr; return false; }
    if (EFI_ERROR(chip->map(chip, 2, room, &bytes, &seen, &mapping))) { mapping = nullptr; return false; }
    pieces = static_cast<Piece *>(room);
    ring = reinterpret_cast<short *>(static_cast<char *>(room) + 4096);
    pieces_seen = seen;
    ring_seen = seen + 4096;
    for (u64 i = 0; i < RING * 2; ++i) ring[i] = 0;
    for (u64 i = 0; i < PIECES; ++i) pieces[i] = {ring_seen + i * RING * 4 / PIECES, RING * 4 / PIECES, 0};
    asm volatile("wbinvd");

    stream = 0x80 + (get<u16>(0) >> 8 & 15) * 0x20;         // the outputs come after the inputs
    set<u32>(stream, 1);
    if (!await([] { return get<u32>(stream) & 1; })) return false;
    set<u32>(stream, 0);
    if (!await([] { return !(get<u32>(stream) & 1); })) return false;
    set<u32>(stream + 0x18, static_cast<u32>(pieces_seen));
    set<u32>(stream + 0x1c, static_cast<u32>(pieces_seen >> 32));
    set<u32>(stream + 8, RING * 4);
    set<u16>(stream + 0x0c, PIECES - 1);
    set<u16>(stream + 0x12, FORMAT);
    played = last = 0;
    written = LEAD;
    for (Voice &v : voices) v = {};
    set<u32>(stream, STREAM << 20 | 2);
    return true;
}

void sound_off() {
    if (timer) { firmware->boot->close_event(timer); timer = nullptr; }
    if (!chip) return;
    if (stream) { set<u32>(stream, 0); await([] { return !(get<u32>(stream) & 2); }); stream = 0; }
    if (mapping) { chip->unmap(chip, mapping); mapping = nullptr; }
    if (room) { chip->free(chip, room_pages, room); room = nullptr; }
    chip = nullptr;
}

bool sound_on() {
    if (chip) return true;
    static const efi_guid pci = PCI_GUID;
    efi_handle *cards;
    u64 n = 0;
    story_at = 0;
    if (EFI_ERROR(firmware->boot->locate_handles(2, &pci, nullptr, &n, &cards))) { story("no cards"); return false; }
    for (u64 i = 0; i < n; ++i) {
        u32 kind = 0;
        if (EFI_ERROR(firmware->boot->handle_protocol(cards[i], &pci, reinterpret_cast<void **>(&chip)))
            || EFI_ERROR(chip->read_config(chip, AS_32, 8, 1, &kind)) || kind >> 16 != 0x403) { chip = nullptr; continue; }
        chip->attributes(chip, 2, 0x600, nullptr);
        u8 traffic = 0;                             // class 0, which sees what is in the caches
        chip->read_config(chip, AS_8, 0x44, 1, &traffic);
        traffic &= static_cast<u8>(~7);
        chip->write_config(chip, AS_8, 0x44, 1, &traffic);
        set<u32>(8, 0);
        await([] { return !(get<u32>(8) & 1); });
        firmware->boot->stall(200);
        set<u32>(8, 1);
        if (!await([] { return get<u32>(8) & 1; })) { chip = nullptr; continue; }
        firmware->boot->stall(2000);
        const u32 present = get<u16>(0x0e);
        for (u32 c = 0; c < 15; ++c) {
            if (!(present >> c & 1)) continue;
            story(know(c, 0, 0), 8);
            if (!use_codec(c)) { story(" (no jacks) "); continue; }
            if (!start_ring()) { story(", but the stream does not start"); sound_off(); return false; }
            if (EFI_ERROR(firmware->boot->create_event(0x80000200, 8, reinterpret_cast<void *>(on_timer), nullptr, &timer))) timer = nullptr;
            else firmware->boot->set_timer(timer, 1, 200000);       // 20 ms
            return true;
        }
        chip = nullptr;
    }
    story("no analogue output");
    return false;
}
