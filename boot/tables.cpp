// Run while building: what the system at hand knows and the runtime has to agree on.
//   tables primes   sizes of hash tables, from libstdc++
//   tables widths   columns of characters, from glibc, where not 1
#include <clocale>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <unordered_map>

int main(int, char **argv) {
    if (!std::strcmp(argv[1], "primes")) {
        std::__detail::_Prime_rehash_policy p;
        for (size_t n = 14; n < (1ul << 32);) { const size_t x = p._M_next_bkt(n); std::printf("%zu,\n", x); n = x + 1; }
        return 0;
    }
    if (!std::setlocale(LC_CTYPE, "C.UTF-8")) return 1;
    std::printf("static const struct { u32 first, last; signed char width; } WIDTHS[] = {\n");
    int first = 0, w = 1;
    for (int c = 0; c <= 0x10000; ++c) {
        int now = c == 0x10000 ? 1 : wcwidth(c);
        if (c >= 0xD800 && c < 0xE000) now = 1;
        if (now == w) continue;
        if (w != 1) std::printf("{0x%x,0x%x,%d},\n", first, c - 1, w);
        first = c;
        w = now;
    }
    std::printf("};\n");
}
