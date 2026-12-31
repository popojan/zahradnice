// The Terminal of the engine on the framebuffer and the keyboard of the firmware.
// What is on it, src/cells.cpp knows; here only changed cells are painted.
#include "firmware.h"
#include "../src/terminal.h"
#include <algorithm>

#include "font.inc"         // GLYPHS, sorted: code, 16 or 32 bytes of rows, wide or not

static efi_graphics *graphics;
static u32 scale = 1, left, top;
static std::vector<u32> strip;
static efi_event alarm;

// Every mode is said to suit the monitor, so take a larger one if this is small.
static void choose_mode() {
    static const efi_guid name = GRAPHICS_GUID;
    if (EFI_ERROR(firmware->boot->locate_protocol(&name, nullptr, reinterpret_cast<void **>(&graphics)))) {
        graphics = nullptr;
        return;
    }
    u32 best = graphics->mode->current;
    u64 most = 0;
    if (graphics->mode->info->width < 1024)
        for (u32 i = 0; i < graphics->mode->modes; ++i) {
            efi_graphics_info *info;
            u64 size;
            if (EFI_ERROR(graphics->query(graphics, i, &size, &info))) continue;
            const u64 area = static_cast<u64>(info->width) * info->height;
            if (area > most) { most = area; best = i; }
        }
    if (best != graphics->mode->current) graphics->set(graphics, best);
}

void Terminal::open() {
    if (!graphics) choose_mode();
    if (!alarm) firmware->boot->create_event(0x80000000, 4, nullptr, nullptr, &alarm);
    firmware->out->enable_cursor(firmware->out, 0);
    measure();
}

void Terminal::close() {
    if (graphics) firmware->out->clear(firmware->out);
}

void Terminal::measure() {
    if (!graphics) { resize(24, 80); return; }
    const u32 width = graphics->mode->info->width, height = graphics->mode->info->height;
    while (width / (8 * (scale + 1)) >= 100 && height / (16 * (scale + 1)) >= 30) ++scale;
    resize(static_cast<int>(height / (16 * scale)), static_cast<int>(width / (8 * scale)));
    left = (width - cols_ * 8 * scale) / 2;
    top = (height - rows_ * 16 * scale) / 2;
    strip.resize(static_cast<size_t>(width) * 16 * scale);
    stale = true;
}

static const Glyph *glyph_of(wchar_t ch) {
    const Glyph *end = GLYPHS + sizeof(GLYPHS) / sizeof(*GLYPHS);
    const Glyph *g = std::lower_bound(GLYPHS, end, ch, [](const Glyph &a, wchar_t c) { return a.code < static_cast<u32>(c); });
    return g != end && g->code == static_cast<u32>(ch) ? g : ch == 0xFFFD ? GLYPHS : glyph_of(0xFFFD);
}

static u32 colour(int c, bool bold, bool dim) {
    static const u32 plain[] = {0x000000, 0xcc2222, 0x22aa33, 0xbb8811, 0x3366cc, 0xaa44aa, 0x22a0a8, 0xcccccc};
    static const u32 bright[] = {0x666666, 0xff5555, 0x55ee66, 0xffdd44, 0x6699ff, 0xee77ee, 0x55eeee, 0xffffff};
    const u32 x = (bold ? bright : plain)[c & 7];
    return dim ? (x >> 1) & 0x7f7f7f : x;
}

