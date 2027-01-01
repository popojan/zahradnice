#include "picture.h"
#include "wide_io.h"
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <sys/stat.h>
#include <unistd.h>

namespace {

const Derivation::G BLANK = {L' ', 7, 0, 0, 0};

bool same(const Derivation::G& a, const Derivation::G& b) {
    return a.c == b.c && a.back == b.back && (a.c == L' ' ||
        (a.fore == b.fore && (a.fore_attrs | a.back_attrs) == (b.fore_attrs | b.back_attrs)));
}

std::wstring sgr(const Derivation::G& g) {
    const int attrs = g.fore_attrs | g.back_attrs;
    std::wstring s = L"\033[0;3";
    s += static_cast<wchar_t>(L'0' + g.fore);
    s += L";4";
    s += static_cast<wchar_t>(L'0' + g.back);
    if (attrs & zg::ATTR_BOLD) s += L";1";
    if (attrs & zg::ATTR_DIM) s += L";2";
    return s + L"m";
}

std::wstring widen(const std::string& s) {
    std::wstring out(s.size() + 1, 0);
    const size_t n = std::mbstowcs(&out[0], s.c_str(), out.size());
    out.resize(n == static_cast<size_t>(-1) ? 0 : n);
    return out;
}

std::string narrow(const std::wstring& s) {
    std::string out(s.size() * 4 + 1, 0);
    const size_t n = std::wcstombs(&out[0], s.c_str(), out.size());
    out.resize(n == static_cast<size_t>(-1) ? 0 : n);
    return out;
}

}

using namespace zg;

static void make_folders(const std::string& path) {
    for (size_t at = 1; (at = path.find('/', at)) != std::string::npos; ++at) mkdir(path.substr(0, at).c_str(), 0777);
}

bool zg::write_whole(const std::string& path, const std::string& data) {
    make_folders(path);
    return write_file(path + ".part", data) && std::rename((path + ".part").c_str(), path.c_str()) == 0;
}

std::string zg::text_of(const Derivation& w) {
    const int rows = w.get_viewport_rows(), cols = w.get_viewport_cols();
    std::wstring text, line;
    size_t end = 0;
    for (int r = 1; r < rows; ++r) {
        line.clear();
        for (int c = 0; c < cols; ++c) line += w.beneath(r * cols + c);
        line.resize(line.find_last_not_of(L' ') + 1);
        text += line + L'\n';
        if (!line.empty()) end = text.size();
    }
    return to_utf8(text.substr(0, end));
}

void zg::put_text(const std::string& text, Derivation& w) {
    const int rows = w.get_viewport_rows(), cols = w.get_viewport_cols();
    const std::wstring all = from_utf8(text);
    std::wstring line;
    size_t pos = 0;
    for (int r = 1; r < rows && next_line(all, pos, line); ++r)
        for (int c = 0; c < cols && c < static_cast<int>(line.size()); ++c) {
            const Derivation::G g = {line[c] < L' ' ? L' ' : w.quoted(line[c]), 7, 0, 0, 0};
            w.paint(r * cols + c, g, g);
        }
}

std::pair<int, int> zg::needs(const std::string& text) {
    const std::wstring all = from_utf8(text);
    std::wstring line;
    size_t pos = 0, widest = 0;
    int rows = 1;
    for (; next_line(all, pos, line); ++rows) widest = std::max(widest, line.size());
    return {rows, static_cast<int>(widest)};
}

std::string zg::path_from(const std::string& from, const std::string& to) {
    if (!to.empty() && to[0] == '/') return to;
    size_t same = 0;
    for (size_t i = 0; i < from.size() && i < to.size() && from[i] == to[i]; ++i) if (from[i] == '/') same = i + 1;
    std::string path;
    for (size_t i = same; (i = from.find('/', i)) != std::string::npos; ++i) path += "../";
    return path + to.substr(same);
}

void Picture::take(const Derivation& w) {
    rows = w.get_viewport_rows();
    cols = w.get_viewport_cols();
    steps = w.get_event_step();
    cells.assign(static_cast<size_t>(rows) * cols, {BLANK, BLANK});
    for (size_t i = cols; i < cells.size(); ++i)
        cells[i] = {w.shown(static_cast<int>(i)), w.memory[i]};
}

void Picture::put(Derivation& w) const {
    for (size_t i = cols; i < cells.size(); ++i)
        w.paint(static_cast<int>(i), cells[i].top, cells[i].under);
    w.set_event_step(steps);
}

