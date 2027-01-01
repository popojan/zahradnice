// The Terminal of the engine on the framebuffer and the keyboard of the firmware.
// What is on it, src/cells.cpp knows; here only changed cells are painted.
#include "firmware.h"
#include "../src/terminal.h"
#include "../src/wide_io.h"
#include <algorithm>

#include "font.inc"         // GLYPHS, sorted: code, 16 or 32 bytes of rows, wide or not

static efi_graphics *graphics;
efi_graphics *own_screen;
static u32 scale = 1, left, top;
static std::vector<u32> strip;
static efi_event alarm;

// Every mode is said to suit the monitor, so take a larger one if this is small.
static void choose_mode() {
    if (own_screen) { graphics = own_screen; return; }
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
    use_screen(graphics);
    const u32 width = graphics->mode->info->width, height = graphics->mode->info->height;
    while (width / (8 * (scale + 1)) >= 110 && height / (16 * (scale + 1)) >= 30) ++scale;
    resize(static_cast<int>(height / (16 * scale)), static_cast<int>(width / (8 * scale)));
    left = (width - cols_ * 8 * scale) / 2;
    top = (height - rows_ * 16 * scale) / 2;
    strip.resize(static_cast<size_t>(width) * 16 * scale);
    stale = true;
}

// Built in is what programs use; all the rest of Unicode's first plane is in a
// file, read when it is first asked for.
static const Glyph *rare_glyph(wchar_t ch, const u8 *&bits) {
    static std::string all;
    static bool read;
    static Glyph found;
    if (!read) { read = true; read_file("font.bin", all); }
    if (all.size() < 4) return nullptr;
    const u32 *words = reinterpret_cast<const u32 *>(all.data()), n = words[0];
    if (all.size() < 4 + 8ull * n) return nullptr;
    u32 lo = 0, hi = n;
    while (lo < hi) { const u32 mid = (lo + hi) / 2; if (words[1 + 2 * mid] < static_cast<u32>(ch)) lo = mid + 1; else hi = mid; }
    if (lo == n || words[1 + 2 * lo] != static_cast<u32>(ch)) return nullptr;
    const u32 at = words[2 + 2 * lo];
    found.code = static_cast<u32>(ch);
    found.at = at & 0x7fffffff;
    found.wide = at >> 31;
    bits = reinterpret_cast<const u8 *>(all.data()) + 4 + 8ull * n;
    return &found;
}

static const Glyph *glyph_of(wchar_t ch, const u8 *&bits) {
    bits = BITS;
    const Glyph *end = GLYPHS + sizeof(GLYPHS) / sizeof(*GLYPHS);
    const Glyph *g = std::lower_bound(GLYPHS, end, ch, [](const Glyph &a, wchar_t c) { return a.code < static_cast<u32>(c); });
    if (g != end && g->code == static_cast<u32>(ch)) return g;
    if (ch == 0xFFFD) return GLYPHS;
    const Glyph *rare = rare_glyph(ch, bits);
    return rare ? rare : glyph_of(0xFFFD, bits);
}

