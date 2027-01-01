#include <clocale>
#include "wide_io.h"
#include "grammar.h"
#include "display_headless.h"
#include "headless_runner.h"
#include "picture.h"
#include "status.h"
#include "terminal.h"
#include <thread>
#include <chrono>
#include <SDL2/SDL_mixer.h>
#include "sample.h"
#include "synth.h"
#include <cstdlib>
#include <algorithm>
#include <unistd.h>
#include <libgen.h>
#include <sys/stat.h>
#include <unordered_map>
#include <memory>
#include <ctime>
#include <csignal>
#include <cstring>
#include <vector>
#include <deque>
#include <cmath>
#include <set>

// Global state for statusline template inheritance
static std::wstring active_statusline_template = L"";
static std::wstring current_help_text = L"";

// Render statusline with template substitution. The template is the
// *inherited* one (a program with no `#!` keeps its caller's caption), which
// is the one thing this path does differently; the substitution is shared.
static std::wstring render_statusline(int score, int steps, int moves) {
    return zg::substitute_status_vars(
        active_statusline_template.empty()
            ? std::wstring(zg::kDefaultStatusTemplate)
            : active_statusline_template,
        score, steps, moves, current_help_text);
}

// The coloured screenshot, and what --save leaves: --from goes on from either.
static bool save_picture(const std::string& path, const Derivation& w, const std::string& program,
                         int score, int moves, bool paused, const std::string& caller = "") {
    zg::Picture p;
    p.take(w);
    p.caller = caller;
    p.program = program;
    p.score = score;
    p.moves = moves;
    p.paused = paused;
    return p.write(path);
}

// The terminal is gone, or we are asked to go: leave as by ESC, so that --save
// is honoured.
static volatile std::sig_atomic_t hung_up = 0;
static void on_hang_up(int) { hung_up = 1; }

static Terminal terminal;

// The rectangle as it is on the terminal, to a text file.
static bool take_screenshot(const std::string& filename, int top, int left, int rows, int cols) {
    std::wstring text;
    for (int r = top; r < std::min(top + rows, terminal.rows()); ++r)
        text += terminal.line(r, left, cols) + L'\n';
    return write_file(filename, to_utf8(text));
}

std::string resolve_sound_path(const std::string& sound_path, const std::string& program_dir) {
    // If path is already absolute, use as-is
    if ((!sound_path.empty() && sound_path[0] == '/') || zg::is_tone(sound_path)) {
        return sound_path;
    }

    struct stat buffer;

    // Try relative to program file directory first
    std::string program_relative = program_dir + "/" + sound_path;
    if (stat(program_relative.c_str(), &buffer) == 0) {
        return program_relative;
    }

    // Fallback to current working directory
    return sound_path;
}

// Shared with the headless runner, which switches programs too; see grammar.h.
using zg::resolve_program_path;

// How long the wait for the next key may be:
//   0  poll — an interval-0 timing char is armed, the program runs full tilt
//   n  wait up to n ms — that is when the next interval timing comes due
//  -1  wait for a key — no clock can wake us
// `quiet` means the last trigger applied nothing: rule applicability depends
// only on the screen state, so re-firing the same immediate trigger against
// an unchanged screen cannot succeed either. Only a key or an interval event
// can make rules applicable again, so we wait for one instead of spinning.
static int idle_timeout_ms(const Grammar2D &cfg,
                           const std::unordered_map<wchar_t, long long> &elapsed_counts,
                           const std::chrono::steady_clock::time_point &start,
                           bool quiet) {
    bool immediate = false;
    double soonest = -1.0;  // ms until the next interval event, -1 = no clock
    std::chrono::duration<double, std::milli> since =
        std::chrono::steady_clock::now() - start;
    for (const auto &[timing_char, interval] : cfg.timing_chars) {
        if (interval == 0) { immediate = true; continue; }
        auto it = elapsed_counts.find(timing_char);
        long long fired = (it == elapsed_counts.end()) ? 0 : it->second;
        double left = static_cast<double>(fired + 1) * interval - since.count();
        if (left < 0.0) left = 0.0;
        if (soonest < 0.0 || left < soonest) soonest = left;
    }
    if (immediate && !quiet) return 0;
    if (soonest < 0.0) return -1;
    if (soonest == 0.0) return 0;   // already due: ticks closer than 1 ms queue up
    return static_cast<int>(soonest) + 1;
}

// The interval clock to serve now, or 0: of those due, the one due earliest
// (the slower one on a tie). A clock that is always due must not shadow the
// others, so its ticks queue behind theirs instead of being asked first.
// Late ticks are caught up, but only over CATCH_UP_MS -- a pause or a stall
// must not release a burst; a clock slower than that gets one tick, as ever.
static const int CATCH_UP_MS = 50;
static wchar_t next_interval_clock(const Grammar2D &cfg,
                                   std::unordered_map<wchar_t, long long> &elapsed_counts,
                                   double since_ms) {
    wchar_t best = 0;
    double best_due = 0.0;
    double best_interval = 0.0;
    for (const auto &[timing_char, interval] : cfg.timing_chars) {
        if (interval <= 0) continue;
        long long &fired = elapsed_counts[timing_char];
        long long elapsed = static_cast<long long>(since_ms / interval);
        if (elapsed <= fired) continue;
        fired = std::max(fired, elapsed - std::max(1LL, static_cast<long long>(CATCH_UP_MS / interval)));
        double due = (fired + 1.0) * interval;
        if (!best || due < best_due || (due == best_due && interval > best_interval)) {
            best = timing_char;
            best_due = due;
            best_interval = interval;
        }
    }
    if (best) ++elapsed_counts[best];
    return best;
}

// Mouse events a program asked for, as triggers with a place (row 0 = status).
struct Placed { wchar_t trig; int r, c; };

class Mouse {
public:
    // Ask the terminal only for what the program wires: a terminal that
    // reports the mouse stops selecting text with it. True if this program
    // wires it as the last one did: then a stroke goes on over the switch.
    bool listen(const std::map<std::string, wchar_t> &wired) {
        if (wired == last_wired) return true;
        last_wired = wired;
        held = nullptr;
        const bool drag = wired.count("drag") || wired.count("rightdrag");
        terminal.listen_mouse(!wired.empty(), drag);
        return false;
    }

