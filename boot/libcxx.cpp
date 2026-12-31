// The part of libstdc++ that is not in its headers. Hash tables have to come out
// as on Linux, bucket for bucket: the order of walking through them is an order
// of trying things.
#include "firmware.h"
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <typeinfo>
#include <unordered_map>

void *operator new(size_t n, const std::nothrow_t &) noexcept { return malloc(n); }
void *operator new[](size_t n, const std::nothrow_t &) noexcept { return malloc(n); }
void *operator new(size_t n) {
    void *p = malloc(n);
    if (!p) { say("out of memory\r\n"); abort(); }
    return p;
}
void *operator new[](size_t n) { return operator new(n); }
void operator delete(void *p) noexcept { free(p); }
void operator delete[](void *p) noexcept { free(p); }
void operator delete(void *p, size_t) noexcept { free(p); }
void operator delete[](void *p, size_t) noexcept { free(p); }

extern "C" {
void *__dso_handle;
char __libc_single_threaded = 1;
int __cxa_atexit(void (*)(void *), void *, void *) { return 0; }      // nothing is taken down
void __cxa_pure_virtual() { abort(); }

// Clang has main() of this target begin with a call of this: the constructors.
extern void (*__CTOR_LIST__[])();
void __main() {
    static bool done;
    if (done) return;
    done = true;
    size_t n = 1;
    while (__CTOR_LIST__[n]) ++n;
    while (--n) __CTOR_LIST__[n]();
}
}

// The headers promise these to be in the library; what is not called, the linker drops.
template class std::basic_string<char>;
template class std::basic_string<wchar_t>;
template class std::basic_string<char16_t>;

