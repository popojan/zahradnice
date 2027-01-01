#pragma once

#include "display.h"
#include <deque>
#include <string>
#include <vector>

// The terminal, without curses: a buffer of cells of which only differences are
// sent, and keys decoded. For anything that speaks like xterm, in UTF-8.
class Terminal : public Display {
public:
    // What key() returns besides characters. The numbers are those of curses,
    // for programs use some of them as triggers.
    enum Key {
        NONE = -1, DOWN = 0x102, UP, LEFT, RIGHT, HOME, BACKSPACE, F0,
        DEL = 0x14A, INS, PAGE_DOWN = 0x152, PAGE_UP, ENTER = 0x157, END = 0x168, BACK_TAB = 0x161,
        MOUSE = 0x199, RESIZE,
        TEXT = 1 << 24      // added to a letter that has the number of such a key
    };
    struct MouseEvent {
        enum Kind { PRESS, RELEASE, MOVE } kind;
        int button;     // 1 left, 2 middle, 3 right, 4 wheel up, 5 wheel down
        int r, c;
    };

    void open();
    void close();
    int rows() const { return rows_; }
    int cols() const { return cols_; }

    void put(int r, int c, wchar_t ch, int color_slot, int attrs) override;
    void register_pair(int slot, char fore, char back) override;
    void set_offset(int dr, int dc) override { offset_row = dr; offset_col = dc; }
    void set_window(int top, int left, int rows, int cols) override { window = {top, left, rows, cols}; }
    void clear() override;
    void print(int r, int c, const std::wstring& s);
    void blank(int r, int c, int n) { print(r, c, std::wstring(n > 0 ? n : 0, L' ')); }
    std::wstring line(int r, int c, int n) const;     // as drawn, trailing blanks cut
    void show();

    // Wait up to `ms`, or without end if negative.
    int key(int ms);
    std::deque<MouseEvent> mouse;                     // what a MOUSE key stands for
    void listen_mouse(bool buttons, bool drag);

private:
    struct Cell {
        wchar_t ch;                                   // 0: right half of a wide one
        short slot, attrs;
        bool operator==(const Cell& o) const { return ch == o.ch && slot == o.slot && attrs == o.attrs; }
    };
    static constexpr Cell BLANK = {L' ', 0, 0};
    static constexpr Cell UNKNOWN = {L'\1', 0, 0};     // on no screen
    struct Pair { char fore, back; };

    void set(int r, int c, wchar_t ch, int slot, int attrs);
    void resize(int rows, int cols);
    void lay_row(int r, std::vector<Cell>& row) const;
    static int width_of(wchar_t ch);
    static int typed(wchar_t ch) { return zg::is_named_key(ch) ? ch | TEXT : ch; }
    void enter();
    wchar_t ask_code();                               // in boot/ only
    void measure();
    void send(const std::string& s);
    bool more(int ms);                                // is there a byte in `in`, or soon
    int escape();

    int rows_ = 0, cols_ = 0, offset_row = 0, offset_col = 0;
    std::vector<Cell> want, have;
    struct { int top = 0, left = 0, rows = 1 << 30, cols = 1 << 30; } window;
    std::vector<Pair> pairs;
    bool stale = true;                                // nothing is known of the screen
    bool ended = false;                               // no more keys will come
    bool buttons_ = false, drag_ = false;
    std::string in;
};
