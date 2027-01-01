// The part of libc that the engine calls, on the services of UEFI. Declarations
// come from glibc's headers, and where a program could tell, so does the behaviour:
// random() draws the same numbers, or a trace could not be compared.
#include "firmware.h"
#include <cerrno>
#include <clocale>
#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include "../src/wide_io.h"

extern "C" {

// --- memory ---

void *memcpy(void *__restrict to, const void *__restrict from, size_t n) {
    void *d = to;
    asm volatile("rep movsb" : "+D"(d), "+S"(from), "+c"(n) : : "memory");
    return to;
}
void *memmove(void *to, const void *from, size_t n) {
    char *d = static_cast<char *>(to);
    const char *s = static_cast<const char *>(from);
    if (d <= s || d >= s + n) return memcpy(to, from, n);
    while (n >= 8) { n -= 8; u64 x; __builtin_memcpy_inline(&x, s + n, 8); __builtin_memcpy_inline(d + n, &x, 8); }
    while (n) { --n; d[n] = s[n]; }
    return to;
}
void *memset(void *to, int c, size_t n) {
    void *d = to;
    asm volatile("rep stosb" : "+D"(d), "+c"(n) : "a"(c) : "memory");
    return to;
}
int memcmp(const void *a, const void *b, size_t n) {
    const u8 *x = static_cast<const u8 *>(a), *y = static_cast<const u8 *>(b);
    for (; n; --n, ++x, ++y) if (*x != *y) return *x - *y;
    return 0;
}
// Under a name of its own, for C++ headers declare it twice.
void *find_byte(const void *a, int c, size_t n) asm("memchr");
void *find_byte(const void *a, int c, size_t n) {
    for (const u8 *x = static_cast<const u8 *>(a); n; --n, ++x) if (*x == static_cast<u8>(c)) return const_cast<u8 *>(x);
    return nullptr;
}
size_t strlen(const char *s) { size_t n = 0; while (s[n]) ++n; return n; }
int strcmp(const char *a, const char *b) {
    while (*a && *a == *b) ++a, ++b;
    return static_cast<u8>(*a) - static_cast<u8>(*b);
}
int strncmp(const char *a, const char *b, size_t n) {
    for (; n; --n, ++a, ++b) if (*a != *b || !*a) return static_cast<u8>(*a) - static_cast<u8>(*b);
    return 0;
}
size_t strcspn(const char *s, const char *stop) {
    size_t n = 0;
    for (; s[n]; ++n) for (const char *p = stop; *p; ++p) if (*p == s[n]) return n;
    return n;
}
char *strtok_r(char *__restrict s, const char *__restrict stop, char **__restrict at) {
    if (!s) s = *at;
    auto stops = [&](char c) { for (const char *p = stop; *p; ++p) if (*p == c) return true; return false; };
    while (*s && stops(*s)) ++s;
    if (!*s) { *at = s; return nullptr; }
    char *word = s;
    while (*s && !stops(*s)) ++s;
    if (*s) *s++ = 0;
    *at = s;
    return word;
}
size_t wcslen(const wchar_t *s) { size_t n = 0; while (s[n]) ++n; return n; }
wchar_t *wmemcpy(wchar_t *__restrict to, const wchar_t *__restrict from, size_t n) {
    memcpy(to, from, n * sizeof(wchar_t));
    return to;
}
wchar_t *wmemmove(wchar_t *to, const wchar_t *from, size_t n) {
    memmove(to, from, n * sizeof(wchar_t));
    return to;
}
wchar_t *wmemset(wchar_t *to, wchar_t c, size_t n) {
    for (size_t i = 0; i < n; ++i) to[i] = c;
    return to;
}
int wmemcmp(const wchar_t *a, const wchar_t *b, size_t n) {
    for (; n; --n, ++a, ++b) if (*a != *b) return *a < *b ? -1 : 1;
    return 0;
}
wchar_t *find_wide(const wchar_t *a, wchar_t c, size_t n) asm("wmemchr");
wchar_t *find_wide(const wchar_t *a, wchar_t c, size_t n) {
    for (; n; --n, ++a) if (*a == c) return const_cast<wchar_t *>(a);
    return nullptr;
}

// Pages from the firmware in large pieces, cut into blocks of powers of two. A
// freed block waits for the next of its size; nothing goes back before the end.
struct Block { Block *next; u64 order; };
struct Region { Region *next; u64 pages; };
static Block *spare[48];
static Region *regions;
static char *fresh, *fresh_end;

void *malloc(size_t n) {
    u64 order = 5;
    while ((1ull << order) < n + sizeof(Block)) if (++order == 48) return nullptr;
    Block *b = spare[order];
    if (b) spare[order] = b->next;
    else {
        const u64 size = 1ull << order;
        if (static_cast<u64>(fresh_end - fresh) < size) {
            const u64 pages = ((size > (4u << 20) ? size : (4u << 20)) + 4096) / 4096;
            u64 at = 0;
            if (EFI_ERROR(firmware->boot->allocate_pages(0, 2, pages, &at))) return nullptr;
            Region *r = reinterpret_cast<Region *>(at);
            *r = {regions, pages};
            regions = r;
            fresh = reinterpret_cast<char *>(at) + 64;
            fresh_end = reinterpret_cast<char *>(at) + pages * 4096;
        }
        b = reinterpret_cast<Block *>(fresh);
        fresh += size;
    }
    b->order = order;
    return b + 1;
}
void free(void *p) {
    if (!p) return;
    Block *b = static_cast<Block *>(p) - 1;
    b->next = spare[b->order];
    spare[b->order] = b;
}

// --- numbers ---

// glibc's additive feedback generator, which rand() and random() share.
static u32 feedback[31];
static int front, rear;
long random() noexcept {
    const u32 x = feedback[front] += feedback[rear];
    if (++front == 31) front = 0;
    if (++rear == 31) rear = 0;
    return x >> 1;
}
void srandom(unsigned seed) noexcept {
    feedback[0] = seed ? seed : 1;
    for (int i = 1; i < 31; ++i) {
        const int before = static_cast<int>(feedback[i - 1]);
        const long long x = 16807ll * (before % 127773) - 2836ll * (before / 127773);
        feedback[i] = static_cast<u32>(x < 0 ? x + 2147483647 : x);
    }
    front = 3;
    rear = 0;
    for (int i = 0; i < 310; ++i) random();
}
int rand() noexcept { return static_cast<int>(random()); }
void srand(unsigned seed) noexcept { srandom(seed); }

int isspace(int c) noexcept { return c == ' ' || (c >= '\t' && c <= '\r'); }
int isalpha(int c) noexcept { return (c | 32) >= 'a' && (c | 32) <= 'z'; }
int isalnum(int c) noexcept { return isalpha(c) || (c >= '0' && c <= '9'); }

unsigned long long strtoull(const char *__restrict s, char **__restrict end, int base) noexcept {
    const char *p = s;
    while (isspace(*p)) ++p;
    const bool minus = *p == '-';
    if (*p == '-' || *p == '+') ++p;
    const char *digits = p;
    unsigned long long n = 0;
    for (;; ++p) {
        const int d = *p >= '0' && *p <= '9' ? *p - '0' : isalpha(*p) ? (*p | 32) - 'a' + 10 : 99;
        if (d >= (base ? base : 10)) break;
        n = n * (base ? base : 10) + d;
    }
    if (end) *end = const_cast<char *>(p == digits ? s : p);
    return minus ? -n : n;
}
long strtol(const char *__restrict s, char **__restrict end, int base) noexcept {
    return static_cast<long>(strtoull(s, end, base));
}
long wcstol(const wchar_t *__restrict s, wchar_t **__restrict end, int base) noexcept {
    const std::string n = to_utf8(s);
    char *stop;
    const long x = strtol(n.c_str(), &stop, base);
    if (end) *end = const_cast<wchar_t *>(s) + (stop - n.c_str());      // ASCII up to there
    return x;
}
int atoi(const char *s) noexcept { return static_cast<int>(strtol(s, nullptr, 10)); }

// Exact up to 19 digits and 10^27, as in any weight anybody writes: whole number
// and power of ten both fit the 64 bits of x87, and only the result is rounded.
double strtod(const char *__restrict s, char **__restrict end) noexcept {
    const char *p = s;
    while (isspace(*p)) ++p;
    const bool minus = *p == '-';
    if (*p == '-' || *p == '+') ++p;
    unsigned long long n = 0;
    int exponent = 0;
    bool any = false, point = false;
    for (;; ++p) {
        if (*p == '.' && !point) { point = true; continue; }
        if (*p < '0' || *p > '9') break;
        any = true;
        if (n < 1000000000000000000ull) { n = n * 10 + (*p - '0'); exponent -= point; }
        else exponent += !point;
    }
    if (!any) { if (end) *end = const_cast<char *>(s); return 0; }
    if ((*p | 32) == 'e') {
        char *after;
        const long e = strtol(p + 1, &after, 10);
        if (after != p + 1) { exponent += static_cast<int>(e); p = after; }
    }
    if (end) *end = const_cast<char *>(p);
    long double x = n, ten = 10, power = 1;
    for (int e = exponent < 0 ? -exponent : exponent; e; e >>= 1, ten *= ten) if (e & 1) power *= ten;
    x = exponent < 0 ? x / power : x * power;
    return static_cast<double>(minus ? -x : x);
}
double wcstod(const wchar_t *__restrict s, wchar_t **__restrict end) noexcept {
    const std::string n = to_utf8(s);
    char *stop;
    const double x = strtod(n.c_str(), &stop);
    if (end) *end = const_cast<wchar_t *>(s) + (stop - n.c_str());      // ASCII up to there
    return x;
}
double floor(double x) noexcept { const double t = static_cast<double>(static_cast<long>(x)); return t > x ? t - 1 : t; }
long lround(double x) noexcept { return static_cast<long>(x < 0 ? x - 0.5 : x + 0.5); }

// --- characters ---

char *setlocale(int, const char *) noexcept { return const_cast<char *>("C.UTF-8"); }
size_t __ctype_get_mb_cur_max() noexcept { return 4; }

size_t mbrtowc(wchar_t *__restrict to, const char *__restrict s, size_t n, mbstate_t *__restrict) noexcept {
    if (!s) return 0;
    if (!n) return -2;
    const u8 b = *s;
    const size_t len = b < 0x80 ? 1 : (b & 0xE0) == 0xC0 ? 2 : (b & 0xF0) == 0xE0 ? 3 : (b & 0xF8) == 0xF0 ? 4 : 0;
    if (!len) return -1;
    if (len > n) return -2;
    const std::wstring w = from_utf8(std::string(s, len));
    if (w.size() != 1 || (w[0] == 0xFFFD && b != 0xEF)) return -1;
    if (to) *to = w[0];
    return b ? len : 0;
}
int mbtowc(wchar_t *__restrict to, const char *__restrict s, size_t n) noexcept {
    const size_t len = mbrtowc(to, s, n, nullptr);
    return len > 4 ? -1 : static_cast<int>(len);
}
int wctomb(char *s, wchar_t c) noexcept {
    if (!s) return 0;
    const std::string u = to_utf8(std::wstring(1, c));
    memcpy(s, u.data(), u.size());
    return static_cast<int>(u.size());
}
size_t mbstowcs(wchar_t *__restrict to, const char *__restrict s, size_t n) noexcept {
    size_t done = 0;
    for (;; ++done) {
        if (to && done == n) return done;
        wchar_t c;
        const size_t len = mbrtowc(&c, s, 4, nullptr);
        if (len > 4) return -1;
        if (to) to[done] = c;
        if (!len) return done;
        s += len;
    }
}
size_t wcstombs(char *__restrict to, const wchar_t *__restrict s, size_t n) noexcept {
    size_t done = 0;
    for (; *s; ++s) {
        char one[4];
        const size_t len = wctomb(one, *s);
        if (to && done + len > n) return done;
        if (to) memcpy(to + done, one, len);
        done += len;
    }
    if (to && done < n) to[done] = 0;
    return done;
}

#include "widths.inc"                   // from glibc of the building machine
int wcwidth(wchar_t c) noexcept {
    size_t lo = 0, hi = sizeof(WIDTHS) / sizeof(*WIDTHS);
    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        if (WIDTHS[mid].last < static_cast<u32>(c)) lo = mid + 1; else hi = mid;
    }
    return lo < sizeof(WIDTHS) / sizeof(*WIDTHS) && WIDTHS[lo].first <= static_cast<u32>(c) ? WIDTHS[lo].width : 1;
}
int wcswidth(const wchar_t *s, size_t n) noexcept {
    int sum = 0;
    for (; n && *s; --n, ++s) {
        const int w = wcwidth(*s);
        if (w < 0) return -1;
        sum += w;
    }
    return sum;
}

