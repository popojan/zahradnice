#include "terminal.h"
#include <algorithm>
#include <cwchar>

// What is on the terminal; how it gets there is in terminal.cpp, or in boot/.

int Terminal::width_of(wchar_t ch) { return ch < 0x80 ? 1 : std::max(1, wcwidth(ch)); }

void Terminal::set(int r, int c, wchar_t ch, int slot, int attrs) {
    if (r < 0 || c < 0 || r >= rows_ || c >= cols_) return;
    if (!ch) ch = L' ';
    if (ch < 0x20 || ch == 0x7f) ch = L'?';
    want[static_cast<size_t>(r) * cols_ + c] = {ch, static_cast<short>(slot), static_cast<short>(attrs)};
}

void Terminal::put(int r, int c, wchar_t ch, int color_slot, int attrs) {
    r += offset_row;
    c += offset_col;
    if (r < window.top || c < window.left || r - window.top >= window.rows || c - window.left >= window.cols) return;
    set(r, c, ch, color_slot, attrs);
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

void Terminal::resize(int rows, int cols) {
    std::vector<Cell> fresh(static_cast<size_t>(rows) * cols, BLANK);
    for (int r = 0; r < std::min(rows_, rows); ++r)
        for (int c = 0; c < std::min(cols_, cols); ++c)
            fresh[static_cast<size_t>(r) * cols + c] = want[static_cast<size_t>(r) * cols_ + c];
    rows_ = rows;
    cols_ = cols;
    want.swap(fresh);
    have.assign(want.size(), UNKNOWN);
}

// Row `r` as it is seen, column by column.
void Terminal::lay_row(int r, std::vector<Cell>& row) const {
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
}
