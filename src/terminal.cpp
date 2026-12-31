#include "terminal.h"
#include "wide_io.h"
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cwchar>
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

static termios cooked;
static volatile std::sig_atomic_t disturbed = 0;      // resized, or stopped and continued

void Terminal::open() {
    tcgetattr(STDIN_FILENO, &cooked);
    struct sigaction sa = {};                         // no SA_RESTART: the wait must end
    sa.sa_handler = [](int) { disturbed = 1; };
    sigaction(SIGWINCH, &sa, nullptr);
    sigaction(SIGCONT, &sa, nullptr);
    enter();
    measure();
}

void Terminal::enter() {
    termios raw = cooked;
    cfmakeraw(&raw);
    raw.c_iflag |= cooked.c_iflag & ICRNL;            // Enter stays \n
    tcsetattr(STDIN_FILENO, TCSANOW, &raw);
    // Another screen, no cursor, plain arrows.
    send("\033[?1049h\033[?25l\033[?1l\033>");
    const bool drag = drag_;
    if (buttons_) { buttons_ = drag_ = false; listen_mouse(true, drag); }
    stale = true;
}

void Terminal::close() {
    listen_mouse(false, false);
    send("\033[0m\033[?25h\033[?1049l");
    tcsetattr(STDIN_FILENO, TCSADRAIN, &cooked);
}

void Terminal::measure() {
    winsize ws = {};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) != 0 || !ws.ws_row || !ws.ws_col) {
        ws.ws_row = 24;
        ws.ws_col = 80;
    }
    std::vector<Cell> fresh(static_cast<size_t>(ws.ws_row) * ws.ws_col, BLANK);
    for (int r = 0; r < std::min<int>(rows_, ws.ws_row); ++r)
        for (int c = 0; c < std::min<int>(cols_, ws.ws_col); ++c)
            fresh[static_cast<size_t>(r) * ws.ws_col + c] = want[static_cast<size_t>(r) * cols_ + c];
    rows_ = ws.ws_row;
    cols_ = ws.ws_col;
    want.swap(fresh);
    have.assign(want.size(), UNKNOWN);
    stale = true;
}

void Terminal::send(const std::string& s) {
    for (size_t at = 0; at < s.size();) {
        const ssize_t n = write(STDOUT_FILENO, s.data() + at, s.size() - at);
        if (n > 0) at += n;
        else if (errno == EAGAIN) { pollfd p = {STDOUT_FILENO, POLLOUT, 0}; poll(&p, 1, 100); }
        else if (errno != EINTR) return;
    }
}

static int width_of(wchar_t ch) { return ch < 0x80 ? 1 : std::max(1, wcwidth(ch)); }

void Terminal::set(int r, int c, wchar_t ch, int slot, int attrs) {
    if (r < 0 || c < 0 || r >= rows_ || c >= cols_) return;
    if (!ch) ch = L' ';
    if (ch < 0x20 || ch == 0x7f) ch = L'?';
    want[static_cast<size_t>(r) * cols_ + c] = {ch, static_cast<short>(slot), static_cast<short>(attrs)};
}

void Terminal::put(int r, int c, wchar_t ch, int color_slot, int attrs) {
    set(r + offset_row, c + offset_col, ch, color_slot, attrs);
}

void Terminal::register_pair(int slot, char fore, char back) {
    if (slot < 0) return;
    if (static_cast<size_t>(slot) >= pairs.size()) pairs.resize(slot + 1, {7, 0});
    pairs[slot] = {fore, back};
}

void Terminal::clear() {
    std::fill(want.begin(), want.end(), BLANK);
}

void Terminal::print(int r, int c, const std::wstring& s) {
    for (const wchar_t ch : s) {
        set(r, c, ch, 0, 0);
        c += width_of(ch);
    }
}

std::wstring Terminal::line(int r, int c, int n) const {
    std::wstring s;
    for (int i = c; i < std::min(c + n, cols_); ++i)
        s += want[static_cast<size_t>(r) * cols_ + i].ch;
    s.resize(s.find_last_not_of(L' ') + 1);
    return s;
}

void Terminal::show() {
    std::string out;
    if (stale) {
        out = "\033[0;37;40m\033[2J";
        std::fill(have.begin(), have.end(), UNKNOWN);  // not every terminal clears in colour
        stale = false;
    }
    int slot = -1, attrs = -1;
    std::vector<Cell> row(cols_);
    for (int r = 0; r < rows_; ++r) {
        // A cell holds one character, wide or not: each stands in its own column,
        // or after its neighbour, if that one is wide. A blank under it is not seen.
        for (int c = 0, end = 0; c < cols_; ++c) {
            const Cell& cell = want[static_cast<size_t>(r) * cols_ + c];
            if (c < end && cell.ch == L' ') continue;
            const int at = std::max(c, end), width = width_of(cell.ch);
            end = at + width;
            if (end > cols_) { if (at < cols_) row[at] = BLANK; break; }
            row[at] = cell;
            if (width > 1) row[at + 1] = {0, cell.slot, cell.attrs};
        }
        int cursor = -1;                              // its column, if known
        for (int c = 0; c < cols_; ++c) {
            Cell& old = have[static_cast<size_t>(r) * cols_ + c];
            const Cell cell = row[c];
            if (cell == old) continue;
            old = cell;
            if (!cell.ch) continue;                   // came with its left half
            if (cursor != c)
                out += "\033[" + std::to_string(r + 1) + ";" + std::to_string(c + 1) + "H";
            if (cell.slot != slot || cell.attrs != attrs) {
                slot = cell.slot;
                attrs = cell.attrs;
                out += "\033[0";
                if (attrs & zg::ATTR_BOLD) out += ";1";
                if (attrs & zg::ATTR_DIM) out += ";2";
                // White on black unless told otherwise, on a light terminal too.
                const Pair p = slot > 0 && static_cast<size_t>(slot) < pairs.size() ? pairs[slot] : Pair{7, 0};
                out += {';', '3', static_cast<char>('0' + p.fore), ';', '4', static_cast<char>('0' + p.back), 'm'};
            }
            if (cell.ch >= 0x80 && wcwidth(cell.ch) == 0) out += ' ';     // a mark needs something to sit on
            out += to_utf8(std::wstring(1, cell.ch));
            // Terminals disagree on what is wide, and none has moved on past the edge.
            cursor = width_of(cell.ch) == 1 && c + 1 < cols_ ? c + 1 : -1;
            if (width_of(cell.ch) > 1) have[static_cast<size_t>(r) * cols_ + c + 1] = UNKNOWN;
        }
    }
    // Whole or not at all; a terminal that does not know this mode ignores it.
    if (!out.empty()) send("\033[?2026h" + out + "\033[?2026l");
}