// --- files: read whole when opened, written whole when closed ---

struct Open {
    std::string path, data;
    size_t at = 0;
    bool write = false, console = false, failed = false;
};
static Open out_console, err_console, no_keys;
FILE *stdout, *stderr, *stdin;
static Open *of(FILE *f) { return reinterpret_cast<Open *>(f); }

// `a/../b/c` to `\b\c`, in UTF-16.
static std::u16string firmware_path(const char *path) {
    std::u16string out;
    std::wstring part;
    auto end_part = [&] {
        if (part == L"..") { const size_t cut = out.rfind(u'\\'); out.resize(cut == out.npos ? 0 : cut); }
        else if (!part.empty() && part != L".") { out += u'\\'; for (const wchar_t c : part) out += static_cast<char16_t>(c); }
        part.clear();
    };
    for (const wchar_t c : from_utf8(path)) if (c == L'/') end_part(); else part += c;
    end_part();
    return out.empty() ? u"\\" : out;
}
static efi_file *open_path(const char *path, u64 mode) {
    efi_file *f;
    if (!root || EFI_ERROR(root->open(root, &f, firmware_path(path).c_str(), mode, 0))) { errno = ENOENT; return nullptr; }
    return f;
}
static const efi_guid file_info = FILE_INFO_GUID;
static bool info_of(efi_file *f, std::string &buffer) {
    buffer.assign(1024, 0);
    u64 size = buffer.size();
    return !EFI_ERROR(f->get_info(f, &file_info, &size, buffer.data()));
}
static const efi_file_info *as_info(const std::string &buffer) {
    return reinterpret_cast<const efi_file_info *>(buffer.data());
}

