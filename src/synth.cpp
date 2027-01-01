#include "synth.h"
#include <cstdint>
#include <cstdlib>
#include <vector>

// No <cmath>: this also runs where there is no libm, and sounds the same there.

namespace {

constexpr int RATE = 48000;

// sin(2 pi x) for x of [0, 1).
double sine(double x) {
    const bool low = x >= 0.5;
    if (low) x -= 0.5;
    if (x > 0.25) x = 0.5 - x;
    const double t = 6.283185307179586 * x, q = t * t;
    const double s = t * (1 - q / 6 * (1 - q / 20 * (1 - q / 42 * (1 - q / 72))));
    return low ? -s : s;
}

double root(double x) {
    double r = x > 1 ? x : 1;
    for (int i = 0; i < 40; ++i) r = (r + x / r) / 2;
    return r;
}

std::vector<std::string> split(const std::string& s) {
    std::vector<std::string> words;
    std::string w;
    for (const char c : s + " ") {
        if (c != ' ' && c != '\t' && c != ',' && c != '+') { w += c; continue; }
        if (!w.empty()) words.push_back(w);
        w.clear();
        if (c == ',' || c == '+') words.emplace_back(1, c);
    }
    return words;
}

bool is_wave(const std::string& w) {
    return w == "sine" || w == "square" || w == "saw" || w == "noise" || w == "rest";
}

// A number, and what follows it.
bool number(const std::string& w, double& x, std::string& rest) {
    char* end;
    x = std::strtod(w.c_str(), &end);
    rest = end;
    return end != w.c_str();
}

struct Tone { char wave; double from, to, ms, loud; bool flat; };

void add(std::vector<double>& out, size_t at, const Tone& t) {
    const size_t n = static_cast<size_t>(t.ms * RATE / 1000);
    if (out.size() < at + n) out.resize(at + n, 0.0);
    if (t.wave == 'r' || !n) return;
    // To a thousandth at the end, like something struck.
    const double x = -6.907755 / static_cast<double>(n), fade = 1 + x + x * x / 2 + x * x * x / 6;
    double level = t.loud / 100, phase = 0, low = 0;
    uint32_t dice = 2463534242u;
    for (size_t i = 0; i < n; ++i) {
        const double hz = t.from + (t.to - t.from) * static_cast<double>(i) / static_cast<double>(n);
        double y;
        if (t.wave == 'n') {                        // white, and what is above `hz` taken out
            dice ^= dice << 13; dice ^= dice >> 17; dice ^= dice << 5;
            double a = 6.2831853 * hz / RATE;
            if (a > 1) a = 1;
            low += a * (static_cast<double>(dice) / 2147483648.0 - 1 - low);
            y = low * root((2 - a) / a);
        } else {
            y = t.wave == 's' ? sine(phase) : t.wave == 'q' ? (phase < 0.5 ? 1 : -1) : 2 * phase - 1;
            phase += hz / RATE;
            phase -= static_cast<double>(static_cast<long>(phase));
        }
        double edge = 1;                            // no crack at either end
        if (i < RATE / 1000) edge = static_cast<double>(i) / (RATE / 1000);
        if (t.flat && n - i < RATE / 200) edge *= static_cast<double>(n - i) / (RATE / 200);
        out[at + i] += y * level * edge;
        if (!t.flat) level *= fade;
    }
}

}

bool zg::is_tone(const std::string& words) {
    return is_wave(words.substr(0, words.find(' ')));
}

std::string zg::tone_wav(const std::string& words) {
    const std::vector<std::string> w = split(words);
    std::vector<double> out;
    size_t start = 0, i = 0;                        // `+` begins with its neighbour, `,` after it
    std::string rest;
    while (i < w.size()) {
        if (!is_wave(w[i])) return "";
        Tone t = {w[i] == "square" ? 'q' : w[i] == "saw" ? 'w' : w[i][0], 0, 0, 0, 30, false};
        ++i;
        if (t.wave != 'r') {
            if (i >= w.size() || !number(w[i], t.from, rest)) return "";
            t.to = t.from;
            if (!rest.empty() && (rest[0] != '>' || !number(rest.substr(1), t.to, rest) || !rest.empty())) return "";
            ++i;
        }
        if (i >= w.size() || !number(w[i], t.ms, rest) || !rest.empty()) return "";
        ++i;
        double x;
        if (i < w.size() && number(w[i], x, rest) && rest.empty()) { t.loud = x; ++i; }
        if (i < w.size() && w[i] == "flat") { t.flat = true; ++i; }
        if (t.from < 0 || t.to < 0 || t.from > RATE / 2 || t.to > RATE / 2 || t.ms < 0 || t.ms > 10000) return "";
        add(out, start, t);
        if (i == w.size()) break;
        if (w[i] != "," && w[i] != "+") return "";
        if (w[i] == ",") start = out.size();
        if (++i == w.size()) return "";
    }
    std::string wav = "RIFF";
    auto put = [&](uint32_t x, int bytes) { for (; bytes--; x >>= 8) wav += static_cast<char>(x & 255); };
    const uint32_t size = static_cast<uint32_t>(out.size()) * 2;
    put(36 + size, 4);
    wav += "WAVEfmt ";
    put(16, 4); put(1, 2); put(1, 2); put(RATE, 4); put(RATE * 2, 4); put(2, 2); put(16, 2);
    wav += "data";
    put(size, 4);
    for (const double y : out)
        put(static_cast<uint32_t>(static_cast<int>((y > 1 ? 1 : y < -1 ? -1 : y) * 32767)), 2);
    return wav;
}
