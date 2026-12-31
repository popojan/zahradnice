#ifndef WIDE_IO_H
#define WIDE_IO_H

#include <cstdio>
#include <string>

// Files are UTF-8 by definition (GRAMMAR.md), whatever the locale: a data
// format, not a preference of the environment. Hence by hand, and with <cstdio>:
// C++ streams alone are half of a static binary. Neither way can fail, what is
// malformed or out of range becomes U+FFFD.
inline std::string to_utf8(const std::wstring &w) {
    std::string out;
    out.reserve(w.size());
    for (const wchar_t wc : w) {
        unsigned long c = static_cast<unsigned long>(wc);
        if (c >= 0xD800 && (c <= 0xDFFF || c > 0x10FFFF)) c = 0xFFFD;
        if (c < 0x80) { out += static_cast<char>(c); continue; }
        const int more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
        static const unsigned char lead[] = {0, 0xC0, 0xE0, 0xF0};
        out += static_cast<char>(lead[more] | (c >> (6 * more)));
        for (int i = more - 1; i >= 0; --i)
            out += static_cast<char>(0x80 | ((c >> (6 * i)) & 0x3F));
    }
    return out;
}

inline std::wstring from_utf8(const std::string &s) {
    std::wstring out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char b = static_cast<unsigned char>(s[i]);
        if (b < 0x80) { out += static_cast<wchar_t>(b); continue; }
        const size_t more = (b & 0xE0) == 0xC0 ? 1 : (b & 0xF0) == 0xE0 ? 2 : (b & 0xF8) == 0xF0 ? 3 : 0;
        unsigned long c = b & (0x3F >> more);
        size_t k = 0;
        while (k < more && i + k + 1 < s.size() && (s[i + k + 1] & 0xC0) == 0x80)
            c = (c << 6) | (s[i + ++k] & 0x3F);
        if (!more || k < more) { out += L'\xFFFD'; continue; }
        out += static_cast<wchar_t>(c);
        i += more;
    }
    return out;
}

inline std::string read_all(FILE *f) {
    std::string out;
    char buffer[4096];
    for (size_t n; (n = std::fread(buffer, 1, sizeof(buffer), f)) > 0;) out.append(buffer, n);
    return out;
}

inline bool read_file(const std::string &path, std::string &out) {
    FILE *f = std::fopen(path.c_str(), "r");
    if (!f) return false;
    out = read_all(f);
    std::fclose(f);
    return true;
}

// `-` is stdout.
inline bool write_file(const std::string &path, const std::string &data) {
    const bool to_stdout = path == "-";
    FILE *f = to_stdout ? stdout : std::fopen(path.c_str(), "w");
    if (!f) return false;
    const bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    return (to_stdout ? std::fflush(f) : std::fclose(f)) == 0 && ok;
}

// The next line of `text` from `pos` on, as std::getline would.
inline bool next_line(const std::wstring &text, size_t &pos, std::wstring &line) {
    if (pos >= text.size()) return false;
    const size_t end = text.find(L'\n', pos);
    line = text.substr(pos, end == std::wstring::npos ? end : end - pos);
    pos = end == std::wstring::npos ? text.size() : end + 1;
    return true;
}

#endif