int stat(const char *__restrict path, struct stat *__restrict to) noexcept {
    efi_file *f = open_path(path, FILE_READ);
    if (!f) return -1;
    std::string info;
    const bool ok = info_of(f, info);
    f->close(f);
    if (!ok) return -1;
    *to = {};
    to->st_size = static_cast<off_t>(as_info(info)->file_size);
    to->st_mode = as_info(info)->attribute & FILE_DIRECTORY ? S_IFDIR | 0755 : S_IFREG | 0644;
    return 0;
}
int mkdir(const char *path, mode_t) noexcept {
    efi_file *f;
    if (!root || EFI_ERROR(root->open(root, &f, firmware_path(path).c_str(), FILE_READ | FILE_WRITE | FILE_CREATE, FILE_DIRECTORY))) return -1;
    f->close(f);
    return 0;
}
int access(const char *path, int) noexcept { struct stat s; return stat(path, &s); }

FILE *fopen(const char *__restrict path, const char *__restrict mode) {
    Open *o = new Open;
    o->path = path;
    o->write = *mode == 'w';
    efi_file *f = open_path(path, o->write ? FILE_READ | FILE_WRITE | FILE_CREATE : FILE_READ);
    std::string info;
    if (!f || !info_of(f, info) || (as_info(info)->attribute & FILE_DIRECTORY)) {
        if (f) f->close(f);
        delete o;
        return nullptr;
    }
    if (!o->write) {
        o->data.resize(as_info(info)->file_size);
        u64 size = o->data.size();
        if (EFI_ERROR(f->read(f, &size, o->data.data()))) size = 0;
        o->data.resize(size);
    }
    f->close(f);
    return reinterpret_cast<FILE *>(o);
}