void Terminal::listen_mouse(bool buttons, bool drag) {
    if (drag_ && !drag) send("\033[?1002l");
    if (buttons_ && !buttons) send("\033[?1000;1006l");
    if (buttons) send("\033[?1000;1006h");
    if (drag) send("\033[?1002h");                    // last: 1000 would end it
    buttons_ = buttons;
    drag_ = drag;
}

bool Terminal::more(int ms) {
    if (!in.empty()) return true;
    pollfd p = {STDIN_FILENO, POLLIN, 0};
    if (poll(&p, ended ? 0 : 1, ms) <= 0 || ended) return false;
    char buffer[256];
    const ssize_t n = read(STDIN_FILENO, buffer, sizeof(buffer));
    if (n > 0) in.assign(buffer, n);
    else if (n == 0 || errno != EINTR) ended = true;  // go on without keys
    return !in.empty();
}

int Terminal::key(int ms) {
    if (disturbed) {
        disturbed = 0;
        enter();
        measure();
        show();
        return RESIZE;
    }
    if (!more(ms)) return NONE;
    const unsigned char b = in[0];
    in.erase(0, 1);
    if (b == 27) return escape();
    if (b < 0x80) return b == 127 ? BACKSPACE : b;
    std::string s(1, static_cast<char>(b));
    for (int n = b >= 0xF0 ? 3 : b >= 0xE0 ? 2 : 1; n && more(50) && (in[0] & 0xC0) == 0x80; --n) {
        s += in[0];
        in.erase(0, 1);
    }
    return static_cast<int>(from_utf8(s)[0]);
}

// After ESC: nothing, for the key itself, or the rest of a sequence. An unknown
// one is swallowed, or its ESC would quit.
int Terminal::escape() {
    if (!more(50) || (in[0] != '[' && in[0] != 'O')) return 27;
    const bool csi = in[0] == '[';
    in.erase(0, 1);
    if (!more(50)) return NONE;                       // Alt with a bracket
    if (csi && in[0] == '[') {                        // F1 to F5 of the Linux console
        in.erase(0, 1);
        if (!more(50)) return NONE;
        const int f = in[0] - 'A';
        in.erase(0, 1);
        return f >= 0 && f < 5 ? F0 + 1 + f : NONE;
    }
    const bool sgr = csi && in[0] == '<';
    int arg[3] = {0, 0, 0}, n = 0;
    char last = 0;
    while (more(50)) {
        last = in[0];
        in.erase(0, 1);
        if (last >= '0' && last <= '9') { if (n < 3 && arg[n] < 100000) arg[n] = arg[n] * 10 + last - '0'; }
        else if (last == ';') ++n;
        else if (last >= '@' && last <= '~') break;
    }
    if (sgr) {
        const int code = arg[0] & ~(4 | 8 | 16);      // shift, alt, ctrl
        MouseEvent e = {MouseEvent::PRESS, (code & 3) + 1, arg[2] - 1, arg[1] - 1};
        if (last == 'm') e.kind = MouseEvent::RELEASE;
        else if (code & 32) e.kind = MouseEvent::MOVE;
        if (code >= 64) e.button += 3;
        if (code >= 66) return NONE;                  // sideways, and buttons beyond
        mouse.push_back(e);
        return MOUSE;
    }
    switch (last) {
        case 'A': return UP;
        case 'B': return DOWN;
        case 'C': return RIGHT;
        case 'D': return LEFT;
        case 'H': return HOME;
        case 'F': return END;
        case 'Z': return BACK_TAB;
        case 'P': case 'Q': case 'R': case 'S': return F0 + 1 + last - 'P';
        case '~': break;
        default: return NONE;
    }
    switch (arg[0]) {
        case 1: case 7: return HOME;
        case 2: return INS;
        case 3: return DEL;
        case 4: case 8: return END;
        case 5: return PAGE_UP;
        case 6: return PAGE_DOWN;
    }
    // 11-15, 17-21, 23, 24: F1 to F12
    const int f = arg[0] - 10 - (arg[0] > 16) - (arg[0] > 22);
    return arg[0] > 10 && arg[0] < 25 && arg[0] != 16 && arg[0] != 22 ? F0 + f : NONE;
}
