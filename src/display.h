#pragma once

#include <cwchar>

namespace zg {
    enum Attr : int {
        ATTR_BOLD = 1 << 0,
        ATTR_DIM  = 1 << 1,
    };

    // Keys without a character have the numbers of curses, and programs name them
    // by the letters of those numbers: arrows, Home, Backspace, F1 to F12, Del, Ins,
    // pages, Enter, Shift-Tab, End, and what is no key at all.
    inline bool is_named_key(wchar_t c) {
        return (c >= 0x102 && c <= 0x114) || c == 0x14A || c == 0x14B || c == 0x152 || c == 0x153
            || c == 0x157 || c == 0x161 || c == 0x168 || c == 0x199 || c == 0x19A;
    }
}

class Display {
public:
    virtual ~Display() = default;

    virtual void put(int r, int c, wchar_t ch, int color_slot, int attrs) = 0;

    virtual void register_pair(int slot, char fore, char back) {}

    virtual void set_offset(int dr, int dc) {}

    // put() draws nowhere else, in cells of the display.
    virtual void set_window(int top, int left, int rows, int cols) {}

    virtual void clear() {}
};