// The old one is removed first, for writing does not shorten a file.
static bool store(Open *o) {
    if (efi_file *old = open_path(o->path.c_str(), FILE_READ | FILE_WRITE)) old->remove(old);
    efi_file *f = open_path(o->path.c_str(), FILE_READ | FILE_WRITE | FILE_CREATE);
    if (!f) return false;
    u64 size = o->data.size();
    const bool ok = !EFI_ERROR(f->write(f, &size, o->data.data())) && size == o->data.size();
    const bool flushed = !EFI_ERROR(f->flush(f));
    f->close(f);
    return ok && flushed;
}
int fclose(FILE *f) {
    Open *o = of(f);
    if (o->console) return 0;
    const bool ok = !o->write || store(o);
    delete o;
    return ok ? 0 : EOF;
}
int fflush(FILE *) { return 0; }
int ferror(FILE *f) noexcept { return of(f)->failed; }
int setvbuf(FILE *__restrict, char *__restrict, int, size_t) noexcept { return 0; }

size_t fwrite(const void *__restrict from, size_t size, size_t n, FILE *__restrict f) {
    Open *o = of(f);
    if (o == &err_console) o->data.append(static_cast<const char *>(from), size * n);
    if (o->console) say(std::string(static_cast<const char *>(from), size * n).c_str());
    else o->data.append(static_cast<const char *>(from), size * n);
    return n;
}
int fputs(const char *__restrict s, FILE *__restrict f) { fwrite(s, 1, strlen(s), f); return 0; }
int fputc(int c, FILE *f) { const char b = static_cast<char>(c); fwrite(&b, 1, 1, f); return c; }
int putc(int c, FILE *f) { return fputc(c, f); }
int putchar(int c) { return fputc(c, stdout); }
int puts(const char *s) { fputs(s, stdout); return fputc('\n', stdout); }