// A glyph is drawn 16 pixels wide or 8; what does not fit its cells is squeezed,
// and squeezed less on a screen that has the pixels.
static void draw(u32 *to, u32 stride, wchar_t ch, u32 cells, u32 fore, u32 back) {
    const Glyph *g = glyph_of(ch);
    const u32 wide = g->wide ? 16 : 8, width = cells * 8 * scale;
    const u8 *rows = BITS + g->at;
    for (u32 y = 0; y < 16; ++y) {
        const u32 bits = g->wide ? static_cast<u32>(rows[2 * y] << 8 | rows[2 * y + 1]) : rows[y];
        u32 *line = to + static_cast<size_t>(y) * scale * stride;
        for (u32 x = 0; x < width; ++x) {
            const u32 a = x * wide / width, b = std::max(a + 1, (x + 1) * wide / width);
            bool on = false;
            for (u32 i = a; i < b; ++i) on |= bits >> (wide - 1 - i) & 1;
            line[x] = on ? fore : back;
        }
        for (u32 k = 1; k < scale; ++k) std::copy(line, line + width, line + static_cast<size_t>(k) * stride);
    }
}

void Terminal::show() {
    if (!graphics) return;
    if (stale) {
        u32 black = 0;
        graphics->blt(graphics, &black, BLT_FILL, 0, 0, 0, 0, graphics->mode->info->width, graphics->mode->info->height, 0);
        std::fill(have.begin(), have.end(), UNKNOWN);
        stale = false;
    }
    const u32 stride = graphics->mode->info->width, w = 8 * scale;
    std::vector<Cell> row(cols_);
    for (int r = 0; r < rows_; ++r) {
        lay_row(r, row);
        Cell *old = &have[static_cast<size_t>(r) * cols_];
        int first = cols_, last = -1;
        for (int c = 0; c < cols_; ++c) {
            if (row[c] == old[c]) continue;
            first = std::min(first, c && !row[c].ch ? c - 1 : c);
            last = std::max(last, c + 1 < cols_ && !row[c + 1].ch ? c + 1 : c);
        }
        if (last < 0) continue;
        std::copy(row.begin(), row.end(), old);
        for (int c = first; c <= last; ++c) {
            const Cell &cell = row[c];
            if (!cell.ch) continue;                 // came with its left half
            const Pair p = cell.slot > 0 && static_cast<size_t>(cell.slot) < pairs.size() ? pairs[cell.slot] : Pair{7, 0};
            draw(strip.data() + static_cast<size_t>(c - first) * w, stride, cell.ch,
                 c + 1 < cols_ && !row[c + 1].ch ? 2 : 1,
                 colour(p.fore, cell.attrs & zg::ATTR_BOLD, cell.attrs & zg::ATTR_DIM), colour(p.back, false, false));
        }
        graphics->blt(graphics, strip.data(), BLT_TO_SCREEN, 0, 0, left + first * w, top + static_cast<u32>(r) * 16 * scale,
                      static_cast<u64>(last - first + 1) * w, 16 * scale, static_cast<u64>(stride) * 4);
    }
}

void Terminal::listen_mouse(bool, bool) {}          // not yet

int Terminal::key(int ms) {
    efi_text_in *in = firmware->in;
    efi_key k;
    if (EFI_ERROR(in->read_key(in, &k))) {
        if (!ms) return NONE;
        efi_event events[] = {in->wait_for_key, alarm};
        if (ms > 0) firmware->boot->set_timer(alarm, 2, static_cast<u64>(ms) * 10000);
        u64 which = 0;
        firmware->boot->wait_for_event(ms > 0 ? 2 : 1, events, &which);
        if (which || EFI_ERROR(in->read_key(in, &k))) return NONE;
    }
    if (k.ch) return k.ch == '\r' ? '\n' : k.ch == 8 ? BACKSPACE : k.ch;
    switch (k.scan) {
        case SCAN_UP: return UP;
        case SCAN_DOWN: return DOWN;
        case SCAN_RIGHT: return RIGHT;
        case SCAN_LEFT: return LEFT;
        case 5: return HOME;
        case 6: return END;
        case 7: return INS;
        case 8: return DEL;
        case 9: return PAGE_UP;
        case 10: return PAGE_DOWN;
        case SCAN_ESC: return 27;
    }
    return k.scan > 10 && k.scan < 23 ? F0 + k.scan - 10 : NONE;
}