    void read(const std::map<std::string, wchar_t> &wired, const Grammar2D &g,
              int off_row, int off_col, std::deque<Placed> &out) {
        for (; !terminal.mouse.empty(); terminal.mouse.pop_front())
            take(terminal.mouse.front(), wired, g, off_row, off_col, out);
    }

private:
    void take(const Terminal::MouseEvent &e, const std::map<std::string, wchar_t> &wired, const Grammar2D &g,
              int off_row, int off_col, std::deque<Placed> &out) {
        const int r = e.r - off_row, c = e.c - off_col;
        auto emit = [&](const char *event, int rr, int cc) {
            auto it = wired.find(event);
            if (it != wired.end()) out.push_back({it->second, rr, cc});
        };
        if (e.kind == Terminal::MouseEvent::PRESS) {
            static const char *const pressed[] = {"left", "middle", "right", "wheelup", "wheeldown"};
            emit(pressed[e.button - 1], r, c);
            if (e.button == 1) held = "drag";
            if (e.button == 3) held = "rightdrag";
        } else if (e.kind == Terminal::MouseEvent::MOVE) {
            // A quick drag reports only some cells: walk the line between,
            // one event per tile entered.
            const int steps = std::max(std::abs(r - last_r), std::abs(c - last_c));
            auto it = held ? wired.find(held) : wired.end();
            const auto wh = g.tile_of(it != wired.end() ? it->second : 0);
            auto tile = [&](int rr, int cc) {
                return std::make_pair((rr - 1) / wh.second, cc / wh.first);
            };
            auto prev = tile(last_r, last_c);
            for (int i = 1; held && i <= steps; ++i) {
                int rr = last_r + static_cast<int>(std::lround(double(r - last_r) * i / steps));
                int cc = last_c + static_cast<int>(std::lround(double(c - last_c) * i / steps));
                if (tile(rr, cc) != prev) emit(held, rr, cc);
                prev = tile(rr, cc);
            }
        }
        if (e.kind == Terminal::MouseEvent::RELEASE && e.button != 2) held = nullptr;
        last_r = r;
        last_c = c;
    }

    std::map<std::string, wchar_t> last_wired;
    const char *held = nullptr;     // the event a move means now, if a button is down
    int last_r = 0, last_c = 0;
};

// Drawing happens in frames, not steps. A change waits up to FRAME_MS, so a
// burst that settles within it is seen only settled, and it is drawn at once
// when the engine is about to sleep past that anyway.
static const double FRAME_MS = 16.0;
static bool frame_due(bool undrawn, double waited_ms, int sleep_ms) {
    return undrawn && (sleep_ms < 0 || waited_ms + sleep_ms >= FRAME_MS);
}

