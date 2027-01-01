#include "headless_runner.h"
#include "picture.h"
#include "status.h"
#include "wide_io.h"

#include <algorithm>
#include <cstdio>
#include <cctype>
#include <cstdlib>
#include <ctime>
#include <tuple>
#include <vector>
#include <unistd.h>

namespace zg {

bool prepare_input_string(const std::string& arg, std::string& out) {
    std::string raw;
    if (arg == "@-") {
        raw = read_all(stdin);
    } else if (!arg.empty() && arg[0] == '@') {
        if (!read_file(arg.substr(1), raw)) {
            std::fprintf(stderr, "Cannot open --input file: %s\n", arg.substr(1).c_str());
            return false;
        }
    } else {
        raw = arg;
    }
    out.clear();
    out.reserve(raw.size());
    for (char c : raw) {
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') continue;
        out.push_back(c == '~' ? ' ' : c);
    }
    return true;
}

void dump_screen_by_ext(const HeadlessDisplay& d, const std::string& path) {
    bool to_stdout = (path == "-" || path == "-.ansi" || path == "-.txt");
    bool ansi;
    if (path == "-.ansi")     ansi = true;
    else if (path == "-.txt") ansi = false;
    else if (path == "-")     ansi = isatty(STDOUT_FILENO);
    else                      ansi = (path.size() >= 5
                                      && path.compare(path.size() - 5, 5, ".ansi") == 0);
    std::string actual = to_stdout ? "-" : path;
    if (ansi) d.dump_ansi(actual);
    else      d.dump_text(actual);
}

int run_headless_input(const HeadlessOptions& given) {
    HeadlessOptions opts = given;
    Picture picture;
    bool resuming = false;
    if (!load_picture(opts.from_path, opts.save_path, picture, resuming)) return 1;
    if (resuming) {
        opts.rows = picture.rows;
        opts.cols = picture.cols;
        if (opts.config_path.empty()) opts.config_path = picture.program;
    }
    const std::string initial_config = opts.config_path;

    // Re-parsed on every entry rather than cached the way the curses front end
    // does it: a headless run enters a handful of programs, a Grammar2D holds
    // nothing that must survive between entries, and caching them measured 8
    // bytes of binary either way. The interactive cache is there for latency
    // this path does not have.
    auto load_program = [&](const std::string& path, Grammar2D& g) -> bool {
        // --param reaches the program named on the command line and no other,
        // so a menu's wrapper entries keep the values they set themselves.
        if (path == initial_config) g.param_overrides = opts.params;
        return g.loadFromFile(path);
    };

    Grammar2D cfg;
    if (!load_program(initial_config, cfg)) {
        std::fprintf(stderr, "Cannot load program: %s\n", initial_config.c_str());
        return 1;
    }

    // A program that prints is a filter: stdout is its own, and unless the input
    // is spelled out, its clocks run by themselves and stdin holds only keys.
    std::string text;
    bool prints = false;
    for (const auto& [ch, action] : cfg.engine_actions) prints |= print_text(action, text);
    const bool filter = prints && !opts.stream && opts.input_arg.empty();
    if (!prints && opts.dump_path.empty()) opts.dump_path = "-";
    std::string input_str;
    if (!filter && !opts.stream) {
        if (opts.input_arg.empty() && !isatty(STDIN_FILENO)) opts.input_arg = "@-";
        if (opts.input_arg.empty()) {
            std::fprintf(stderr, "no input source (pipe stdin or pass --input STR / @PATH)\n");
            return 1;
        }
        if (!prepare_input_string(opts.input_arg, input_str)) return 1;
    }
    // By the line even into a pipe: rewriting is slow and writing is not, and the
    // reader gets a line when it is there, as we learn that he has left.
    std::setvbuf(stdout, nullptr, _IOLBF, BUFSIZ);

    int actual_seed = (opts.seed == 0) ? static_cast<int>(time(0)) : opts.seed;
    srand(actual_seed);
    srandom(actual_seed);

    Derivation w;
    HeadlessDisplay disp;
    std::pair<int, int> world(opts.rows, opts.cols);
    disp.resize(world.first, world.second);
    w.set_display(&disp);
    w.set_incremental(!opts.scan);

    FILE* trace_fp = nullptr;
    if (!opts.trace_path.empty()) {
        trace_fp = std::fopen(opts.trace_path.c_str(), "w");
        if (trace_fp) {
            std::setvbuf(trace_fp, nullptr, _IOLBF, 0);
            w.set_trace_file(trace_fp);
            std::fprintf(trace_fp, "# zahradnice-trace v4\n");
            std::fprintf(trace_fp, "# seed=%d\n", actual_seed);
            std::fprintf(trace_fp, "# screen=%d,%d\n", opts.rows, opts.cols);
            // Provenance: with parameters a run is no longer determined by the
            // top-level path alone. An analyzer re-parses the program to map
            // src_line -> rule, so it needs the resolved values and the exact
            // files that were spliced.
            for (const auto& [name, value] : cfg.params)
                std::fprintf(trace_fp, "# param %s=%s\n", name.c_str(), value.c_str());
            for (const auto& path : cfg.resolved_includes)
                std::fprintf(trace_fp, "# include %s\n", path.c_str());
            if (resuming)
                std::fprintf(trace_fp, "# from=%s\n", opts.from_path.empty()
                             ? opts.save_path.c_str() : opts.from_path.c_str());
        }
    }
    FILE* stats_fp = nullptr;
    if (!opts.stats_path.empty()) {
        stats_fp = std::fopen(opts.stats_path.c_str(), "w");
        if (stats_fp) {
            std::setvbuf(stats_fp, nullptr, _IOLBF, 0);
            w.set_stats_file(stats_fp);
        }
    }
    if (!opts.watch_cells.empty()) w.set_watch_cells(opts.watch_cells);

    // The program loop, mirroring the curses front end: a rule may switch
    // programs or fire a #control action, and both mean leaving the inner
    // event loop and reloading. Without this the actions were parsed, applied
    // and logged, and then silently dropped -- `q` did not quit and `x` did
    // not clear, which made every control key untestable.
    std::string came_from;          // the program just left, for the next start()
    bool clear_screen = true;       // the first load clears; a switch composes
    bool paused = picture.paused;
    int score = picture.score;
    size_t ip = 0;                  // event cursor, continuous across programs
    bool exhausted = false;         // no more trigger bytes (string end / stdin EOF)
    // One byte, one event, from the preloaded string or -- with --stream -- from
    // stdin as it arrives, so a driver can decide the next byte from the trace
    // of the last one (the closed loop that --input cannot give). Whitespace
    // is skipped either way, so a stream may be written line by line.
    auto next_trig = [&](wchar_t& t) -> bool {
        if (opts.stream || filter) {
            int c;
            std::fflush(stdout);
            while ((c = std::fgetc(stdin)) != EOF) {
                if (std::isspace(c)) continue;
                ++ip;
                t = c == '~' ? L' ' : static_cast<wchar_t>(c);
                return true;
            }
            exhausted = true;
            return false;
        }
        if (ip < input_str.size()) {
            t = static_cast<wchar_t>(static_cast<unsigned char>(input_str[ip++]));
            return true;
        }
        exhausted = true;
        return false;
    };
    // A filter's clocks tick in the order of their intervals, but rewriting takes
    // no time and nobody waits: when none has anything left to do, a key is read.
    struct Clock { double due, every; wchar_t key; bool idle; };
    std::vector<Clock> clocks;
    uint64_t seen = 0;
    auto tick = [&](wchar_t& t) -> bool {
        if (w.get_event_step() != seen) {
            seen = w.get_event_step();
            for (auto& c : clocks) c.idle = false;
        }
        Clock* next = nullptr;
        for (auto& c : clocks)
            if (!c.idle && (!next || std::tie(c.due, c.every) < std::tie(next->due, next->every))) next = &c;
        if (!next) return false;
        const double now = next->due;
        for (auto& c : clocks) c.due = std::max(c.due, now);
        next->due = now + next->every;
        next->idle = true;              // until something is rewritten
        t = next->key;
        return true;
    };
    // Said at once, and no reason to leave the loop as other actions are.
    auto say = [&](const Grammar2D& g, Grammar2D::Fired& rule) {
        if (!rule.engine_action || !print_text(g.getEngineAction(rule.sound), text)) return;
        std::fwrite(text.data(), 1, text.size(), stdout);
        rule.engine_action = false;
    };
    // `@R,C;` before a trigger gives it a place, as a mouse event would. Read
    // only by programs that declare #mouse; elsewhere `@` is a plain key.
    auto next_place = [&](wchar_t& t, int& r, int& c) -> bool {
        int* v[2] = {&r, &c};
        const wchar_t end[2] = {L',', L';'};
        for (int k = 0; k < 2; ++k) {
            *v[k] = 0;
            while (next_trig(t) && t >= L'0' && t <= L'9' && *v[k] < 100000)
                *v[k] = *v[k] * 10 + (t - L'0');
            if (exhausted || t != end[k]) {
                std::fprintf(stderr, "bad mouse position in input, want @R,C;\n");
                return false;
            }
        }
        return next_trig(t);
    };
    bool stopped = false;           // --max-steps reached
    std::string why;                // the program gave up

    std::string config = resuming ? picture.program : initial_config;
    std::string prev_config;
    std::wstring active_template;   // `#!` is global and outlives its program
    std::wstring help_text;         // `#help` is re-read on every load
    std::wstring last_lhsa;

    while (config != "quit" && !stopped) {
        Grammar2D g;
        if (!load_program(config, g)) {
            std::fprintf(stderr, "Cannot load program: %s\n", config.c_str());
            return 1;
        }

        if (!prev_config.empty()) {
            w.log_program_unload(prev_config, score);
            w.dump_stats_for_program(prev_config);
        }
        w.log_program_load(config, score);
        prev_config = config;

        if (!g.help.empty()) active_template = g.help;
        help_text = g.help_text;

        const auto size = resuming ? std::make_pair(picture.rows, picture.cols) : g.world(opts.rows, opts.cols);
        if (size != world) {
            world = size;
            disp.resize(world.first, world.second);
        }
        w.reset(g, world.first, world.second);
        w.init(clear_screen);
        clear_screen = false;
        if (resuming) picture.put(w);
        else w.start(came_from.empty() ? 0 : entry_key(g, config, came_from));
        came_from.clear();
        resuming = false;

        Grammar2D::Fired rule = {};
        rule.lhsa = last_lhsa;

        clocks.clear();
        if (filter)
            for (const auto& [key, every] : g.timing_chars) clocks.push_back({every, every, key, false});
        // Equal intervals in a fixed order, not the hash table's.
        std::sort(clocks.begin(), clocks.end(), [](const Clock& a, const Clock& b) { return a.key < b.key; });

        wchar_t trig;
        while (tick(trig) || next_trig(trig)) {
            if (opts.reseed_after && ip == opts.reseed_after + 1) srandom(actual_seed);
            int at_r = -1, at_c = -1;
            if (trig == L'@' && !g.mouse.empty() && !next_place(trig, at_r, at_c)) return 1;
            const bool placed = at_r >= 0;
            char src = placed ? 'm' : g.timing_chars.count(trig) ? 't' : 'k';
            // Paused, the curses loop blocks on the keyboard, so timing events
            // simply never happen; a keypress still gets through, which is how
            // anything ever unpauses. Same rule here.
            if (paused && src == 't') continue;

            // Cleared per event: on a step that applies nothing these still
            // hold the last applied rule, and would fire its action again.
            rule.sound = 0;
            rule.load = false;
            rule.engine_action = false;
            bool applied = placed ? w.step_at(trig, at_r, at_c, score, &rule, src)
                                  : w.step(trig, score, &rule, src);
            if (applied) { last_lhsa = rule.lhsa; say(g, rule); }
            // --until: a trigger in the set is re-fed while it applies something,
            // so one byte means "this phase, to quiescence" -- the run-until-no-
            // rule-applies the harnesses used to approximate with over-long
            // budgets. A control action or program switch ends the expansion and
            // is handled below like any other applied rule.
            if (applied && !placed && trig < 128 && !opts.until_chars.empty()
                && opts.until_chars.find(static_cast<char>(trig)) != std::string::npos) {
                uint64_t guard = 0;
                while (applied && !rule.load && !rule.engine_action) {
                    if (++guard > opts.until_cap) {
                        std::fprintf(stderr, "--until: trigger '%c' did not quiesce within %llu applications\n",
                                     static_cast<int>(trig), static_cast<unsigned long long>(opts.until_cap));
                        return 1;
                    }
                    if (opts.max_steps > 0 && w.get_event_step() >= opts.max_steps) break;
                    rule.sound = 0;
                    rule.load = false;
                    rule.engine_action = false;
                    applied = w.step(trig, score, &rule, src);
                    if (applied) { last_lhsa = rule.lhsa; say(g, rule); }
                }
            }
            if (!applied) {
                if (opts.max_steps > 0 && w.get_event_step() >= opts.max_steps) {
                    stopped = true;
                    break;
                }
                continue;
            }

            if (rule.load && rule.sound != 0) {
                auto it = g.program_paths.find(rule.sound);
                if (it != g.program_paths.end()) {
                    config = zg::resolve_program_path(it->second, config);
                    break;
                }
            } else if (rule.engine_action && rule.sound != 0) {
                const std::string action = g.getEngineAction(rule.sound);
                if (action == "pause") {
                    paused = !paused;
                } else if (action == "clear") {
                    // Counted as an unload/load pair so per-program stats reset
                    // exactly as they do interactively.
                    w.log_program_unload(config, score);
                    w.dump_stats_for_program(config);
                    w.log_program_load(config, score);
                    world = g.world(opts.rows, opts.cols);
                    disp.resize(world.first, world.second);
                    w.reset(g, world.first, world.second);
                    w.init(true);
                    w.start();
                } else if (const std::string to = leave_for(action, config, initial_config);
                           !to.empty()) {
                    if (to != config) came_from = config;
                    why = quit_reason(action);
                    config = to;
                    break;
                }
            }

            if (opts.max_steps > 0 && w.get_event_step() >= opts.max_steps) {
                stopped = true;
                break;
            }
        }
        if (exhausted) break;               // input exhausted
    }
    uint64_t events = w.get_event_step();

    if (!prev_config.empty()) {
        w.log_program_unload(prev_config, score);
        w.dump_stats_for_program(prev_config);
    }
    w.log_program_exit(score);

    if (!opts.save_path.empty()) {
        picture.take(w);
        picture.score = score;
        picture.paused = paused;
        picture.program = prev_config;
        if (!picture.write(opts.save_path)) {
            std::fprintf(stderr, "Cannot write %s\n", opts.save_path.c_str());
            return 1;
        }
    }

    std::fflush(stdout);
    if (!opts.dump_path.empty()) {
        std::wstring line = format_status_line(active_template, help_text, score,
                                               static_cast<int>(events),
                                               0, last_lhsa, world.second);
        disp.set_status(line);
        dump_screen_by_ext(disp, opts.dump_path);
    }

    if (std::ferror(stdout)) {
        std::fprintf(stderr, "Cannot write to stdout\n");
        return 1;
    }
    if (trace_fp) std::fclose(trace_fp);
    if (stats_fp) std::fclose(stats_fp);
    if (!filter) std::fprintf(stderr, "Headless run: %llu events, final score=%d\n",
                              static_cast<unsigned long long>(events), score);
    if (!why.empty()) std::fprintf(stderr, "%s\n", why.c_str());
    return !why.empty();
}

}