static bool is_blank(wchar_t ch) {
    const u8 *bits;
    const Glyph *g = glyph_of(ch, bits);
    return !g->wide && std::all_of(bits + g->at, bits + g->at + 16, [](u8 b) { return !b; });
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
    const u8 *all;
    const Glyph *g = glyph_of(ch, all);
    const u32 wide = g->wide ? 16 : 8, width = cells * 8 * scale;
    const u8 *rows = all + g->at;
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

// The mouse is an arrow whose tip is at the pixel it points to. To programs it is
// the cell of that pixel.
static bool pointing;
static int pointer_r, pointer_c;
static long mouse_x, mouse_y;                       // in pixels; a count of the mouse is one
// The part of it that lies on a strip of `width` pixels and one row of cells.
static void draw_arrow(u32 *to, u32 stride, long x0, long y0, long width) {
    static const u8 white[] = {0, 64, 96, 112, 120, 124, 126, 124, 120, 88, 12, 12, 0, 0, 0, 0};
    static const u8 black[] = {192, 160, 144, 136, 132, 130, 129, 130, 132, 164, 210, 18, 14, 0, 0, 0};
    for (long y = 0; y < 16 * static_cast<long>(scale); ++y)
        for (long x = 0; x < 8 * static_cast<long>(scale); ++x) {
            const long px = mouse_x + x - x0, py = mouse_y + y - y0;
            if (px < 0 || py < 0 || px >= width || py >= 16 * static_cast<long>(scale)) continue;
            const u8 bit = static_cast<u8>(128 >> (x / scale));
            if (white[y / scale] & bit) to[py * stride + px] = 0xffffff;
            else if (black[y / scale] & bit) to[py * stride + px] = 0;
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
        // What looks the same is the same: some programs write with several blanks.
        for (int c = 0; c < cols_; ++c)
            if (row[c].ch >= 0x80 && is_blank(row[c].ch)) row[c].ch = L' ';
        // Only what has changed is sent, and what is between, if it is little: the way
        // to a real card is long, and each trip costs, too.
        auto differs = [&](int c) {
            return row[c] != old[c] || (c && !row[c].ch && row[c - 1] != old[c - 1])
                || (c + 1 < cols_ && !row[c + 1].ch && row[c + 1] != old[c + 1]);
        };
        for (int first = 0, last; first < cols_; first = last + 1) {
            last = first;
            if (!differs(first)) continue;
            for (int c = first + 1; c < cols_ && c <= last + 4; ++c) if (differs(c)) last = c;
            if (last + 1 < cols_ && !row[last + 1].ch) ++last;
            for (int c = first; c <= last; ++c) {
                const Cell &cell = row[c];
                if (!cell.ch) continue;             // came with its left half
                const Pair p = cell.slot > 0 && static_cast<size_t>(cell.slot) < pairs.size() ? pairs[cell.slot] : Pair{7, 0};
                draw(strip.data() + static_cast<size_t>(c - first) * w, stride, cell.ch, c + 1 < cols_ && !row[c + 1].ch ? 2 : 1,
                     colour(p.fore, cell.attrs & zg::ATTR_BOLD, cell.attrs & zg::ATTR_DIM), colour(p.back, false, false));
            }
            if (pointing) draw_arrow(strip.data(), stride, static_cast<long>(first) * w, static_cast<long>(r) * 16 * scale, static_cast<long>(last - first + 1) * w);
            paint(strip.data(), stride, left + static_cast<u32>(first) * w, top + static_cast<u32>(r) * 16 * scale,
                  static_cast<u32>(last - first + 1) * w, 16 * scale);
        }
        std::copy(row.begin(), row.end(), old);
    }
}

// --- mouse ---

static std::vector<efi_pointer *> pointers;
static u64 mouse_read;
static int held;                                    // button, or 0

// The console has one that stands for all; to be used only if it is alone.
static void find_pointers() {
    static const efi_guid name = POINTER_GUID;
    efi_handle *handles;
    u64 n = 0;
    if (EFI_ERROR(firmware->boot->locate_handles(2, &name, nullptr, &n, &handles))) return;
    for (u64 i = 0; i < n; ++i) {
        efi_pointer *p;
        if (n > 1 && handles[i] == firmware->in_handle) continue;
        if (!EFI_ERROR(firmware->boot->handle_protocol(handles[i], &name, reinterpret_cast<void **>(&p)))) pointers.push_back(p);
    }
}

void Terminal::listen_mouse(bool buttons, bool drag) {
    if (buttons && !buttons_) {
        if (pointers.empty()) {
            find_pointers();
            mouse_x = cols_ * 8 * scale / 2;
            mouse_y = rows_ * 16 * scale / 2;
        }
        efi_motion old;                             // from before anybody cared
        for (efi_pointer *p : pointers) p->state(p, &old);
        held = 0;
    }
    buttons_ = buttons;
    drag_ = drag;
    pointing = buttons && !pointers.empty();
    pointer_r = static_cast<int>(mouse_y / (16 * scale));
    pointer_c = static_cast<int>(mouse_x / (8 * scale));
    stale = true;
}

// The cells the arrow lies on, at most two by two.
static void touch(const Terminal &t, std::vector<size_t> &touched) {
    for (int r = pointer_r; r < std::min(pointer_r + 2, t.rows()); ++r)
        for (int c = pointer_c; c < std::min(pointer_c + 2, t.cols()); ++c)
            touched.push_back(static_cast<size_t>(r) * t.cols() + c);
}

static void tell_mouse(Terminal &t, bool drag, std::vector<size_t> &touched) {
    for (efi_pointer *p : pointers) {
        efi_motion m = {};
        if (EFI_ERROR(p->state(p, &m))) continue;
        const long old_x = mouse_x, old_y = mouse_y;
        mouse_x = std::clamp<long>(mouse_x + m.x, 0, t.cols() * 8 * scale - 1);
        mouse_y = std::clamp<long>(mouse_y + m.y, 0, t.rows() * 16 * scale - 1);
        const int r = static_cast<int>(mouse_y / (16 * scale)), c = static_cast<int>(mouse_x / (8 * scale));
        const bool moved = r != pointer_r || c != pointer_c;
        if (mouse_x != old_x || mouse_y != old_y) {
            touch(t, touched);
            pointer_r = r;
            pointer_c = c;
            touch(t, touched);
        }
        // As xterm has it: motion is told while a button is down.
        if (moved && held && drag) t.mouse.push_back({Terminal::MouseEvent::MOVE, held, r, c});
        const int now = m.left ? 1 : m.right ? 3 : 0;
        if (now != held) {
            if (held) t.mouse.push_back({Terminal::MouseEvent::RELEASE, held, r, c});
            if (now) t.mouse.push_back({Terminal::MouseEvent::PRESS, now, r, c});
            held = now;
        }
        if (m.z) t.mouse.push_back({Terminal::MouseEvent::PRESS, m.z > 0 ? 4 : 5, r, c});
    }
}

// The firmware knows an American keyboard only. Ctrl-K turns it into a Czech one
// (QWERTZ) and back: rules are written with the signs of the one, comments with the
// letters of the other. What a key means there, by what it means here:
static bool czech;
static wchar_t dead;                                // an accent waiting for its letter
static wchar_t in_czech(wchar_t c) {
    static const wchar_t here[]  = L"`1234567890-=[];'/yz~!@#$%^&*()_+{}:\"<>?YZ";
    static const wchar_t there[] = L";+ěščřžýáíé=´ú)ů§-zy°1234567890%ˇ/(\"!?:_ZY";
    static const wchar_t plain[]  = L"aeiouyAEIOUYcdenrstzCDENRSTZ";
    static const wchar_t marked[] = L"áéíóúýÁÉÍÓÚÝčďěňřšťžČĎĚŇŘŠŤŽ";
    for (int i = 0; here[i]; ++i) if (here[i] == c) { c = there[i]; break; }
    if (!dead) {
        if (c != L'´' && c != L'ˇ') return c;
        dead = c;
        return 0;
    }
    const int from = dead == L'´' ? 0 : 12, to = dead == L'´' ? 12 : 28;
    dead = 0;
    for (int i = from; i < to; ++i) if (plain[i] == c) return marked[i];
    return c;
}

// Ctrl-U and up to four hexadecimal digits are the character of that code. They
// are told at the top right, over what is there, and are no keys to anybody else.
wchar_t Terminal::ask_code() {
    const int at = cols_ - 8;
    const std::vector<Cell> under(want.begin() + at, want.begin() + cols_);
    wchar_t code = 0;
    int digits = 0;
    for (bool done = false; !done;) {
        std::wstring s = L" U+";
        for (int i = digits; i--;) s += L"0123456789ABCDEF"[code >> (4 * i) & 15];
        print(0, at, s + std::wstring(8 - s.size(), L' '));
        show();
        efi_key k;
        u64 which;
        while (EFI_ERROR(firmware->in->read_key(firmware->in, &k))) firmware->boot->wait_for_event(1, &firmware->in->wait_for_key, &which);
        const int c = k.ch | 32;
        const int d = k.ch >= '0' && k.ch <= '9' ? k.ch - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (d >= 0) { code = code << 4 | d; done = ++digits == 4; }
        else if (k.ch == 8 && digits) { code >>= 4; --digits; }
        else { if (k.scan == SCAN_ESC) code = 0; done = true; }
    }
    std::copy(under.begin(), under.end(), want.begin() + at);
    show();
    return code >= L' ' && (code < 0xD800 || code > 0xDFFF) ? code : 0;
}

int Terminal::key(int ms) {
    efi_text_in *in = firmware->in;
    efi_key k;
    const u64 deadline = ms > 0 ? microseconds() + static_cast<u64>(ms) * 1000 : 0;
    while (EFI_ERROR(in->read_key(in, &k))) {
        const u64 now = pointing || ms > 0 ? microseconds() : 0;
        if (pointing && now - mouse_read >= 5000) {
            mouse_read = now;
            std::vector<size_t> touched;
            tell_mouse(*this, drag_, touched);
            for (const size_t at : touched) have[at] = UNKNOWN;
            if (!touched.empty()) show();
            if (!mouse.empty()) return MOUSE;
        }
        if (!ms || (ms > 0 && now >= deadline)) return NONE;
        // The mouse is asked, for not every firmware says when it moved.
        u64 wait = ms > 0 ? deadline - now : 0;
        if (pointing && (!wait || wait > 10000)) wait = 10000;
        efi_event events[] = {in->wait_for_key, alarm};
        if (wait) firmware->boot->set_timer(alarm, 2, wait * 10);
        u64 which;
        firmware->boot->wait_for_event(wait ? 2 : 1, events, &which);
    }
    if (k.ch == 21) {
        const wchar_t c = ask_code();
        return c ? typed(c) : NONE;
    }
    if (k.ch == 11) {
        czech = !czech;
        dead = 0;
        print(0, cols_ - 4, czech ? L" CZ " : L" US ");
        show();
        return NONE;
    }
    if (k.ch >= L' ' && czech) {
        const wchar_t c = in_czech(k.ch);
        return c ? typed(c) : NONE;
    }
    if (k.ch) return k.ch == '\r' ? ENTER : k.ch == 8 ? BACKSPACE : typed(k.ch);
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