size_t fread(void *__restrict to, size_t size, size_t n, FILE *__restrict f) {
    Open *o = of(f);
    size_t bytes = size * n;
    if (bytes > o->data.size() - o->at) bytes = o->data.size() - o->at;
    memcpy(to, o->data.data() + o->at, bytes);
    o->at += bytes;
    return size ? bytes / size : 0;
}
int fgetc(FILE *f) { u8 c; return fread(&c, 1, 1, f) ? c : EOF; }
int getc(FILE *f) { return fgetc(f); }
char *fgets(char *__restrict to, int n, FILE *__restrict f) {
    int i = 0;
    for (int c; i + 1 < n && (c = fgetc(f)) != EOF;) { to[i++] = static_cast<char>(c); if (c == '\n') break; }
    to[i] = 0;
    return i ? to : nullptr;
}
int fseek(FILE *f, long to, int from) {
    Open *o = of(f);
    const long at = to + (from == SEEK_SET ? 0 : from == SEEK_CUR ? static_cast<long>(o->at) : static_cast<long>(o->data.size()));
    if (at < 0 || at > static_cast<long>(o->data.size())) return -1;
    o->at = at;
    return 0;
}
long ftell(FILE *f) { return static_cast<long>(of(f)->at); }

int rename(const char *from, const char *to) noexcept {
    efi_file *f = open_path(from, FILE_READ | FILE_WRITE);
    if (!f) return -1;
    if (efi_file *old = open_path(to, FILE_READ | FILE_WRITE)) old->remove(old);
    std::string info;
    bool ok = info_of(f, info);
    if (ok) {
        const std::u16string name = firmware_path(to);
        const size_t head = __builtin_offsetof(efi_file_info, name), bytes = (name.size() + 1) * 2;
        std::string changed = info.substr(0, head) + std::string(reinterpret_cast<const char *>(name.c_str()), bytes);
        reinterpret_cast<efi_file_info *>(changed.data())->size = changed.size();
        ok = !EFI_ERROR(f->set_info(f, &file_info, changed.size(), changed.data()));
    }
    f->close(f);
    return ok ? 0 : -1;
}

// Programs are not packed yet.
struct gzFile_s;
gzFile_s *gzopen(const char *, const char *) { return nullptr; }
int gzread(gzFile_s *, void *, unsigned) { return -1; }
int gzclose_r(gzFile_s *) { return 0; }
int gzclose(gzFile_s *) { return 0; }

// Nobody types into a headless run.
int isatty(int) noexcept { return 1; }
ssize_t read(int, void *, size_t) { return 0; }

// --- text and numbers ---