// Input replay: read a previously-recorded trace and re-feed its triggers to
// the engine, letting normal rule selection decide what fires. Renders into
// a virtual viewport of the recorded screen size, requiring the host terminal
// to be at least that big. Detects divergence (different rule fired or score
// drift) automatically.
static int run_replay(const std::string &replay_path, int delay_ms,
                      const std::vector<uint64_t> &snapshot_steps,
                      const std::vector<uint64_t> &mem_snapshot_steps,
                      const std::unordered_set<std::pair<int,int>, hash_pair> &watch_cells,
                      const std::string &trace_out_path,
                      bool headless,
                      uint64_t max_steps,
                      const std::string &dump_screen_path,
                      const std::map<std::string, std::string> &param_overrides) {
    FILE *f = std::fopen(replay_path.c_str(), "r");
    if (!f) {
        std::fprintf(stderr, "Cannot open replay file: %s\n", replay_path.c_str());
        return 1;
    }

    // Parse header: "# zahradnice-trace vN", "# seed=N", "# screen=R,C"
    int rec_seed = 1, rec_rows = 24, rec_cols = 80, trace_version = 0;
    zg::Picture picture;        // where the run began, if not from its seeds
    bool resuming = false;
    char line[8192];
    long after_header = 0;
    while (std::fgets(line, sizeof(line), f)) {
        if (line[0] != '#') {
            std::fseek(f, after_header, SEEK_SET);
            break;
        }
        int v, r, c;
        if (std::sscanf(line, "# zahradnice-trace v%d", &v) == 1) trace_version = v;
        else if (std::sscanf(line, "# seed=%d", &v) == 1) rec_seed = v;
        else if (std::sscanf(line, "# screen=%d,%d", &r, &c) == 2) {
            rec_rows = r; rec_cols = c;
        } else if (std::strncmp(line, "# from=", 7) == 0) {
            const std::string path(line + 7, std::strcspn(line + 7, "\n"));
            zg::Picture p;
            if (!zg::load_picture(path, "", p, resuming)) { std::fclose(f); return 1; }
            picture = p;
        }
        after_header = std::ftell(f);
    }
    if (trace_version != 4) {
        std::fprintf(stderr, "Cannot replay a v%d trace; this build reads v4.\n", trace_version);
        std::fclose(f);
        return 1;
    }

    int host_row = 0, host_col = 0;
    if (!headless) {
        terminal.open();
        host_row = terminal.rows();
        host_col = terminal.cols();
        if (host_row < rec_rows || host_col < rec_cols) {
            terminal.close();
            std::fprintf(stderr, "Terminal too small for replay: have %dx%d, need at least %dx%d (resize and retry)\n",
                         host_row, host_col, rec_rows, rec_cols);
            std::fclose(f);
            return 2;
        }
    } else {
        host_row = rec_rows;
        host_col = rec_cols;
    }

    srand(rec_seed);
    srandom(rec_seed);

    Derivation w;
    HeadlessDisplay headless_display;
    if (headless) {
        headless_display.resize(rec_rows, rec_cols);
        w.set_display(&headless_display);
    } else {
        w.set_display(&terminal);
    }
    // --trace PATH alongside --replay: write a fresh trace from the replay
    // session (forwards `cellwrite` events when --trace-cell is set).
    FILE *trace_out_fp = nullptr;
    if (!trace_out_path.empty()) {
        trace_out_fp = std::fopen(trace_out_path.c_str(), "w");
        if (trace_out_fp) {
            std::setvbuf(trace_out_fp, nullptr, _IOLBF, 0);
            fprintf(trace_out_fp, "# zahradnice-trace v4\n");
            fprintf(trace_out_fp, "# seed=%d\n", rec_seed);
            fprintf(trace_out_fp, "# screen=%d,%d\n", rec_rows, rec_cols);
            w.set_trace_file(trace_out_fp);
        }
    }
    if (!watch_cells.empty()) {
        w.set_watch_cells(watch_cells);
    }
    std::unordered_map<std::string, Grammar2D> program_cache;
    Grammar2D *cur_cfg = nullptr;
    std::string cur_path;
    bool first_load = true;
    uint64_t events_processed = picture.steps;
    int score_seen = 0;   // score from recording (last seen in trace)
    int score_live = picture.score;   // score this replay has accumulated
    uint64_t diverged_at = 0;       // event_step of first divergence (0 = none)
    std::string div_rec_head, div_live_head;
    int div_rec_score = 0, div_live_score = 0;
    bool aborted = false;
    bool paused = false;
    std::wstring last_lhsa;
    std::string home;               // the program the run began with
    std::wstring caption;           // `#!`, kept by a program that has none
    Grammar2D::Fired fired = {};    // the last rule: it says why a program is loaded

    // Compute viewport offset for replay (centers the recorded viewport in host terminal)
    int rep_off_row = (host_row - rec_rows) / 2;
    int rep_off_col = (host_col - rec_cols) / 2;
    w.set_render_offset(rep_off_row, rep_off_col);
    terminal.set_window(rep_off_row + 1, rep_off_col, rec_rows - 1, rec_cols);

    auto take_replay_screenshot = [&]() {
        if (headless) return;  // step 6 will route to display->dump_*
        char ts[64];
        std::time_t t = std::time(nullptr);
        std::strftime(ts, sizeof(ts), "%Y%m%d_%H%M%S", std::localtime(&t));
        char fn[256];
        std::snprintf(fn, sizeof(fn), "replay_step%llu_%s",
                      (unsigned long long)events_processed, ts);
        std::string base(fn);
        take_screenshot(base + ".txt", rep_off_row, rep_off_col, rec_rows, rec_cols);
        save_picture(base + ".ansi", w, cur_path, score_live, 0, paused);
    };

    auto take_snapshot_at = [&](uint64_t step) {
        char fn[64];
        std::snprintf(fn, sizeof(fn), "snapshot_step%llu", (unsigned long long)step);
        std::string base(fn);
        if (headless) {
            std::wstring line = cur_cfg
                ? zg::format_status_line(caption, cur_cfg->help_text, score_live,
                                         static_cast<int>(events_processed),
                                         0, last_lhsa, rec_cols)
                : std::wstring();
            headless_display.set_status(line);
            headless_display.dump_text(base + ".txt");
            save_picture(base + ".ansi", w, cur_path, score_live, 0, paused);
        } else {
            take_screenshot(base + ".txt", rep_off_row, rep_off_col, rec_rows, rec_cols);
            save_picture(base + ".ansi", w, cur_path, score_live, 0, paused);
        }
    };
    auto take_memsnap_at = [&](uint64_t step) {
        char fn[64];
        std::snprintf(fn, sizeof(fn), "memsnap_step%llu.txt", (unsigned long long)step);
        FILE *mfp = std::fopen(fn, "w");
        if (!mfp) return;
        w.dump_memory(mfp, step);
        std::fclose(mfp);
    };
    std::set<uint64_t> snapshot_pending(snapshot_steps.begin(), snapshot_steps.end());
    std::set<uint64_t> memsnap_pending(mem_snapshot_steps.begin(), mem_snapshot_steps.end());

    // Unified status: cfg's #! template (left) + last-rule lhsa (right).
    // Interactive prepends a tag (PAUSED/DIV/phase) to the lhsa side so
    // state is still visible. Headless never calls this — uses the same
    // format_status_line via the headless dump path.
    auto render_status = [&](const char *phase) {
        if (headless || !cur_cfg) return;

        std::wstring tag;
        if (paused) tag = L"[PAUSED] ";
        else if (diverged_at) {
            wchar_t b[48];
            std::swprintf(b, 48, L"[DIV@%llu] ", (unsigned long long)diverged_at);
            tag = b;
        } else if (phase && phase[0] && std::strcmp(phase, "RUN") != 0) {
            tag = L"[";
            for (const char* c = phase; *c; ++c) tag.push_back(*c);
            tag += L"] ";
        }
        std::wstring rhs = tag + last_lhsa;

        std::wstring line = zg::format_status_line(caption, cur_cfg->help_text, score_live,
                                                   static_cast<int>(events_processed),
                                                   0, rhs, rec_cols);
        terminal.blank(rep_off_row, rep_off_col, rec_cols);
        terminal.print(rep_off_row, rep_off_col, line);
        terminal.show();
    };

    auto handle_key = [&](int k) {
        if (k == 27) { aborted = true; }
        else if (k == L' ') { paused = !paused; }
        else if (k == Terminal::F0 + 12) { take_replay_screenshot(); }
        else if (k == L'+') { delay_ms = (delay_ms <= 1) ? 0 : delay_ms / 2; }
        else if (k == L'-') { delay_ms = (delay_ms == 0) ? 1 : std::min(5000, delay_ms * 2); }
    };

    while (std::fgets(line, sizeof(line), f)) {
        size_t n = std::strlen(line);
        while (n > 0 && (line[n-1] == '\n' || line[n-1] == '\r')) line[--n] = 0;
        if (n == 0 || line[0] == '#') continue;

        // Pause loop: when paused, block until SPACE (resume) or n/RIGHT (step) or ESC
        while (!headless && paused && !aborted) {
            render_status("PAUSED");
            const int k = terminal.key(-1);
            if (k == Terminal::NONE) continue;
            if (k == L'n' || k == Terminal::RIGHT) break;  // single-step
            handle_key(k);
        }
        if (aborted) break;

        // Non-blocking input poll while running
        if (!headless) {
            handle_key(terminal.key(0));
            if (aborted) break;
        }

        if (std::strncmp(line, "program_load\t", 13) == 0) {
            char *saveptr = nullptr;
            strtok_r(line, "\t", &saveptr);             // "program_load"
            strtok_r(nullptr, "\t", &saveptr);          // step
            char *sc = strtok_r(nullptr, "\t", &saveptr);  // score
            char *pp = strtok_r(nullptr, "\t", &saveptr);  // path
            if (!pp) continue;
            if (sc) score_seen = std::atoi(sc);
            std::string p(pp);
            if (home.empty()) home = p;
            // As the live loop does it: `clear` starts the same program over on an
            // empty screen, a return tells the program who comes back.
            const std::string action = cur_cfg && fired.engine_action ? cur_cfg->getEngineAction(fired.sound) : "";
            const std::string came_from = !action.empty() && action != "clear" && p != cur_path ? cur_path : "";
            cur_path = p;

            auto it = program_cache.find(p);
            if (it == program_cache.end()) {
                Grammar2D cfg;
                if (p == home) cfg.param_overrides = param_overrides;
                if (!cfg.loadFromFile(p)) continue;
                program_cache.emplace(p, std::move(cfg));
            }
            cur_cfg = &program_cache.at(p);

            if (!cur_cfg->help.empty()) caption = cur_cfg->help;

            const auto [rows, cols] = cur_cfg->world(rec_rows, rec_cols);
            w.reset(*cur_cfg, rows, cols);
            w.init(first_load || action == "clear");
            first_load = false;
            if (resuming) picture.put(w);
            else w.start(came_from.empty() ? 0 : zg::entry_key(*cur_cfg, p, came_from));
            resuming = false;
            render_status("LOAD");
        } else if (std::strncmp(line, "program_unload\t", 15) == 0
                || std::strncmp(line, "program_reload\t", 15) == 0) {
            // No-op: next program_load handles state
        } else if (std::strncmp(line, "program_exit\t", 13) == 0) {
            break;
        } else if (std::strncmp(line, "screenshot\t", 11) == 0) {
            // Reproduce screenshot at this checkpoint with _replay suffix.
            // Recording: 'screenshot_YYYYMMDD_HHMMSS.{txt,ansi}'
            // Replay:    'screenshot_YYYYMMDD_HHMMSS_replay.{txt,ansi}'
            // External diff compares them. Ad-hoc lines (manually added to
            // trace before replay) work the same way.
            char *saveptr = nullptr;
            strtok_r(line, "\t", &saveptr);          // "screenshot"
            strtok_r(nullptr, "\t", &saveptr);       // step
            char *base = strtok_r(nullptr, "\t", &saveptr);
            if (base && *base && !headless) {
                terminal.show();  // ensure any pending engine writes are visible
                std::string b(base);
                take_screenshot(b + "_replay.txt",
                                rep_off_row, rep_off_col, rec_rows, rec_cols);
                save_picture(b + "_replay.ansi", w, cur_path, score_live, 0, paused);
            }
        } else if (std::strncmp(line, "apply\t", 6) == 0 && cur_cfg) {
            // Input replay: feed the recorded trigger to the engine; let normal
            // rule selection determine what fires. With seeded RNG and gating
            // (1 rule per keypress / non-zero-interval timing), the same input
            // sequence produces the same outcome until engine logic changes.
            char *saveptr = nullptr;
            strtok_r(line, "\t", &saveptr);             // "apply"
            char *step_s = strtok_r(nullptr, "\t", &saveptr); // step
            char *sc = strtok_r(nullptr, "\t", &saveptr);   // score
            char *src_s = strtok_r(nullptr, "\t", &saveptr); // src
            char *trig_s = strtok_r(nullptr, "\t", &saveptr); // trig
            strtok_r(nullptr, "\t", &saveptr);          // lhs
            strtok_r(nullptr, "\t", &saveptr);          // idx
            char *ro_s = strtok_r(nullptr, "\t", &saveptr); // ro
            char *co_s = strtok_r(nullptr, "\t", &saveptr); // co
            strtok_r(nullptr, "\t", &saveptr);          // src_line (v2)
            char *head_s = strtok_r(nullptr, "\t", &saveptr); // head
            if (!trig_s) continue;
            int rec_score = sc ? std::atoi(sc) : score_seen;
            score_seen = rec_score;

            char src_ch = (src_s && src_s[0] && src_s[0] != '-') ? src_s[0] : 0;
            wchar_t trig = 0;
            int got = std::mbtowc(&trig, trig_s, MB_CUR_MAX);
            if (got < 1) trig = static_cast<unsigned char>(trig_s[0]);

            fired = {};
            if (src_ch == 'm' && ro_s && co_s)
                w.step_at(trig, std::atoi(ro_s), std::atoi(co_s), score_live, &fired, src_ch);
            else
                w.step(trig, score_live, &fired, src_ch);
            last_lhsa = fired.lhsa;
            ++events_processed;
            if (max_steps > 0 && events_processed >= max_steps) {
                aborted = true;
            }

            // --replay-snapshot: capture a screenshot when the recorded step
            // matches a requested step. Uses the trace's step column directly,
            // which equals events_processed under deterministic replay.
            if ((!snapshot_pending.empty() || !memsnap_pending.empty()) && step_s) {
                uint64_t step_v = std::strtoull(step_s, nullptr, 10);
                auto sit = snapshot_pending.find(step_v);
                if (sit != snapshot_pending.end()) {
                    render_status(diverged_at ? "DIV" : "RUN");
                    take_snapshot_at(step_v);
                    snapshot_pending.erase(sit);
                }
                auto mit = memsnap_pending.find(step_v);
                if (mit != memsnap_pending.end()) {
                    take_memsnap_at(step_v);
                    memsnap_pending.erase(mit);
                }
            }

            // Internal divergence test: compare live rule head + score to recording.
            // First divergence is sticky — captured for status display.
            if (!diverged_at && head_s) {
                std::string rec_head = head_s;
                // wstring → string for comparison (assume ASCII rule heads;
                // non-ASCII chars compared by raw mbstowcs roundtrip would also work)
                std::string live_head;
                live_head.reserve(fired.lhsa.size());
                char mb[MB_CUR_MAX + 1];
                for (wchar_t wc : fired.lhsa) {
                    int n = std::wctomb(mb, wc);
                    if (n > 0) live_head.append(mb, n);
                }
                if (rec_head != live_head || rec_score != score_live) {
                    diverged_at = events_processed;
                    div_rec_head = rec_head;
                    div_live_head = live_head;
                    div_rec_score = rec_score;
                    div_live_score = score_live;
                    render_status("DIV");
                }
            }

            if ((events_processed & 63) == 0) render_status(diverged_at ? "DIV" : "RUN");
            if (delay_ms > 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms));
            }
        }
    }

    render_status(aborted ? "ABORTED" : "DONE");
    if (!headless) {
        terminal.key(2000);  // brief pause so user sees final state
        terminal.close();
    }
    std::fclose(f);
    if (trace_out_fp) std::fclose(trace_out_fp);

    if (diverged_at) {
        std::fprintf(stderr, "Replay diverged at event %llu: recorded rule '%s' score=%d; live rule '%s' score=%d\n",
                     static_cast<unsigned long long>(diverged_at), div_rec_head.c_str(), div_rec_score, div_live_head.c_str(), div_live_score);
        return 3;
    }
    if (aborted && max_steps > 0 && events_processed >= max_steps) {
        std::fprintf(stderr, "Replay stopped at --max-steps %llu, final score=%d\n",
                     static_cast<unsigned long long>(max_steps), score_live);
    } else if (aborted) {
        std::fprintf(stderr, "Replay aborted by user.\n");
    } else {
        std::fprintf(stderr, "Replay completed: %llu events, final score=%d\n",
                     static_cast<unsigned long long>(events_processed), score_live);
    }

    if (headless && !dump_screen_path.empty()) {
        std::wstring line = cur_cfg
            ? zg::format_status_line(caption, cur_cfg->help_text, score_live,
                                     static_cast<int>(events_processed),
                                     0, last_lhsa, rec_cols)
            : std::wstring();
        headless_display.set_status(line);
        zg::dump_screen_by_ext(headless_display, dump_screen_path);
    }
    return 0;
}