bool Picture::write(const std::string& path) const {
    const std::string part = path + ".part";
    std::wstring f = L"# zahradnice " + widen(std::to_string(rows) + "x" + std::to_string(cols)
            + " score=" + std::to_string(score) + " steps=" + std::to_string(steps)
            + " moves=" + std::to_string(moves) + (paused ? " paused" : "")
            + (caller.empty() ? "" : " caller=" + caller) + " program=" + program) + L"\n";
    for (int r = 1; r < rows; ++r) {
        std::wstring line, ink;
        size_t end = 0;             // what follows is blank
        auto draw = [&](Derivation::G g) {
            if (g.c == L' ') g = {L' ', 7, g.back, 0, 0};       // has no ink
            const std::wstring s = sgr(g);
            if (s != ink) line += ink = s;
            line += g.c;
        };
        for (int c = 0; c < cols; ++c) {
            const Cell& cell = cells[static_cast<size_t>(r) * cols + c];
            const bool plain = same(cell.top, cell.under);
            if (!plain) {
                draw(cell.under);
                // In the last column a terminal has not moved on yet, and
                // backspace would go one too far.
                line += c + 1 < cols ? L"\b" : L"\033[" + std::to_wstring(cols) + L"G";
            }
            draw(cell.top);
            if (!plain || !same(cell.top, BLANK)) end = line.size();
        }
        line.resize(end);
        f += line + (end ? L"\033[0m\n" : L"\n");
    }
    make_folders(path);
    if (!write_file(part, to_utf8(f))) return false;
    std::rename(path.c_str(), (path + "~").c_str());        // there may be none
    return std::rename(part.c_str(), path.c_str()) == 0;
}

bool Picture::read(const std::string& path) {
    std::string bytes;
    if (!read_file(path, bytes)) return false;
    const std::wstring f = from_utf8(bytes);
    std::wstring line;
    size_t pos = 0;
    if (!next_line(f, pos, line)) return false;
    unsigned long long n = 0;
    if (std::swscanf(line.c_str(), L"# zahradnice %dx%d score=%d steps=%llu moves=%d",
                     &rows, &cols, &score, &n, &moves) != 5
        || rows < 2 || cols < 2 || rows > 10000 || cols > 10000) return false;
    steps = n;
    const size_t at = line.find(L" program=");
    if (at == std::wstring::npos) return false;
    paused = line.rfind(L" paused", at) != std::wstring::npos;
    program = narrow(line.substr(at + 9));
    const size_t by = line.rfind(L" caller=", at);
    caller = by == std::wstring::npos ? "" : narrow(line.substr(by + 8, at - by - 8));

    cells.assign(static_cast<size_t>(rows) * cols, {BLANK, BLANK});
    std::vector<char> hit;
    for (int r = 1; r < rows && next_line(f, pos, line); ++r) {
        Derivation::G ink = BLANK;
        hit.assign(cols, 0);
        int c = 0;
        for (size_t i = 0; i < line.size(); ++i) {
            const wchar_t ch = line[i];
            if (ch == L'\b') { if (c) --c; continue; }
            if (ch == L'\r') { c = 0; continue; }
            if (ch == L'\033' && i + 1 < line.size() && line[i + 1] == L'[') {
                std::vector<int> args(1, 0);
                for (i += 2; i < line.size() && !(line[i] >= L'@' && line[i] <= L'~'); ++i) {
                    if (line[i] == L';') args.push_back(0);
                    else if (line[i] >= L'0' && line[i] <= L'9' && args.back() < 10000)
                        args.back() = args.back() * 10 + (line[i] - L'0');
                }
                if (i >= line.size()) break;
                if (line[i] == L'G') c = args[0] ? args[0] - 1 : 0;
                if (line[i] != L'm') continue;
                for (int a : args) {
                    if (a == 0) ink = BLANK;
                    else if (a == 1) ink.fore_attrs |= zg::ATTR_BOLD;
                    else if (a == 2) ink.fore_attrs |= zg::ATTR_DIM;
                    else if (a >= 30 && a < 38) ink.fore = static_cast<char>(a - 30);
                    else if (a >= 40 && a < 48) ink.back = static_cast<char>(a - 40);
                }
                continue;
            }
            if (c < cols) {
                Cell& cell = cells[static_cast<size_t>(r) * cols + c];
                ink.c = ch;
                cell.under = hit[c] ? cell.top : ink;
                cell.top = ink;
                hit[c] = 1;
            }
            ++c;
        }
    }
    return true;
}

bool zg::load_picture(const std::string& from, const std::string& save,
                      Picture& picture, bool& found) {
    const std::string& path = from.empty() ? save : from;
    found = !path.empty() && picture.read(path);
    if (found || path.empty()) return true;
    if (from.empty() && access(path.c_str(), R_OK) != 0) return true;      // not saved yet
    std::fprintf(stderr, "%s: no picture of a program\n", path.c_str());
    return false;
}