static std::string format(const char *f, va_list args) {
    std::string out;
    for (; *f; ++f) {
        if (*f != '%') { out += *f; continue; }
        bool left = false, zero = false, plus = false;
        for (++f; *f == '-' || *f == '0' || *f == '+'; ++f) (*f == '-' ? left : *f == '0' ? zero : plus) = true;
        size_t width = 0;
        int precision = -1;
        if (*f == '*') { width = va_arg(args, int); ++f; }
        else while (*f >= '0' && *f <= '9') width = width * 10 + (*f++ - '0');
        if (*f == '.') {
            precision = 0;
            if (*++f == '*') { precision = va_arg(args, int); ++f; }
            else while (*f >= '0' && *f <= '9') precision = precision * 10 + (*f++ - '0');
        }
        int wide = 0;
        for (; *f == 'l' || *f == 'z'; ++f) ++wide;
        std::string item;
        switch (*f) {
            case '%': item = "%"; break;
            case 'c':
                if (wide) item = to_utf8(std::wstring(1, static_cast<wchar_t>(va_arg(args, unsigned))));
                else item = static_cast<char>(va_arg(args, int));
                break;
            case 's':
                if (wide) item = to_utf8(va_arg(args, const wchar_t *));
                else { const char *s = va_arg(args, const char *); item = s ? s : "(null)"; }
                if (precision >= 0 && item.size() > static_cast<size_t>(precision)) item.resize(precision);
                break;
            case 'd': case 'i': {
                const long long n = wide ? va_arg(args, long long) : va_arg(args, int);
                item = std::to_string(n);
                if (plus && n >= 0) item = "+" + item;
                break;
            }
            case 'u': item = std::to_string(wide ? va_arg(args, unsigned long long) : va_arg(args, unsigned)); break;
            case 'x': {
                unsigned long long n = wide ? va_arg(args, unsigned long long) : va_arg(args, unsigned);
                do item.insert(item.begin(), "0123456789abcdef"[n & 15]); while (n >>= 4);
                break;
            }
            case 'f': {                 // enough for messages
                double x = va_arg(args, double);
                if (x < 0) { item = "-"; x = -x; }
                if (precision < 0) precision = 6;
                double unit = 1;
                for (int i = 0; i < precision; ++i) unit *= 10;
                const unsigned long long n = static_cast<unsigned long long>(x * unit + 0.5), u = static_cast<unsigned long long>(unit);
                item += std::to_string(n / u);
                if (precision) { const std::string rest = std::to_string(n % u); item += "." + std::string(precision - rest.size(), '0') + rest; }
                break;
            }
            default: item = std::string("%") + *f;
        }
        if (item.size() < width) {
            const size_t fill = width - item.size();
            if (left) item.append(fill, ' ');
            else if (zero) item.insert(item[0] == '-' ? 1 : 0, fill, '0');
            else item.insert(0, fill, ' ');
        }
        out += item;
    }
    return out;
}
int vfprintf(FILE *__restrict f, const char *__restrict form, va_list args) {
    const std::string s = format(form, args);
    fwrite(s.data(), 1, s.size(), f);
    return static_cast<int>(s.size());
}
int fprintf(FILE *__restrict f, const char *__restrict form, ...) {
    va_list args;
    va_start(args, form);
    const int n = vfprintf(f, form, args);
    va_end(args);
    return n;
}
int vsnprintf(char *__restrict to, size_t n, const char *__restrict form, va_list args) noexcept {
    const std::string s = format(form, args);
    if (n) { const size_t k = s.size() < n ? s.size() : n - 1; memcpy(to, s.data(), k); to[k] = 0; }
    return static_cast<int>(s.size());
}
int snprintf(char *__restrict to, size_t n, const char *__restrict form, ...) noexcept {
    va_list args;
    va_start(args, form);
    const int done = vsnprintf(to, n, form, args);
    va_end(args);
    return done;
}
int swprintf(wchar_t *__restrict to, size_t n, const wchar_t *__restrict form, ...) noexcept {
    va_list args;
    va_start(args, form);
    const std::wstring s = from_utf8(format(to_utf8(form).c_str(), args));
    va_end(args);
    if (s.size() >= n) return -1;
    wmemcpy(to, s.c_str(), s.size() + 1);
    return static_cast<int>(s.size());
}

static int scan(const char *s, const char *f, va_list args) {
    int found = 0;
    for (; *f; ++f) {
        if (isspace(*f)) { while (isspace(*s)) ++s; continue; }
        if (*f != '%') { if (*s++ != *f) return found; continue; }
        int wide = 0;
        for (++f; *f == 'l'; ++f) ++wide;
        if (*f == 'c') { if (!*s) return found; *va_arg(args, char *) = *s++; ++found; continue; }
        while (isspace(*s)) ++s;
        if (!*s) return found ? found : EOF;
        char *end;
        if (*f == 'f') {
            const double x = strtod(s, &end);
            if (end == s) return found;
            if (wide) *va_arg(args, double *) = x; else *va_arg(args, float *) = static_cast<float>(x);
        } else {                        // d, u
            const long long n = static_cast<long long>(strtoull(s, &end, 10));
            if (end == s) return found;
            if (wide) *va_arg(args, long long *) = n; else *va_arg(args, int *) = static_cast<int>(n);
        }
        s = end;
        ++found;
    }
    return found;
}
int sscanf(const char *__restrict s, const char *__restrict form, ...) noexcept {
    va_list args;
    va_start(args, form);
    const int n = scan(s, form, args);
    va_end(args);
    return n;
}
int swscanf(const wchar_t *__restrict s, const wchar_t *__restrict form, ...) noexcept {
    va_list args;
    va_start(args, form);
    const int n = scan(to_utf8(s).c_str(), to_utf8(form).c_str(), args);
    va_end(args);
    return n;
}