int main(int argc, char *argv[]) {
    setlocale(LC_ALL, "");
    // Keep %lf/%g byte-exact ("0.25" never "0,25"): fractional rule
    // weights are a file-format contract, not a locale preference.
    setlocale(LC_NUMERIC, "C");

    std::string config(".");
    std::string trace_path, stats_path, replay_path;
    int seed = 0;
    int replay_delay = 0;
    int screen_rows = 0, screen_cols = 0;
    std::vector<uint64_t> snapshot_steps;
    std::vector<uint64_t> mem_snapshot_steps;
    std::unordered_set<std::pair<int,int>, hash_pair> watch_cells;
    bool headless = false;
    std::string from_path, save_path;
    std::string input_arg;
    uint64_t max_steps = 0;
    std::string dump_screen_path;
    // Parameter overrides live at process level, not in the loaded grammar:
    // they must survive a #program switch, a `clear` and an `x` reload.
    std::map<std::string, std::string> param_overrides;

    auto needs_value = [&](int i) -> bool {
        if (i + 1 >= argc) {
            std::fprintf(stderr, "missing value for %s\n", argv[i]);
            return false;
        }
        return true;
    };

    bool seen_positional = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "-h" || a == "--help") {
            std::fputs(
                "Usage: ./zahradnice [program] [options]\n"
                "  program              Program path (default: current directory)\n"
                "  --seed N             Random seed (default: time-based)\n"
                "  --trace PATH         Write event trace\n"
                "  --stats PATH         Write per-rule stats summary\n"
                "  --replay PATH        Replay a recorded trace; ignores other options\n"
                "  --replay-delay MS    Delay between replay events (default 0)\n"
                "  --replay-snapshot S  Comma-separated trace steps to screenshot during replay\n"
                "  --mem-snapshot S     Comma-separated steps to dump memory[] to memsnap_step<N>.txt\n"
                "  --trace-cell R,C[,R,C...]  Watched cells; emit `cellwrite` events into the trace\n"
                "  --from FILE          Start from a picture (--save, or the .ansi of F12), not from the\n"
                "                       seeds; without a program, the one in the picture\n"
                "  --save FILE          Go on from FILE if it is there, and leave a new one at the end\n"
                "  --screen R,C         Constrain engine to RxC viewport (≤ actual terminal)\n"
                "  --headless           No terminal (engine still runs)\n"
                "  --input STR          Headless: drive engine with STR (one trigger char per byte)\n"
                "  --input @PATH        Headless: read trigger string from PATH (whitespace stripped)\n"
                "                       Use `~` for SPACE (raw spaces are stripped for readability).\n"
                "  --max-steps N        Stop after N applied rules (matches trace step column)\n"
                "  --dump-screen PATH   On exit, write final screen. PATH=`-` is stdout\n"
                "                       (auto-detect ANSI vs plain via isatty); `-.ansi`/`-.txt`\n"
                "                       force the format. Default in --headless mode is `-`.\n", stdout);
            return 0;
        } else if (a == "--seed") { if (!needs_value(i)) return 1; seed = std::atoi(argv[++i]); }
        else if (a == "--trace") { if (!needs_value(i)) return 1; trace_path = argv[++i]; }
        else if (a == "--stats") { if (!needs_value(i)) return 1; stats_path = argv[++i]; }
        else if (a == "--param") {
            if (!needs_value(i)) return 1;
            std::string kv = argv[++i];
            size_t eq = kv.find('=');
            if (eq == std::string::npos || eq == 0) {
                std::fprintf(stderr, "--param expects NAME=VALUE\n");
                return 1;
            }
            param_overrides[kv.substr(0, eq)] = kv.substr(eq + 1);
        }
        else if (a == "--replay") { if (!needs_value(i)) return 1; replay_path = argv[++i]; }
        else if (a == "--replay-delay") { if (!needs_value(i)) return 1; replay_delay = std::atoi(argv[++i]); }
        else if (a == "--replay-snapshot") {
            if (!needs_value(i)) return 1;
            const char *p = argv[++i];
            char *endp;
            while (*p) {
                while (*p == ',' || *p == ' ') ++p;
                if (!*p) break;
                unsigned long long v = std::strtoull(p, &endp, 10);
                if (endp == p) {
                    std::fprintf(stderr, "bad --replay-snapshot value, expected comma-separated step numbers\n");
                    return 1;
                }
                snapshot_steps.push_back(static_cast<uint64_t>(v));
                p = endp;
            }
        }
        else if (a == "--mem-snapshot") {
            if (!needs_value(i)) return 1;
            const char *p = argv[++i];
            char *endp;
            while (*p) {
                while (*p == ',' || *p == ' ') ++p;
                if (!*p) break;
                unsigned long long v = std::strtoull(p, &endp, 10);
                if (endp == p) {
                    std::fprintf(stderr, "bad --mem-snapshot value, expected comma-separated step numbers\n");
                    return 1;
                }
                mem_snapshot_steps.push_back(static_cast<uint64_t>(v));
                p = endp;
            }
        }
        else if (a == "--trace-cell") {
            if (!needs_value(i)) return 1;
            // Flat comma/space-separated ints, paired as (r, c). Odd count = error.
            const char *p = argv[++i];
            char *endp;
            std::vector<int> ints;
            while (*p) {
                while (*p == ',' || *p == ' ') ++p;
                if (!*p) break;
                long v = std::strtol(p, &endp, 10);
                if (endp == p) {
                    std::fprintf(stderr, "bad --trace-cell value, expected comma-separated integers (r,c,r,c,...)\n");
                    return 1;
                }
                ints.push_back(static_cast<int>(v));
                p = endp;
            }
            if (ints.size() % 2 != 0) {
                std::fprintf(stderr, "--trace-cell needs an even number of integers (r,c pairs)\n");
                return 1;
            }
            for (size_t k = 0; k + 1 < ints.size(); k += 2) {
                watch_cells.insert({ints[k], ints[k+1]});
            }
        }
        else if (a == "--headless") { headless = true; }
        else if (a == "--input") { if (!needs_value(i)) return 1; input_arg = argv[++i]; }
        else if (a == "--max-steps") { if (!needs_value(i)) return 1; max_steps = std::strtoull(argv[++i], nullptr, 10); }
        else if (a == "--from") { if (!needs_value(i)) return 1; from_path = argv[++i]; }
        else if (a == "--save") { if (!needs_value(i)) return 1; save_path = argv[++i]; }
        else if (a == "--dump-screen") { if (!needs_value(i)) return 1; dump_screen_path = argv[++i]; }
        else if (a == "--screen") {
            if (!needs_value(i)) return 1;
            if (std::sscanf(argv[++i], "%d,%d", &screen_rows, &screen_cols) != 2
                || screen_rows < 2 || screen_cols < 2) {
                std::fprintf(stderr, "bad --screen value, expected R,C with R,C >= 2\n");
                return 1;
            }
        }
        else if (!a.empty() && a[0] == '-') {
            std::fprintf(stderr, "unknown option: %s\n", a.c_str());
            return 1;
        } else if (!seen_positional) {
            config = a;
            seen_positional = true;
        } else {
            std::fprintf(stderr, "extra positional argument: %s\n", a.c_str());
            return 1;
        }
    }

    // Without --replay the runner picks the defaults: they depend on the program.
    if (headless && !replay_path.empty() && dump_screen_path.empty()) dump_screen_path = "-";

    if (!replay_path.empty()) {
        return run_replay(replay_path, replay_delay, snapshot_steps,
                          mem_snapshot_steps, watch_cells, trace_path, headless, max_steps,
                          dump_screen_path, param_overrides);
    }

    if (headless) {
        zg::HeadlessOptions opts;
        if (seen_positional || (from_path.empty() && save_path.empty()))
            opts.config_path = resolve_program_path(config, "");
        opts.from_path   = from_path;
        opts.save_path   = save_path;
        opts.input_arg   = input_arg;
        opts.trace_path  = trace_path;
        opts.stats_path  = stats_path;
        opts.dump_path   = dump_screen_path;
        opts.seed        = seed;
        opts.rows        = (screen_rows > 0) ? screen_rows : 24;
        opts.cols        = (screen_cols > 0) ? screen_cols : 80;
        opts.max_steps   = max_steps;
        opts.watch_cells = watch_cells;
        opts.params      = param_overrides;
        return zg::run_headless_input(opts);
    }

    if (!input_arg.empty()) {
        std::fprintf(stderr, "--input requires --headless (live keyboard mode is the default)\n");
        return 1;
    }

    zg::Picture picture;
    bool resuming = false;
    if (!zg::load_picture(from_path, save_path, picture, resuming)) return 1;
    if (resuming) {
        screen_rows = picture.rows;
        screen_cols = picture.cols;
        if (!seen_positional) config = picture.program;
    }
    config = resolve_program_path(config, "");

    // `--param` applies to the program named on the command line and to no
    // other. A menu's entries are commonly thin wrappers that differ only by
    // the value they set before including a shared core (GRAMMAR.md,
    // "Parameters"); a process-wide override would silently flatten every one
    // of them to the same thing. To parameterize a child, run the child.
    const std::string initial_config = config;
    if (resuming) config = picture.program;

    // Open instrumentation log files (no-op if flags unset)
    FILE* trace_fp = nullptr;
    FILE* stats_fp = nullptr;
    if (!trace_path.empty()) {
        trace_fp = std::fopen(trace_path.c_str(), "w");
        if (trace_fp) std::setvbuf(trace_fp, nullptr, _IOLBF, 0);
    }
    if (!stats_path.empty()) {
        stats_fp = std::fopen(stats_path.c_str(), "w");
    }

    if (Mix_OpenAudio(44100, MIX_DEFAULT_FORMAT, 2, 1024) < 0) {
        //cannot initialize sounds
    }

    Mix_AllocateChannels(32);

    struct sigaction leave = {};    // no SA_RESTART: the wait for a key must end
    leave.sa_handler = on_hang_up;
    sigaction(SIGHUP, &leave, nullptr);
    sigaction(SIGTERM, &leave, nullptr);

    int score = picture.score;
    int moves = picture.moves;
    bool started = false;

    int actual_seed = (seed == 0) ? static_cast<int>(time(0)) : seed;
    srand(actual_seed);
    srandom(actual_seed);  // POSIX random() has separate state from rand()

    int row, col;

    terminal.open();
    Mouse mouse;
    std::deque<Placed> clicks;  // mouse events not yet stepped

    Derivation w;
    w.set_display(&terminal);
    w.set_trace_file(trace_fp);
    w.set_stats_file(stats_fp);
    if (!watch_cells.empty()) {
        if (!trace_fp) {
            std::fprintf(stderr, "warning: --trace-cell requires --trace; cellwrite events will not be emitted\n");
        }
        w.set_watch_cells(watch_cells);
    }
    if (!mem_snapshot_steps.empty()) {
        std::fprintf(stderr, "warning: --mem-snapshot only fires during --replay; ignored in record mode\n");
    }

    // Compute viewport size + centering offset from --screen vs actual terminal
    const int actual_row = terminal.rows(), actual_col = terminal.cols();
    // A picture may be larger than the window on it, if its program says whom to follow.
    int world_row = (screen_rows > 0) ? screen_rows : actual_row;
    int world_col = (screen_cols > 0) ? screen_cols : actual_col;
    const int eff_row = std::min(world_row, actual_row), eff_col = std::min(world_col, actual_col);
    if (Grammar2D peek; (world_row > eff_row || world_col > eff_col)
                        && !(resuming && peek.loadFromFile(config) && peek.follow)) {
        terminal.close();
        std::fprintf(stderr, "%s%d,%d, exceeds actual terminal %dx%d; resize and retry\n",
                     (resuming ? "the picture, " : "--screen "), screen_rows, screen_cols, actual_row, actual_col);
        return 1;
    }
    int off_row = (actual_row - eff_row) / 2;
    int off_col = (actual_col - eff_col) / 2;
    w.set_render_offset(off_row, off_col);
    terminal.set_window(off_row + 1, off_col, eff_row - 1, eff_col);
    int top = 0, left = 0;          // rows and columns of the world before the window

    // Trace header: tool version, seed, viewport dimensions (constrained or actual)
    if (trace_fp) {
        fprintf(trace_fp, "# zahradnice-trace v4\n");
        fprintf(trace_fp, "# seed=%d\n", actual_seed);
        fprintf(trace_fp, "# screen=%d,%d\n", world_row, world_col);
        // Only the overrides: this header is written before any program is
        // loaded, and an interactive session may visit several. The resolved
        // per-program vector is in the headless trace, which is what the
        // analyzers read.
        for (const auto &[name, value] : param_overrides)
            fprintf(trace_fp, "# param %s=%s\n", name.c_str(), value.c_str());
        if (resuming) fprintf(trace_fp, "# from=%s\n", (from_path.empty() ? save_path : from_path).c_str());
    }

    std::string prev_config;  // For program_unload markers
    std::string came_from;  // the program just left, for the next start()

    // Program caching
    std::unordered_map<std::string, Grammar2D> program_cache;
    std::unordered_map<std::string, std::unordered_map<wchar_t, std::shared_ptr<sample>>> sound_cache;

    bool clear = true;  // Clear on first program load
    bool err = 0;
    bool paused = picture.paused;
    bool was_running = false;  // Track if we were running when switching programs

    std::wstring preserved_rule_lhsa;  // Preserve only display info across switches

    // Programs are changed from inside: F4 puts the world aside and shows the
    // source to programs/edit.cfg, a program like any other. See GRAMMAR.md, "Changing programs".
    static const std::string EDITOR = "programs/edit.cfg";
    zg::use_changes = true;
    std::map<std::string, std::string> callers;     // who was left for whom: {caller}
    std::string source;                             // to be shown, not run
    // Said in place of the last rule, which a busy program would overwrite at once.
    std::wstring notice;
    std::chrono::steady_clock::time_point notice_ends;
    auto tell = [&](const std::string& s) {
        notice = from_utf8(s);
        notice_ends = std::chrono::steady_clock::now() + std::chrono::seconds(4);
    };
    auto show_source = [&](const std::string& path, const std::string& reader) {
        std::string text;
        Grammar2D r;
        // One of our own that is not there yet is an empty page.
        if (!read_file(zg::changed(path), text) && zg::change_of(path) != path) { tell("no " + path); return false; }
        if (!r.loadFromFile(reader)) { tell("no " + reader); return false; }
        const auto needs = zg::needs(text), has = r.world(eff_row, eff_col);
        if (needs.first > has.first || needs.second > has.second) { tell("too large for its #world: " + path); return false; }
        source = path;
        return true;
    };

    std::string why;                // the program gave up
    while (config != "quit") {
        if (!prev_config.empty() && config != prev_config && !resuming) callers[config] = prev_config;
        // Mark program transition: unload previous, load new
        if (!prev_config.empty()) {
            w.log_program_unload(prev_config, score);
            w.dump_stats_for_program(prev_config);
        }
        w.log_program_load(config, score);
        prev_config = config;

        std::unordered_map<wchar_t, long long> elapsed_counts;  // Track elapsed counts per timing char
        bool success = true;
        bool quiet = false;  // last trigger applied nothing: screen is a fixed point

        Grammar2D cfg;
        std::unordered_map<wchar_t, std::shared_ptr<sample>> sounds;

        // Check if program is cached
        auto cache_it = program_cache.find(config);
        if (cache_it != program_cache.end()) {
            // Use cached program
            cfg = cache_it->second;
            sounds = sound_cache[config];
        } else {
            // Load and cache new program. Overrides reach the top-level
            // program only, so the path alone still keys the cache.
            if (config == initial_config) cfg.param_overrides = param_overrides;
            if (callers.count(config)) cfg.param_overrides["caller"] = zg::path_from(config, callers[config]);
            if (cfg.loadFromFile(config) == false) {
                // Spoilt by its own author, or not begun: to the source.
                struct stat there;
                const bool begun = stat(zg::changed(config).c_str(), &there) == 0;
                if (config != EDITOR && (zg::changed(config) != config || (zg::change_of(config) == config && callers.count(config)))
                    && show_source(config, EDITOR)) {
                    tell(!begun ? "a new program" : cfg.load_error.empty() ? "cannot be read" : cfg.load_error);
                    resuming = false;
                    was_running = true;
                    callers[EDITOR] = config;
                    config = EDITOR;
                    continue;
                }
                std::fprintf(stderr, "Program %s not found, exiting.\n", config.c_str());
                err = 1;
                break;
            }

            // Get program directory for sound path resolution
            std::string program_dir = ".";
            size_t last_slash = config.find_last_of("/");
            if (last_slash != std::string::npos) {
                program_dir = config.substr(0, last_slash);
            }

            // Load sounds from pre-parsed paths with proper resolution
            for (const auto& sound_entry : cfg.sound_paths) {
                std::string resolved_path = resolve_sound_path(sound_entry.second, program_dir);
                sounds.insert({sound_entry.first, std::make_shared<sample>(resolved_path, 100)});
            }

            // Cache the loaded program and sounds
            if (!cfg.params.count("caller")) {
                program_cache[config] = cfg;
                sound_cache[config] = sounds;
            }
        }

        // Initialize elapsed counts for all timing characters
        for (const auto& [timing_char, interval] : cfg.timing_chars) {
            elapsed_counts[timing_char] = 0;
        }

        // Initialize statusline template for this program
        current_help_text = cfg.help_text;
        if (!cfg.help.empty()) {
            active_statusline_template = cfg.help;
        }

        // Control key translation handled by reverse dictionary mappings

        // A world brought back is as large as it was.
        std::tie(row, col) = resuming ? std::make_pair(picture.rows, picture.cols) : cfg.world(eff_row, eff_col);
        top = left = 0;
        w.set_render_offset(off_row, off_col);

        //top row reserved as status line
        w.reset(cfg, row, col);
        w.init(clear || resuming || !source.empty());
        if (!source.empty()) {
            std::string text;
            read_file(zg::changed(source), text);
            zg::put_text(text, w);
            source.clear();
        }
        clear = false;  // Subsequent program switches preserve state
        if (resuming) picture.put(w);
        else w.start(came_from.empty() ? 0 : zg::entry_key(cfg, config, came_from));
        came_from.clear();
        resuming = false;

        // Restore running state after program switch
        if (was_running) {
            paused = false;
        }
        if (!mouse.listen(cfg.mouse)) clicks.clear();

        wchar_t wch = L' ';

        Grammar2D::Fired rule = {};  // Initialize fresh rule for each program
        // Restore preserved display info
        rule.lhsa = preserved_rule_lhsa;

        // The window goes along with the one it follows, and no further than it must.
        auto move_window = [&]() {
            if (w.followed() < 0) return;
            const int r = w.followed() / col, c = w.followed() % col;
            const int t = std::clamp(top, r - (eff_row - 1), r - 1), l = std::clamp(left, c - (eff_col - 1), c);
            if (t == top && l == left) return;
            top = t;
            left = l;
            w.set_render_offset(off_row - top, off_col - left);
            w.redraw();
        };

        auto draw_frame = [&]() {
            move_window();
            // print status using template system (row 0 of the centred viewport)
            terminal.blank(off_row, off_col, eff_col);

            // Render left part (template content)
            std::wstring left_content = render_statusline(
                score, static_cast<int>(w.get_event_step()), moves);

            // Render right part (rule display)
            std::wstring lhsa_truncated = std::chrono::steady_clock::now() < notice_ends ? notice : rule.lhsa;
            int display_width = wcswidth(lhsa_truncated.c_str(), lhsa_truncated.length());
            if (display_width < 0) display_width = lhsa_truncated.length(); // fallback for non-printable chars

            // Ensure space for rule display
            int max_left_width = eff_col - display_width - 1;
            int left_display_width = wcswidth(left_content.c_str(), left_content.length());
            if (left_display_width < 0) left_display_width = left_content.length();

            if (max_left_width > 0 && left_display_width > max_left_width) {
                // Truncate to fit, being careful with wide characters
                std::wstring truncated;
                int width = 0;
                for (wchar_t wc : left_content) {
                    int char_width = wcwidth(wc);
                    if (char_width < 0) char_width = 1;
                    if (width + char_width > max_left_width) break;
                    truncated += wc;
                    width += char_width;
                }
                left_content = truncated;
            }

            // Display left content using wide character function
            if (max_left_width > 0) {
                terminal.print(off_row, off_col, left_content);
            }

            // Display right content (rule) - shift one char left to keep cursor on top row
            if (display_width > 0 && display_width < eff_col) {
                int start_col = eff_col - display_width - 1;  // Shift one position left
                if (start_col >= 0) {
                    terminal.print(off_row, off_col + start_col, lhsa_truncated);
                }
            }
            terminal.show();
        };
        bool undrawn = true;
        auto undrawn_since = std::chrono::steady_clock::now();
        auto touch_frame = [&]() {
            if (!undrawn) undrawn_since = std::chrono::steady_clock::now();
            undrawn = true;
        };

        auto start = std::chrono::steady_clock::now();

        while (true) {
            // switch programs if requested (check first)
            if (success && rule.load && rule.sound != 0) {
                // Look up program path from dictionary
                auto it = cfg.program_paths.find(rule.sound);
                if (it != cfg.program_paths.end()) {
                    std::string new_program = it->second;
                    // Track if we were running when switching
                    was_running = !paused;
                    config = resolve_program_path(new_program, config);
                    break;
                }
            }
            // Sound playing is now handled in the rule application section

            // Wait for a key rather than spin when there is nothing to
            // do; a keypress still wakes us at once.
            int sleep_ms = !clicks.empty() ? 0 : paused ? -1
                         : idle_timeout_ms(cfg, elapsed_counts, start, quiet);
            if (undrawn) {
                std::chrono::duration<double, std::milli> waited =
                    std::chrono::steady_clock::now() - undrawn_since;
                if (frame_due(undrawn, waited.count(), sleep_ms)) {
                    draw_frame();
                    undrawn = false;
                }
            }

            int key = terminal.key(sleep_ms);
            if (key == Terminal::MOUSE) {
                mouse.read(cfg.mouse, cfg, off_row - top, off_col - left, clicks);
                std::erase_if(clicks, [&](const Placed& p) { return p.r <= top || p.r >= top + eff_row; });
                key = Terminal::NONE;
            }
            wch = key;
            if (key != Terminal::NONE && key & Terminal::TEXT) {     // a letter, and not the key of its number
                w.set_letter(key & ~Terminal::TEXT);
                wch = L'?';
            } else {
                w.set_letter(0);
            }
            // A key goes ahead of queued mouse events, clocks after them.
            Placed click = {0, -1, -1};
            if (key == Terminal::NONE && !clicks.empty()) {
                click = clicks.front();
                clicks.pop_front();
                wch = click.trig;
            }
            const bool placed = click.trig != 0;

            // Track if this was real user input (not timing event)
            bool user_input = key != Terminal::NONE || placed;

            //time lapse
            if (!user_input) {
                wch = 0;
                auto stop = std::chrono::steady_clock::now();
                std::chrono::duration<double, std::milli> duration = stop - start;

                // First check interval-based timing (overdue events get priority)
                wch = next_interval_clock(cfg, elapsed_counts, duration.count());

                // Only if no interval timing fired, check immediate timing.
                // A quiet screen disarms it: it would fail again, unchanged.
                if (wch == 0 && !quiet) {
                    for (const auto& [timing_char, interval] : cfg.timing_chars) {
                        if (interval == 0) {
                            wch = timing_char;
                            break;
                        }
                    }
                }
            }

            // Emergency exit (ESC) - always works, bypasses all control systems
            if(wch == 27 || hung_up) { // ESC key, or nobody is there any more
                config = "quit";
                break;
            }

            // Global screenshot feature (F12) - always available
            // Takes both plain text and colored screenshots
            if(wch == Terminal::F0 + 12) {
                draw_frame();  // the shot reads the terminal's copy
                // Generate timestamp-based filenames
                std::time_t t = std::time(nullptr);
                char timestamp_base[100];
                std::strftime(timestamp_base, sizeof(timestamp_base), "screenshot_%Y%m%d_%H%M%S", std::localtime(&t));

                std::string txt_filename = std::string(timestamp_base) + ".txt";
                std::string ansi_filename = std::string(timestamp_base) + ".ansi";

                bool txt_success = take_screenshot(txt_filename,
                                                   off_row, off_col, eff_row, eff_col);
                bool ansi_success = save_picture(ansi_filename, w, config, score, moves, paused);

                // And under a name that a menu can know: `load ../user/world.ansi`.
                save_picture("user/world.ansi", w, config, score, moves, paused, callers.count(config) ? callers[config] : "");

                if (txt_success || ansi_success) {
                    // Set feedback message to be displayed in next loop iteration
                    tell("Screenshot saved");
                    touch_frame();
                    // Log as event for replay parity
                    if (trace_fp) {
                        std::fprintf(trace_fp, "screenshot\t%llu\t%s\n",
                                     (unsigned long long)w.get_event_step(),
                                     timestamp_base);
                    }
                }
            }

            if (wch == Terminal::F0 + 4) {
                if (!show_source(config, EDITOR)) {
                    touch_frame();
                } else if (!save_picture(zg::change_of(config + ".ansi"), w, config, score, moves, paused,
                                         callers.count(config) ? callers[config] : "")) {
                    tell("cannot write");
                    source.clear();
                    touch_frame();
                } else {
                    was_running = true;
                    callers[EDITOR] = config;
                    config = EDITOR;
                    break;
                }
            }

            // Apply a single rule (counts as a step) or handle timing
            {
                rule.sound = 0;
                std::vector<wchar_t> applied_sounds;
                success = placed ? w.step_at(wch, click.r, click.c, score, &rule, 'm')
                                 : w.step(wch, score, &rule, user_input ? 'k' : 't');
                if (success && rule.sound != 0) applied_sounds.push_back(rule.sound);
                if (success) {
                    touch_frame();
                    // Increment moves counter only for successful user input
                    if (user_input) {
                        ++moves;
                    }
                    // Preserve rule display info across program switches
                    preserved_rule_lhsa = rule.lhsa;

                    // Handle rule-based engine actions (counts as moves, unlike direct actions)
                    if (rule.engine_action && rule.sound != 0) {
                        std::string action = cfg.getEngineAction(rule.sound);
                        if (action == "pause") {
                            paused = !paused;  // Toggle pause state
                        } else if (action == "clear") {
                            // Clear screen and restart current program with its starting symbols
                            // Treat as unload+load of same path so stats reset cleanly
                            w.log_program_unload(config, score);
                            w.dump_stats_for_program(config);
                            w.log_program_load(config, score);
                            std::tie(row, col) = cfg.world(eff_row, eff_col);   // a world brought back may have had another
                            top = left = 0;
                            w.set_render_offset(off_row, off_col);
                            w.reset(cfg, row, col);
                            w.init(true);
                            w.start();  // Start the derivation
                        } else if (action.compare(0, 5, "save ") == 0 || action.compare(0, 5, "load ") == 0) {
                            const std::string path = resolve_program_path(action.substr(5), config);
                            const bool world = path.ends_with(".ansi");
                            if (action[0] == 's') {
                                const bool ok = world ? save_picture(zg::change_of(path), w, config, score, moves, paused)
                                                      : zg::write_whole(zg::change_of(path), zg::text_of(w));
                                tell((ok ? "saved " : "cannot write ") + zg::change_of(path));
                                program_cache.clear();
                                sound_cache.clear();
                            } else if (!world) {
                                if (show_source(path, config)) break;
                            } else if (zg::Picture p; p.read(zg::changed(path))) {
                                picture = p;
                                score = p.score;
                                moves = p.moves;
                                was_running = !p.paused;
                                paused = p.paused;
                                config = p.program;
                                if (!p.caller.empty()) callers[config] = p.caller;
                                resuming = true;
                                break;
                            } else {
                                // No world was put aside: it begins. Nor a program: back to who wanted it.
                                const std::string program = path.substr(0, path.size() - 5);
                                struct stat there;
                                const bool begun = stat(zg::changed(program).c_str(), &there) == 0;
                                if (!begun && !callers.count(program)) { tell("no such world: " + path); continue; }
                                config = begun ? program : callers[program];
                                clear = true;
                                break;
                            }
                        } else if (const std::string to = zg::leave_for(action, config, initial_config);
                                   !to.empty()) {
                            if (to != config) came_from = config;
                            why = zg::quit_reason(action);
                            config = to;
                            break;
                        }
                    }

                    // Play all sounds from applied rules
                    for (wchar_t sound_char : applied_sounds) {
                        auto it = sounds.find(sound_char);
                        if (it != sounds.end()) {
                            it->second->play();
                        }
                    }
                }
                // A screen the free-running trigger could not move is a fixed
                // point: nothing but a key or an interval event can change it.
                if (success) {
                    quiet = false;
                } else {
                    auto tit = cfg.timing_chars.find(wch);
                    if (tit != cfg.timing_chars.end() && tit->second == 0) quiet = true;
                }
            }

        }
    }

    mouse.listen({});
    const bool saved = err || save_path.empty()
        || save_picture(save_path, w, prev_config, score, moves, paused);
    terminal.close();
    if (!saved) {
        std::fprintf(stderr, "Cannot write %s\n", save_path.c_str());
        err = 1;
    }
    if (!why.empty()) {
        std::fprintf(stderr, "%s\n", why.c_str());
        err = 1;
    }

    Mix_CloseAudio();
    Mix_Quit();

    // Final instrumentation: unload last program, dump its stats, log exit
    if (!prev_config.empty()) {
        w.log_program_unload(prev_config, score);
        w.dump_stats_for_program(prev_config);
    }
    w.log_program_exit(score);
    if (trace_fp) std::fclose(trace_fp);
    if (stats_fp) std::fclose(stats_fp);

    return err;
}