namespace std {
const nothrow_t nothrow{};
#define THROW(name, ...) void name(__VA_ARGS__) { say(#name "\r\n"); abort(); }
THROW(__throw_bad_alloc)
THROW(__throw_bad_array_new_length)
void __throw_logic_error(const char *s) { say(s); abort(); }
void __throw_length_error(const char *s) { say(s); abort(); }
void __throw_out_of_range(const char *s) { say(s); abort(); }
void __throw_out_of_range_fmt(const char *s, ...) { say(s); abort(); }

chrono::steady_clock::time_point chrono::steady_clock::now() noexcept {
    return time_point(chrono::microseconds(::microseconds()));
}

bool _Sp_make_shared_tag::_S_eq(const type_info &) noexcept { return false; }

// MurmurHash64A, as in hash_bytes.cc.
size_t _Hash_bytes(const void *p, size_t len, size_t seed) {
    constexpr u64 mul = 0xc6a4a7935bd1e995ull;
    auto mix = [](u64 v) { return v ^ (v >> 47); };
    const char *s = static_cast<const char *>(p);
    u64 hash = seed ^ (len * mul);
    for (; len >= 8; len -= 8, s += 8) {
        u64 x;
        memcpy(&x, s, 8);
        hash = (hash ^ (mix(x * mul) * mul)) * mul;
    }
    if (len) {
        u64 x = 0;
        memcpy(&x, s, len);
        hash = (hash ^ x) * mul;
    }
    return mix(mix(hash) * mul);
}

namespace __detail {
static const unsigned long PRIMES[] = {
#include "primes.inc"
};
size_t _Prime_rehash_policy::_M_next_bkt(size_t n) const {
    static const unsigned char few[] = {2, 2, 2, 3, 5, 5, 7, 7, 11, 11, 11, 11, 13, 13};
    size_t found;
    if (n < sizeof(few)) {
        if (!n) return 1;
        found = few[n];
    } else {
        const unsigned long *q = PRIMES, *end = PRIMES + sizeof(PRIMES) / sizeof(*PRIMES);
        while (q + 1 < end && *q < n) ++q;
        found = *q;
    }
    _M_next_resize = static_cast<size_t>(__builtin_floor(found * static_cast<double>(_M_max_load_factor)));
    return found;
}
pair<bool, size_t> _Prime_rehash_policy::_M_need_rehash(size_t buckets, size_t elements, size_t more) const {
    if (elements + more <= _M_next_resize) return {false, 0};
    const double least = max<size_t>(elements + more, _M_next_resize ? 0 : 11) / static_cast<double>(_M_max_load_factor);
    if (least >= buckets)
        return {true, _M_next_bkt(max<size_t>(static_cast<size_t>(__builtin_floor(least)) + 1, buckets * _S_growth_factor))};
    _M_next_resize = static_cast<size_t>(__builtin_floor(buckets * static_cast<double>(_M_max_load_factor)));
    return {false, 0};
}
} // namespace __detail

// --- std::map and std::set ---

using Node = _Rb_tree_node_base;

Node *_Rb_tree_increment(Node *x) throw() {
    if (x->_M_right) { x = x->_M_right; while (x->_M_left) x = x->_M_left; return x; }
    Node *y = x->_M_parent;
    while (x == y->_M_right) { x = y; y = y->_M_parent; }
    return x->_M_right != y ? y : x;
}
const Node *_Rb_tree_increment(const Node *x) throw() { return _Rb_tree_increment(const_cast<Node *>(x)); }
Node *_Rb_tree_decrement(Node *x) throw() {
    if (x->_M_color == _S_red && x->_M_parent->_M_parent == x) return x->_M_right;      // the header
    if (x->_M_left) { x = x->_M_left; while (x->_M_right) x = x->_M_right; return x; }
    Node *y = x->_M_parent;
    while (x == y->_M_left) { x = y; y = y->_M_parent; }
    return y;
}
const Node *_Rb_tree_decrement(const Node *x) throw() { return _Rb_tree_decrement(const_cast<Node *>(x)); }

static void rotate(Node *x, Node *&top, bool left) {
    Node *y = left ? x->_M_right : x->_M_left;
    Node *&inner = left ? y->_M_left : y->_M_right;
    (left ? x->_M_right : x->_M_left) = inner;
    if (inner) inner->_M_parent = x;
    y->_M_parent = x->_M_parent;
    if (x == top) top = y;
    else if (x == x->_M_parent->_M_left) x->_M_parent->_M_left = y;
    else x->_M_parent->_M_right = y;
    inner = x;
    x->_M_parent = y;
}
void _Rb_tree_insert_and_rebalance(bool left, Node *x, Node *p, Node &header) throw() {
    Node *&top = header._M_parent;
    x->_M_parent = p;
    x->_M_left = x->_M_right = nullptr;
    x->_M_color = _S_red;
    if (left) {
        p->_M_left = x;                             // for an empty tree this is leftmost, too
        if (p == &header) { header._M_parent = x; header._M_right = x; }
        else if (p == header._M_left) header._M_left = x;
    } else {
        p->_M_right = x;
        if (p == header._M_right) header._M_right = x;
    }
    while (x != top && x->_M_parent->_M_color == _S_red) {
        Node *const g = x->_M_parent->_M_parent;
        const bool on_left = x->_M_parent == g->_M_left;
        Node *const uncle = on_left ? g->_M_right : g->_M_left;
        if (uncle && uncle->_M_color == _S_red) {
            x->_M_parent->_M_color = uncle->_M_color = _S_black;
            g->_M_color = _S_red;
            x = g;
        } else {
            if (x == (on_left ? x->_M_parent->_M_right : x->_M_parent->_M_left)) {
                x = x->_M_parent;
                rotate(x, top, on_left);
            }
            x->_M_parent->_M_color = _S_black;
            g->_M_color = _S_red;
            rotate(g, top, !on_left);
        }
    }
    top->_M_color = _S_black;
}
// Taken out without rebalancing: the tree gets no deeper by that, and the order
// is what counts.
Node *_Rb_tree_rebalance_for_erase(Node *z, Node &header) throw() {
    Node *&top = header._M_parent;
    Node *const next = z == header._M_right ? nullptr : _Rb_tree_increment(z);
    Node *const before = z == header._M_left ? nullptr : _Rb_tree_decrement(z);
    auto put = [&](Node *old, Node *with) {
        if (old == top) top = with;
        else if (old == old->_M_parent->_M_left) old->_M_parent->_M_left = with;
        else old->_M_parent->_M_right = with;
        if (with) with->_M_parent = old->_M_parent;
    };
    if (z == header._M_left) header._M_left = next ? next : &header;
    if (z == header._M_right) header._M_right = before ? before : &header;
    if (!z->_M_left) put(z, z->_M_right);
    else if (!z->_M_right) put(z, z->_M_left);
    else {                                          // `next` is in the right subtree
        if (next->_M_parent != z) {
            put(next, next->_M_right);
            next->_M_right = z->_M_right;
            next->_M_right->_M_parent = next;
        }
        put(z, next);
        next->_M_left = z->_M_left;
        next->_M_left->_M_parent = next;
        next->_M_color = z->_M_color;
    }
    if (top) top->_M_color = _S_black;
    return z;
}
} // namespace std