// --- time ---

time_t time(time_t *to) noexcept {
    efi_time t = {};
    firmware->runtime->get_time(&t, nullptr);
    // Days from 1970, the year beginning in March.
    const int y = t.year - (t.month <= 2), m = (t.month + 9) % 12;
    const long long days = 365ll * y + y / 4 - y / 100 + y / 400 + (153 * m + 2) / 5 + t.day - 1 - 719468;
    const time_t s = ((days * 24 + t.hour) * 60 + t.minute) * 60 + t.second;
    if (to) *to = s;
    return s;
}
tm *localtime(const time_t *) noexcept {            // of now, which is all that is asked for
    static tm r;
    efi_time t = {};
    firmware->runtime->get_time(&t, nullptr);
    r = {};
    r.tm_year = t.year - 1900; r.tm_mon = t.month - 1; r.tm_mday = t.day;
    r.tm_hour = t.hour; r.tm_min = t.minute; r.tm_sec = t.second;
    return &r;
}
size_t strftime(char *__restrict to, size_t n, const char *__restrict form, const tm *__restrict t) noexcept {
    std::string s;
    auto two = [&](int x) { s += static_cast<char>('0' + x / 10 % 10); s += static_cast<char>('0' + x % 10); };
    for (; *form; ++form) {
        if (*form != '%') { s += *form; continue; }
        switch (*++form) {
            case 'Y': two((t->tm_year + 1900) / 100); two(t->tm_year); break;
            case 'm': two(t->tm_mon + 1); break;
            case 'd': two(t->tm_mday); break;
            case 'H': two(t->tm_hour); break;
            case 'M': two(t->tm_min); break;
            case 'S': two(t->tm_sec); break;
        }
    }
    if (s.size() >= n) return 0;
    memcpy(to, s.c_str(), s.size() + 1);
    return s.size();
}
int nanosleep(const timespec *t, timespec *) {
    firmware->boot->stall(static_cast<u64>(t->tv_sec) * 1000000 + static_cast<u64>(t->tv_nsec) / 1000);
    return 0;
}
int sigaction(int, const struct sigaction *__restrict, struct sigaction *__restrict) noexcept { return 0; }

static int the_errno;
int *__errno_location() noexcept { return &the_errno; }
void abort() noexcept {
    say("aborted; switch off, or wait for the firmware\r\n");
    firmware->boot->stall(10000000);
    firmware->runtime->reset(RESET_COLD, 1, 0, nullptr);
    for (;;) asm("hlt");
}
void exit(int) noexcept { abort(); }

} // extern "C"

const char *complaint() { return err_console.data.c_str(); }

void release_memory() {
    while (regions) {
        Region *r = regions;
        regions = r->next;
        firmware->boot->free_pages(reinterpret_cast<u64>(r), r->pages);
    }
}

static u64 ticks() { u32 lo, hi; asm volatile("rdtsc" : "=a"(lo), "=d"(hi)); return static_cast<u64>(hi) << 32 | lo; }
u64 microseconds() {
    static u64 start, per_ms;
    if (!per_ms) {
        start = ticks();
        firmware->boot->stall(50000);
        per_ms = (ticks() - start) / 50;
    }
    const u64 t = ticks() - start;
    return t / per_ms * 1000 + t % per_ms * 1000 / per_ms;
}

void say(const char *utf8) {
    std::u16string s;
    for (const wchar_t c : from_utf8(utf8)) { if (c == L'\n') s += u'\r'; s += static_cast<char16_t>(c); }
    firmware->out->print(firmware->out, s.c_str());
}

static const bool consoles = [] {
    out_console.console = err_console.console = true;
    stdout = reinterpret_cast<FILE *>(&out_console);
    stderr = reinterpret_cast<FILE *>(&err_console);
    stdin = reinterpret_cast<FILE *>(&no_keys);
    return true;
}();
