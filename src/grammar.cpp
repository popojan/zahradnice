#include "grammar.h"
#include <map>
#include <cwchar>
#include <cstring>
#include <sys/stat.h>
#include <zlib.h>
#include <fstream>
#include <algorithm>
#include <climits>
#include <cctype>
#include <iostream>

// Define static mutex for thread-safe screen operations
std::mutex Derivation::screen_mutex;

// Global thread pool (created once, reused across programs)
std::unique_ptr<ThreadPool> Derivation::global_thread_pool;

// Static variables for threading stats
static int g_total_steps = 0;
static int g_parallel_steps = 0;

// ThreadPool implementation
ThreadPool::ThreadPool(size_t threads) : stop(false) {
    for(size_t i = 0; i < threads; ++i) {
        workers.emplace_back([this] {
            for(;;) {
                std::function<void()> task;
                {
                    std::unique_lock<std::mutex> lock(this->queue_mutex);
                    this->condition.wait(lock, [this]{ return this->stop || !this->tasks.empty(); });
                    if(this->stop && this->tasks.empty())
                        return;
                    task = std::move(this->tasks.front());
                    this->tasks.pop();
                }
                task();
            }
        });
    }
}

template<class F, class... Args>
auto ThreadPool::enqueue(F&& f, Args&&... args) -> std::future<typename std::result_of<F(Args...)>::type> {
    using return_type = typename std::result_of<F(Args...)>::type;

    auto task = std::make_shared<std::packaged_task<return_type()>>(
        std::bind(std::forward<F>(f), std::forward<Args>(args)...)
    );

    std::future<return_type> res = task->get_future();
    {
        std::unique_lock<std::mutex> lock(queue_mutex);
        if(stop) {
            // Return invalid future instead of throwing
            return std::future<return_type>();
        }
        tasks.emplace([task](){ (*task)(); });
    }
    condition.notify_one();
    return res;
}

ThreadPool::~ThreadPool() {
    {
        std::unique_lock<std::mutex> lock(queue_mutex);
        stop = true;
    }
    condition.notify_all();
    for(std::thread &worker: workers)
        worker.join();
}

static std::string decompress_gzip_file(const std::string& filename) {
    gzFile file = gzopen(filename.c_str(), "rb");
    if (!file) return "";

    std::string result;
    char buffer[4096];
    int bytes_read;

    while ((bytes_read = gzread(file, buffer, sizeof(buffer))) > 0) {
        result.append(buffer, bytes_read);
    }

    gzclose(file);
    return result;
}

bool Grammar2D::_process(const std::vector<std::wstring> &lhs,
                         const std::vector<int> &lhs_lines,
                         const std::wstring &rule) {
    for (size_t i = 0; i < lhs.size(); ++i) {
        int line = (i < lhs_lines.size()) ? lhs_lines[i] : 0;
        addRule(lhs[i], rule, line);
    }
    return true;
}

// `{NAME}` -> the parameter's resolved value, in `line` from column `from` on.
// Names are [A-Za-z_][A-Za-z0-9_]*; anything else inside braces is left alone,
// so a program may still print braces. An undeclared name is an error rather
// than a silent literal -- a value that quietly fails to apply is the worst
// outcome for a sweep.
bool Grammar2D::substituteParams(std::string &line, size_t from,
                                 const std::string &fname, int lineno) {
    if (from >= line.size()) return true;
    size_t pos = from;
    while ((pos = line.find('{', pos)) != std::string::npos) {
        size_t close = line.find('}', pos + 1);
        if (close == std::string::npos) break;
        std::string name = line.substr(pos + 1, close - pos - 1);
        bool ok = !name.empty()
                  && (isalpha((unsigned char)name[0]) || name[0] == '_');
        for (size_t i = 1; ok && i < name.size(); ++i)
            ok = isalnum((unsigned char)name[i]) || name[i] == '_';
        if (!ok) { pos = close + 1; continue; }
        auto it = params.find(name);
        if (it == params.end()) {
            load_error = fname + ":" + std::to_string(lineno)
                       + ": undeclared parameter {" + name + "}";
            return false;
        }
        line.replace(pos, close - pos + 1, it->second);
        pos += it->second.size();
    }
    return true;
}

std::string Grammar2D::loadFileWithIncludes(const std::string &fname, std::set<std::string> &included_files) {
    // Circular include detection
    if (included_files.find(fname) != included_files.end()) {
        return "";  // Skip circular includes silently
    }
    included_files.insert(fname);

    // Try to load file with same logic as loadFromFile
    struct stat buffer;
    std::string filename = fname;

    // Try original filename first (only if it's a regular file)
    if (stat(filename.c_str(), &buffer) == 0 && S_ISREG(buffer.st_mode)) {
        // File exists as-is
    }
    // If not .cfg, try adding /index.cfg
    else if (!fname.ends_with(".cfg") && !fname.ends_with(".cfg.gz")) {
        filename = fname + "/index.cfg";
        if (stat(filename.c_str(), &buffer) != 0) {
            filename += ".gz";
            if (stat(filename.c_str(), &buffer) != 0) {
                return "";  // File not found
            }
        }
    }
    // Try adding .gz to original filename
    else {
        filename = fname + ".gz";
        if (stat(filename.c_str(), &buffer) != 0) {
            return "";  // File not found
        }
    }

    // Load file content
    std::string content;
    if (filename.ends_with(".gz")) {
        content = decompress_gzip_file(filename);
        if (content.empty()) return "";
    } else {
        std::ifstream file(filename);
        if (!file.is_open()) return "";
        content.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }

    resolved_includes.push_back(filename);

    // Process content line by line, resolving parameters and handling includes
    std::string result;
    size_t start = 0;
    int lineno = 0;
    while (start < content.length()) {
        size_t end = content.find('\n', start);
        if (end == std::string::npos) end = content.length();
        std::string line = content.substr(start, end - start);
        start = end + 1;
        ++lineno;

        // `#parameter NAME VALUE` declares a *default*, so unlike every other
        // directive the FIRST declaration wins -- "set unless already set".
        // That is what lets a three-line wrapper stand in for a whole variant:
        //
        //     #parameter SPROUT 10        <- the wrapper decides
        //     #include forest-core.cfg    <- whose own #parameter is the default
        //
        // With last-wins the included default would clobber its caller, and the
        // value could not be set before the #include line that needs it.
        // A --param override beats both. The line stays in the assembled text:
        // rules are identified in the trace by line number, so nothing here
        // may add or remove a line.
        if (line.rfind("#parameter ", 0) == 0) {
            std::string rest = line.substr(11);
            size_t sp = rest.find(' ');
            if (sp != std::string::npos && sp > 0) {
                std::string name = rest.substr(0, sp);
                auto ov = param_overrides.find(name);
                if (ov != param_overrides.end()) params[name] = ov->second;
                else params.emplace(name, rest.substr(sp + 1));
            }
            result += line + "\n";
            continue;
        }

        // Substitution sites: a directive's arguments, or a rule header's
        // score/weight tail (from column 10 -- everything before it is a
        // single-character positional field). Bodies, `#!` and plain comments
        // are left verbatim.
        if (line.size() > 1 && line[0] == '#' && line[1] != '!') {
            size_t sp = line.find(' ');
            if (sp != std::string::npos && sp > 1
                && !substituteParams(line, sp + 1, fname, lineno)) return "";
        } else if (!line.empty() && line[0] == '=') {
            if (!substituteParams(line, 10, fname, lineno)) return "";
        }

        // Check for #include directive
        if (line.length() > 8 && line.substr(0, 8) == "#include") {
            // Extract include filename
            size_t space_pos = line.find(' ', 8);
            if (space_pos != std::string::npos) {
                std::string include_file = line.substr(space_pos + 1);
                // Resolve path relative to current file's directory
                std::string include_dir = ".";
                size_t last_slash = fname.find_last_of("/");
                if (last_slash != std::string::npos) {
                    include_dir = fname.substr(0, last_slash);
                }
                std::string include_path = include_dir + "/" + include_file;

                // Recursively load included file. A path that resolves to
                // nothing is an error, not a silent skip: an include is now a
                // composition choice a parameter can make, and a typo that
                // quietly drops a rule set is the failure mode this project
                // has already paid for once.
                bool circular = included_files.count(include_path) > 0;
                size_t before = resolved_includes.size();
                std::string included_content = loadFileWithIncludes(include_path, included_files);
                if (!load_error.empty()) return "";
                if (!circular && resolved_includes.size() == before) {
                    load_error = fname + ":" + std::to_string(lineno)
                               + ": #include not found: " + include_file;
                    return "";
                }
                result += included_content;
                if (!included_content.empty() && !included_content.ends_with("\n")) {
                    result += "\n";
                }
            }
        } else {
            // Regular line, add to result
            result += line + "\n";
        }
    }

    return result;
}

bool Grammar2D::loadFromFile(const std::string &fname) {
    // Per-load state; param_overrides survives, it comes from outside the file.
    params.clear();
    resolved_includes.clear();
    load_error.clear();

    // Use include system to load file with all includes processed
    std::set<std::string> included_files;
    std::string content = loadFileWithIncludes(fname, included_files);
    if (!load_error.empty()) {
        std::cerr << load_error << std::endl;
        return false;
    }
    if (content.empty()) return false;

    std::vector<std::wstring> lhs;
    std::vector<int> lhs_lines;
    std::wstring rule;

    bool first = true;
    size_t start = 0;
    int cur_line = 0;
    while (start < content.length()) {
        ++cur_line;
        size_t end = content.find('\n', start);
        if (end == std::string::npos) end = content.length();
        std::string line_utf8 = content.substr(start, end - start);
        start = end + 1;
        std::wstring line = string_to_wstring(line_utf8);
        if (!line.empty() && line[0] == '#') //comment
        {
            if (line.size() > 1) {
                if (first && line[1] == L'!') {
                    help = line.substr(2);
                } else {
                    // New keyword-based parsing
                    std::wstring keyword;
                    size_t space_pos = line.find(L' ', 1);
                    if (space_pos != std::wstring::npos) {
                        keyword = line.substr(1, space_pos - 1);
                        std::wstring args = line.substr(space_pos + 1);

                        if (keyword == L"timing") {
                            // #timing char interval
                            size_t space_pos = args.find(L' ');
                            if (space_pos != std::wstring::npos && space_pos > 0) {
                                wchar_t timing_char = args[0];
                                int interval = std::wcstol(args.c_str() + space_pos + 1, nullptr, 10);
                                timing_chars[timing_char] = interval;
                            }
                        } else if (keyword == L"grid") {
                            // #grid width height
                            int vals[2] = {1, 1};
                            parse_ints<2>(args, vals);
                            grid_width = vals[0] > 0 ? vals[0] : 1;
                            grid_height = vals[1] > 0 ? vals[1] : 1;
                        } else if (keyword == L"color") {
                            // #color M 5,BOLD
                            if (args.length() >= 3) {
                                wchar_t alias = args[0];
                                std::wstring value = args.substr(2); // Skip alias and space
                                dict.insert({alias, value});
                            }
                        } else if (keyword == L"mouse") {
                            // #mouse left b
                            size_t sp = args.find(L' ');
                            std::string event(args.begin(), args.begin() + std::min(sp, args.size()));
                            static const std::set<std::string> known = {
                                "left", "middle", "right", "drag", "rightdrag", "wheelup", "wheeldown"};
                            if (sp == std::wstring::npos || sp + 1 >= args.size() || !known.count(event)) {
                                load_error = fname + ": bad #mouse directive: " + event;
                                std::cerr << load_error << std::endl;
                                return false;
                            }
                            mouse[event] = args[sp + 1];
                        } else if (keyword == L"sound") {
                            // #sound S sounds/file.wav
                            if (args.length() >= 3) {
                                wchar_t sound_char = args[0];
                                std::wstring path = args.substr(2); // Skip char and space
                                std::string sound_path(path.begin(), path.end());
                                sound_paths[sound_char] = sound_path;
                                sounds.insert(sound_char);
                            }
                        } else if (keyword == L"program") {
                            // #program P program.cfg
                            if (args.length() >= 3) {
                                wchar_t program_char = args[0];
                                std::wstring path = args.substr(2); // Skip char and space
                                std::string program_path(path.begin(), path.end());
                                program_paths[program_char] = program_path;
                            }
                        } else if (keyword == L"control") {
                            // #control char action - define engine control actions for rule-based use
                            size_t first_space = args.find_first_not_of(L" \t");
                            if (first_space != std::wstring::npos) {
                                size_t char_end = args.find_first_of(L" \t", first_space);
                                if (char_end != std::wstring::npos) {
                                    wchar_t control_char = args[first_space];
                                    size_t action_start = args.find_first_not_of(L" \t", char_end);
                                    if (action_start != std::wstring::npos) {
                                        std::wstring action_wide = args.substr(action_start);
                                        std::string action(action_wide.begin(), action_wide.end());
                                        engine_actions[control_char] = action;
                                    }
                                }
                            }
                        } else if (keyword == L"help") {
                            // #help Help text for status line
                            help_text = args;
                        } else if (keyword == L"threads") {
                            // #threads N - set thread count (0 = auto-detect)
                            thread_count = std::wcstol(args.c_str(), nullptr, 10);
                            if (thread_count < 0) thread_count = 0;
                        } else if (keyword == L"transient") {
                            // #transient <chars> - chars that don't update memory.c on write
                            // (overlay semantic; required by moving-particle / cursor patterns).
                            for (wchar_t c : args) {
                                if (c != L' ' && c != L'\t') transient_chars.insert(c);
                            }
                        }
                    }
                }
            }
            first = false;
            continue;
        }
        if (!line.empty() && line[0] == L'^') //starting symbol
        {
            // Plain ^ requests screen clear - store as special marker
            if (line.length() == 1) {
                S.push_back({'^', '^', L'^'});  // Special marker for clear request
            } else {
                wchar_t s = line.length() > 1 ? line[1] : L's';

                // Position indicators are still ASCII, so we can convert back
                char ul = line.length() > 2 ? static_cast<char>(line[2]) : 'c';
                char lr = line.length() > 3 ? static_cast<char>(line[3]) : 'c';
                // Field 4 `?`: this symbol is the caller's to choose.
                bool param = line.length() > 4 && line[4] == L'?';
                S.push_back({ul, lr, s, param});
            }
        }
        if (!line.empty() && line[0] == L'=') //new rule LHSs
        {
            if (!rule.empty() && _process(lhs, lhs_lines, rule)) {
                rule.clear();
                lhs.clear();
                lhs_lines.clear();
            }
            lhs.push_back(line);
            lhs_lines.push_back(cur_line);
        } else if (!lhs.empty()) {
            if (!rule.empty()) rule += L'\n';
            rule += line;
        }

        first = false;
    }
    if (!rule.empty()) {
        _process(lhs, lhs_lines, rule);
    }
    // No default starting symbol - programs control their own initialization

    // Sound paths are now parsed directly during #sound processing

    return true;
}

std::pair<int, int> Grammar2D::origin(wchar_t s, const std::wstring &rhs, wchar_t spec, int ord) {
    int r = 0;
    int c = 0;

    for (const wchar_t *p = rhs.c_str(); *p != L'\0'; ++p, ++c) {
        if (*p == L'\n') {
            ++r;
            c = -1;
        } else if (*p == spec) {
            if (ord == 0) {
                return std::pair<int, int>(r, c);
            }
            --ord;
        }
    }
    return std::pair<int, int>(-1, -1);
}

std::pair<char, int> Grammar2D::getColorAndAttrs(wchar_t c, const char def_color, int def_attrs) {
    // First check dictionary (allows overriding digit colors)
    auto it = dict.find(c);
    if (it != dict.end()) {
        // Dictionary entry found - process it
    } else if (c >= L'0' && c <= L'9') {
        // No dictionary override, use direct digit parsing
        char color = static_cast<char>(c - L'0');
        return {color, def_attrs};
    } else {
        // Neither dictionary nor digit
        return {def_color, def_attrs};
    }

    const std::wstring& value = it->second;
    if (value.empty()) {
        return {def_color, def_attrs};
    }

    // Parse color,attrs format (e.g. "1,BOLD" or "7,DIM" or just "3")
    size_t comma_pos = value.find(L',');

    // Extract color (first part)
    char color = def_color;
    wchar_t first_char = value[0];
    if (first_char >= L'0' && first_char <= L'9') {
        color = static_cast<char>(first_char - L'0');
    }

    // Extract attributes (after comma)
    int attrs = def_attrs;
    if (comma_pos != std::wstring::npos && comma_pos + 1 < value.length()) {
        std::wstring attr_str = value.substr(comma_pos + 1);
        if (attr_str == L"BOLD") {
            attrs |= zg::ATTR_BOLD;
        } else if (attr_str == L"DIM") {
            attrs |= zg::ATTR_DIM;
        }
    }

    return {(color >= 0 && color <= 8) ? color : def_color, attrs};
}

char Grammar2D::getColor(wchar_t c, const char def) {
    return getColorAndAttrs(c, def, 0).first;
}

std::string Grammar2D::getEngineAction(wchar_t ch) const {
    auto it = engine_actions.find(ch);
    if (it != engine_actions.end()) {
        return it->second;
    }
    return "";
}

wchar_t Grammar2D::utf8_to_wchar(const std::string& utf8_char) {
    if (utf8_char.empty()) return L' ';

    wchar_t wc;
    std::mbstate_t state = {};
    size_t len = std::mbrtowc(&wc, utf8_char.c_str(), utf8_char.length(), &state);

    // Return the wide character if conversion succeeds, otherwise return ASCII equivalent or '?'
    if (len > 0 && len != static_cast<size_t>(-1) && len != static_cast<size_t>(-2)) {
        return wc;
    } else if (utf8_char.length() == 1) {
        // ASCII character - direct conversion
        return static_cast<wchar_t>(utf8_char[0]);
    }
    return L'?';
}

std::wstring Grammar2D::string_to_wstring(const std::string& str) {
    if (str.empty()) return L"";

    // Get required buffer size
    size_t len = std::mbstowcs(nullptr, str.c_str(), 0);
    if (len == static_cast<size_t>(-1)) {
        // Conversion failed, fallback to simple ASCII conversion
        std::wstring result;
        for (char c : str) {
            result += static_cast<wchar_t>(c);
        }
        return result;
    }

    // Convert UTF-8 to wide string
    std::wstring result(len, L'\0');
    std::mbstowcs(&result[0], str.c_str(), len);
    return result;
}

void Grammar2D::addRule(const std::wstring &lhs, const std::wstring &rhs, int source_line) {
    wchar_t s = lhs.length() > 2 ? lhs[2] : L's';
    if (R.find(s) == R.end()) {
        R[s] = Rules();
        V.insert(s);
    }
    Rule rule;
    rule.load = false;
    rule.sound = 0;
    rule.engine_action = false;
    if (lhs.length() > 1 && lhs[1] != L'=') {
        wchar_t c = lhs[1];
        if (program_paths.find(c) != program_paths.end()) {
            // Character is a program switch
            rule.sound = c;
            rule.load = true;
        } else if (engine_actions.find(c) != engine_actions.end()) {
            // Character is an engine action
            rule.sound = c;
            rule.engine_action = true;
        } else {
            // Character is a sound
            sounds.insert(c);
            rule.sound = c;
        }
    }
    auto o = origin(s, rhs, L'@', 0);
    auto m = origin(s, rhs, L'@', 1);
    auto q = origin(s, rhs, L'@', 2);
    rule.lhsa = lhs;
    rule.lhs = s;
    rule.source_line = source_line;
    rule.ro = o.first;
    rule.co = o.second;
    rule.rm = m.first;
    rule.cm = m.second;
    rule.rq = q.first;
    rule.cq = q.second;
    rule.rhs = rhs;
    char fore = 7; //default: white foreground
    char back = 8; //default: transparent background
    int fore_attrs = 0;
    int back_attrs = 0;

    if (lhs.size() > 5) {
        auto fore_result = getColorAndAttrs(lhs[5], fore, 0);
        fore = fore_result.first;
        fore_attrs = fore_result.second;
    }
    if (lhs.size() > 6) {
        auto back_result = getColorAndAttrs(lhs[6], back, 0);
        back = back_result.first;
        back_attrs = back_result.second;
    }
    rule.fore = fore;
    rule.back = back;
    rule.fore_attrs = fore_attrs;
    rule.back_attrs = back_attrs;
    int reward = 0; //default reward
    double weight = 1.0;
    rule.key = lhs.length() > 3 ? lhs[3] : L'?';
    if (rule.key == L'~') rule.key = L' ';  // Convert ~ trigger to space
    if (lhs.size() > 10) {
        // score stays integer; weight may be fractional (e.g. 0.01) so
        // rare events need not inflate every other weight around them
        std::swscanf(lhs.substr(10).c_str(), L"%d %lf", &reward, &weight);
        if (!(weight > 0)) weight = 1.0;
    }
    rule.reward = reward;
    rule.weight = weight;
    if (lhs.length() > 7)
        rule.ctx = lhs[7];
    else
        rule.ctx = static_cast<wchar_t>(-1);
    // Field 6 is normalised once, here, so `&`, `!` and `%` all see the same
    // character. `&` used to normalise space itself at match time while `!`
    // and `%` compared against the raw field, so one literal space read as
    // "blank" for `&` but as "matches everything" for `!`.
    // A space now means what it means everywhere else in the language:
    // nothing. That is what the 1200-odd headers padded out to reach the
    // score/weight offset intend by it, and `~` remains the way to say
    // "blank". `*` is the LHS non-terminal, as in field 7 and in body cells.
    if (rule.ctx == L'?' || rule.ctx == L' ')
        rule.ctx = static_cast<wchar_t>(-1);
    else if (rule.ctx == L'*')
        rule.ctx = rule.lhs;

    if (lhs.length() > 8) {
        rule.ctxrep = lhs[8];
    } else
        rule.ctxrep = L' ';


    if (rule.ctxrep == L'*') {
        rule.ctxrep = rule.lhs;
    }
    rule.rep = lhs.length() > 4 ? lhs[4] : L' ';
    //std::replace(rule.rhs.begin(), rule.rhs.end(), L'@', rule.rep);
    std::replace(rule.rhs.begin(), rule.rhs.end(), L'*', rule.lhs);

    // Walk the body exactly as apply_impl<true> does and remember the first
    // LHS cell that pins an exact character. `@` is the anchor and matches by
    // construction; `!` is a negative literal, `%` accepts either of two
    // characters, and `&` with ctx `?` (stored as -1) accepts anything -- none
    // of those pins a cell, so scanning continues past them. A rule that pins
    // nothing keeps probe_ch == 0 and is always dry-run.
    {
        const bool horiz = rule.cq > rule.co;
        int br = 0, bc = 0;
        for (size_t i = 0; i < rule.rhs.size(); ++i, ++bc) {
            wchar_t ch = rule.rhs[i];
            if (ch == L'\n') { ++br; bc = -1; continue; }
            if (ch == L' ') continue;
            if (horiz) { if (bc >= rule.cm) continue; }
            else       { if (br >= rule.rm) break; }
            wchar_t req = ch;
            if (req == L'@') continue;
            if (ch == L'&') req = rule.ctx;
            if (req == L'!' || req == L'%') continue;
            if (req == static_cast<wchar_t>(-1)) continue;
            if (req == L' ') req = L'~';
            rule.probe_ch = req;
            rule.probe_dr = br - rule.ro;
            rule.probe_dc = bc - rule.co;
            break;
        }
    }
    R[s].push_back(rule);
}

Derivation::Derivation(): memory(nullptr), screen_chars(nullptr), clear_needed(true), row(0), col(0) {
}

void Derivation::reset(const Grammar2D &g, int row, int col) {
    this->g = g;
    anchor_cache.clear();   // the grammar just changed
    rule_index.clear();
    active_valid = false;
    if (this->row != row || this->col != col) {
        clear_needed = true;
        this->row = row;
        this->col = col;
    } else {
        clear_needed = false;
    }
    // Cache wrap calculation values
    this->effective_max_row = ((row - 1) / g.grid_height) * g.grid_height;
    this->effective_max_col = (col / g.grid_width) * g.grid_width;

    // Initialize global thread pool on first use (using default hardware detection)
    if (g.thread_count > 1) {
        initializeGlobalThreadPool();
    }
}

void Derivation::init(bool clear) {
    if (clear || clear_needed) {
        delete [] memory;
        delete [] screen_chars;
        memory = new(std::nothrow) G[row * col];
        screen_chars = new(std::nothrow) wchar_t[row * col];
        if (!memory || !screen_chars) std::exit(1);
        restart();
        initColors();
    }
}

void Derivation::initColors() {
    // Standard 16-colour indices: 0=black, 1=red, …, 7=white. These
    // match both ncurses COLOR_* and ANSI SGR 30+/40+ — backends pick
    // their own translation if they need one.
    const char N = 8;
    int colidx = 1;
    for (char i = 0; i < N; ++i) {
        for (char j = 0; j < N; ++j) {
            colors[{i, j}] = colidx;
            if (display_) display_->register_pair(colidx, i, j);
            ++colidx;
        }
    }
}

void Derivation::set_render_offset(int dr, int dc) {
    offset_row = dr;
    offset_col = dc;
    if (display_) display_->set_offset(dr, dc);
}

Derivation::~Derivation() {
    delete [] memory;
    delete [] screen_chars;
}

void Derivation::start(wchar_t param_key) {
    active_valid = false;
    // Check for clear request (plain ^ marker)
    bool should_clear = false;
    size_t start_index = 0;
    if (!g.S.empty() && g.S[0].ul == '^' && g.S[0].lr == '^' && g.S[0].s == L'^') {
        should_clear = true;
        start_index = 1;  // Skip the clear marker
    }

    // Clear if requested
    if (should_clear) {
        init(true);
    }

    // Process normal starting symbols
    for (size_t i = start_index; i < g.S.size(); ++i) {
        const auto &s = g.S[i];
        // A `^…?` symbol is the caller's: on a return the launching key
        // stands in for the declared default.
        wchar_t sym = (s.param && param_key) ? param_key : s.s;
        // Use grid-aligned effective dimensions consistent with wrap functions
        int effective_col = (col / g.grid_width) * g.grid_width;
        int effective_row = ((row - 1) / g.grid_height) * g.grid_height;
        int c = col / 2;
        int r = row / 2;
        if (s.lr == 'l') {
            c = 0;
        } else if (s.lr == 'r') {
            c = col - 1;
        } else if (s.lr == 'c') {
            c = col / 2;
        } else if (s.lr == 'R') {
            c = effective_col - g.grid_width; // Right edge, grid-aligned
        } else if (s.lr == 'C') {
            c = g.grid_width * ((effective_col / g.grid_width) / 2); // Center, grid-aligned
        } else if (s.lr == 'X') {
            c = g.grid_width * ((rand() % (effective_col / g.grid_width))); // Random, grid-aligned
        } else {
            c = rand() % col;
        }
        if (s.ul == 'u') {
            r = 1;
        } else if (s.ul == 'l') {
            r = row - 1;
        } else if (s.ul == 'c') {
            r = row / 2;
        } else if (s.ul == 'L') {
            r = g.grid_height * (((row - 2) / g.grid_height)) + 1; // Lower row, grid-aligned
        } else if (s.ul == 'C') {
            r = g.grid_height * ((effective_row / g.grid_height) / 2) + 1; // Center row, grid-aligned
        } else if (s.ul == 'X') {
            r = g.grid_height * ((rand() % ((row - 1) / g.grid_height))) + 1; // Random row, grid-aligned
        } else if (s.ul == '*') {
            r = -1; // fill marker: all rows
        } else {
            r = rand() % (row - 1) + 1;
        }
        // '*' in a position fills that whole axis; '^g**' floods the field.
        // Complements the bare '^' clear marker (fill/clear duality).
        if (s.lr == '*') c = -1;
        int r_lo = (r == -1) ? 1 : r, r_hi = (r == -1) ? row - 1 : r;
        int c_lo = (c == -1) ? 0 : c, c_hi = (c == -1) ? col - 1 : c;
        for (int rr = r_lo; rr <= r_hi; ++rr) {
            for (int cc = c_lo; cc <= c_hi; ++cc) {
                x[{rr, cc}] = sym;
                if (display_) display_->put(rr, cc, sym, 0, 0);
                // Update redundant character storage
                screen_chars[rr * col + cc] = sym;
            }
        }
    }
}

const std::unordered_set<wchar_t>& Derivation::anchors_for(wchar_t key) {
    auto it = anchor_cache.find(key);
    if (it != anchor_cache.end()) return it->second;
    std::unordered_set<wchar_t> a;
    for (const auto &rr : g.R) {
        for (const auto &rrr : rr.second) {
            if (rrr.key == key || rrr.key == L'?') a.insert(rrr.lhs);
        }
    }
    return anchor_cache.emplace(key, std::move(a)).first->second;
}

// The rules that could match at (pr,pc), in plain scan order. Returns a
// pointer into the index whenever no merge is needed -- copying the list per
// position costs more than the scan it replaces for small rule families.
const std::vector<uint32_t>*
Derivation::candidates(wchar_t anchor, wchar_t key, int pr, int pc) {
    const RuleIndex &idx = rules_for(anchor, key);
    const std::vector<uint32_t> *hit = nullptr;
    if (idx.has_probe) {
        wchar_t sc = screen_chars[wrap_row(pr + idx.dr) * col + wrap_col(pc + idx.dc)];
        if (sc == L' ') sc = L'~';
        auto it = idx.by_char.find(sc);
        if (it != idx.by_char.end()) hit = &it->second;
    }
    if (!hit) return &idx.others;
    if (idx.others.empty()) return hit;
    // both ascending: merge so the caller sees the same order a plain scan would
    cand_.clear();
    cand_.reserve(hit->size() + idx.others.size());
    size_t i = 0, j = 0;
    while (i < hit->size() && j < idx.others.size())
        cand_.push_back((*hit)[i] < idx.others[j] ? (*hit)[i++] : idx.others[j++]);
    while (i < hit->size()) cand_.push_back((*hit)[i++]);
    while (j < idx.others.size()) cand_.push_back(idx.others[j++]);
    return &cand_;
}

const Derivation::RuleIndex& Derivation::rules_for(wchar_t anchor, wchar_t key) {
    uint64_t k = (static_cast<uint64_t>(static_cast<uint32_t>(anchor)) << 32)
               | static_cast<uint32_t>(key);
    auto it = rule_index.find(k);
    if (it != rule_index.end()) return it->second;

    RuleIndex idx;
    auto res = g.R.find(anchor);
    if (res != g.R.end()) {
        const auto &rs = res->second;
        // Index on the probe cell most of the family shares.
        std::map<std::pair<int, int>, int> tally;
        for (const auto &r : rs)
            if ((r.key == key || r.key == L'?') && r.probe_ch)
                ++tally[{r.probe_dr, r.probe_dc}];
        int best = 0;
        for (const auto &t : tally)
            if (t.second > best) { best = t.second; idx.dr = t.first.first;
                                   idx.dc = t.first.second; }
        idx.has_probe = best > 0;
        for (size_t i = 0; i < rs.size(); ++i) {
            const auto &r = rs[i];
            if (!(r.key == key || r.key == L'?')) continue;
            if (idx.has_probe && r.probe_ch
                && r.probe_dr == idx.dr && r.probe_dc == idx.dc)
                idx.by_char[r.probe_ch].push_back(static_cast<uint32_t>(i));
            else
                idx.others.push_back(static_cast<uint32_t>(i));
        }
    }
    return rule_index.emplace(k, std::move(idx)).first->second;
}

// Applicable rules at one cell, in scan order.
template<class F>
void Derivation::each_applicable(wchar_t key, int r, int c, F f) {
    wchar_t n = screen_chars[r * col + c];
    auto res = g.R.find(n);
    if (res == g.R.end()) return;
    // A blank is an anchor only once something wrote it (x holds it).
    if (n == L' ' && !x.count({r, c})) return;
    for (uint32_t ri : *candidates(n, key, r, c)) {
        const auto &rule = res->second[ri];
        if (rule.probe_ch) {
            wchar_t sc = screen_chars[wrap_row(r + rule.probe_dr) * col
                                      + wrap_col(c + rule.probe_dc)];
            if (sc == L' ') sc = L'~';
            if (sc != rule.probe_ch) continue;
        }
        if (apply_impl<true>(r - rule.ro, c - rule.co, rule)) f(ri, rule);
    }
}

void Derivation::active_refresh(wchar_t key, Active &a, int cell) {
    double w = 0.0;
    uint32_t n = 0;
    each_applicable(key, cell / col, cell % col,
                    [&](uint32_t, const Grammar2D::Rule &rule) { w += rule.weight; ++n; });
    a.live += (n > 0) - (a.count[cell] > 0);
    a.count[cell] = n;
    double d = w - a.weight[cell];
    if (d == 0.0) return;
    a.weight[cell] = w;
    ++a.updates;
    for (size_t i = cell + 1; i < a.tree.size(); i += i & -i) a.tree[i] += d;
}

void Derivation::active_rebuild_tree(Active &a) {
    std::fill(a.tree.begin(), a.tree.end(), 0.0);
    for (size_t i = 1; i < a.tree.size(); ++i) {
        a.tree[i] += a.weight[i - 1];
        size_t up = i + (i & -i);
        if (up < a.tree.size()) a.tree[up] += a.tree[i];
    }
    a.updates = 0;
}

Derivation::Active& Derivation::active_for(wchar_t key) {
    if (!active_valid) {
        active.clear();
        dirty.clear();
        stamp.assign(row * col, 0);
        stamp_now = 0;
        active_valid = true;
    }
    if (!dirty.empty()) {
        std::sort(dirty.begin(), dirty.end());
        dirty.erase(std::unique(dirty.begin(), dirty.end()), dirty.end());
        for (auto &ka : active) {
            Active &a = ka.second;
            if (++stamp_now == 0) { std::fill(stamp.begin(), stamp.end(), 0); stamp_now = 1; }
            auto touch = [&](int r, int c) {
                int cell = r * col + c;
                if (stamp[cell] == stamp_now) return;
                stamp[cell] = stamp_now;
                active_refresh(ka.first, a, cell);
            };
            for (int cell : dirty)
                for (const auto &o : a.offsets) {
                    int r = (cell / col - 1 - o.first) % effective_max_row;
                    int c = (cell % col - o.second) % effective_max_col;
                    touch((r < 0 ? r + effective_max_row : r) + 1,
                          c < 0 ? c + effective_max_col : c);
                }
            // Cells past the last whole #grid tile read wrapped neighbours but
            // are nobody's wrapped neighbour, so offsets never lead to them.
            for (int r = 1; r < row; ++r)
                for (int c = r > effective_max_row ? 0 : effective_max_col; c < col; ++c)
                    touch(r, c);
            if (a.updates > (1u << 20)) active_rebuild_tree(a);
        }
        dirty.clear();
    }
    auto it = active.find(key);
    if (it != active.end()) return it->second;

    Active &a = active[key];
    std::set<std::pair<int, int>> offs{{0, 0}};
    for (const auto &rr : g.R)
        for (const auto &rule : rr.second) {
            if (rule.key != key && rule.key != L'?') continue;
            struct Ctx { const Grammar2D::Rule &rule; std::set<std::pair<int, int>> &offs; } ctx{rule, offs};
            dry_run_explain(1, 0, rule, [](const CellProbe &p, void *v) {
                auto *k = static_cast<Ctx*>(v);
                k->offs.insert({p.body_r - k->rule.ro, p.body_c - k->rule.co});
            }, &ctx);
        }
    a.offsets.assign(offs.begin(), offs.end());
    a.weight.assign(row * col, 0.0);
    a.count.assign(row * col, 0);
    a.tree.assign(row * col + 1, 0.0);
    for (int cell = 0; cell < row * col; ++cell) active_refresh(key, a, cell);
    active_rebuild_tree(a);
    return a;
}

bool Derivation::step_incremental(wchar_t key, int &score, Grammar2D::Rule *dbgrule, char src) {
    Active &a = active_for(key);
    if (a.live == 0) return false;
    const size_t n = a.tree.size() - 1;
    double sumw = 0.0;
    for (size_t i = n; i; i -= i & -i) sumw += a.tree[i];
    double prob = static_cast<double>(random()) / RAND_MAX * sumw;

    // First cell whose running sum reaches prob, as the scan would find it.
    size_t pos = 0, top = 1;
    while (top * 2 <= n) top *= 2;
    double cum = 0.0;
    for (size_t s = top; s; s >>= 1)
        if (pos + s <= n && cum + a.tree[pos + s] < prob) { pos += s; cum += a.tree[pos]; }

    // Rounding may land on a dead cell or past the end; take the nearest live one.
    size_t cell = pos;
    while (cell < n && !a.count[cell]) ++cell;
    if (cell >= n) { cell = n - 1; while (!a.count[cell]) --cell; }

    const int r = static_cast<int>(cell) / col, c = static_cast<int>(cell) % col;
    const Grammar2D::Rule *pick = nullptr;
    uint32_t pick_idx = 0;
    bool done = false;
    each_applicable(key, r, c, [&](uint32_t ri, const Grammar2D::Rule &rule) {
        if (done) return;
        pick = &rule; pick_idx = ri;
        cum += rule.weight;
        done = cum >= prob;
    });
    return fire(key, r, c, *pick, pick_idx, score, dbgrule, src);
}

bool Derivation::fire(wchar_t key, int r, int c, const Grammar2D::Rule &rule, size_t idx,
                      int &score, Grammar2D::Rule *dbgrule, char src) {
    apply_impl<false>(r - rule.rq, c - rule.cq, rule);
    *dbgrule = rule;
    score += rule.reward;
    if (stats_fp) ++stats[stats_key(rule.lhs, idx)].applied;
    ++event_step;
    ++batch_step;
    if (trace_fp) log_apply(score, src, key, rule.lhs, idx, r, c);
    return true;
}

bool Derivation::step_at(wchar_t key, int r, int c, int &score,
                         Grammar2D::Rule *dbgrule, char src) {
    if (r < 1 || r >= row || c < 0 || c >= col) return false;
    const int r0 = (r - 1) / g.grid_height * g.grid_height + 1;
    const int c0 = c / g.grid_width * g.grid_width;
    struct Cand { int r, c; uint32_t idx; const Grammar2D::Rule *rule; };
    std::vector<Cand> cands;
    double sumw = 0.0;
    for (int rr = r0; rr < std::min(r0 + g.grid_height, row); ++rr)
        for (int cc = c0; cc < std::min(c0 + g.grid_width, col); ++cc)
            each_applicable(key, rr, cc, [&](uint32_t ri, const Grammar2D::Rule &rule) {
                cands.push_back({rr, cc, ri, &rule});
                sumw += rule.weight;
            });
    if (cands.empty()) return false;
    double prob = static_cast<double>(random()) / RAND_MAX * sumw;
    const Cand *pick = &cands.back();
    double cum = 0.0;
    for (const auto &k : cands)
        if ((cum += k.rule->weight) >= prob) { pick = &k; break; }
    return fire(key, pick->r, pick->c, *pick->rule, pick->idx, score, dbgrule, src);
}

bool Derivation::step(wchar_t key, int &score, Grammar2D::Rule *dbgrule, char src) {
    if (incremental && !stats_fp) return step_incremental(key, score, dbgrule, src);
    //random nonterminal instance

    //nonterminal alterable by rules from group key
    const auto &a = anchors_for(key);
    //all nonterminal positions
    std::vector<std::pair<int, int> > xx;
    for (auto nit = x.begin(); nit != x.end(); ++nit) {
        if (a.find(nit->second) != a.end())
            xx.push_back(nit->first);
    }
    // x is unordered and parallel batches update it in thread-completion
    // order, so its iteration order leaks scheduling. Canonical order keeps
    // the seeded RNG stream mapping to the same candidates across runs.
    std::sort(xx.begin(), xx.end());

    if (xx.size() <= 0)
        return false;
    struct abc {
        wchar_t a;
        std::vector<std::pair<int, int> >::difference_type b;
        std::vector<Grammar2D::Rule>::difference_type c;
    };
    std::vector<abc> nr;
    double sumw = 0.0;
    auto prob = -1.0;
    //find all applicable rules and their weights
    for (auto nit = xx.begin(); nit != xx.end(); ++nit) {
        auto &n = x[*nit];
        auto res = g.R.find(n);
        if (res != g.R.end()) {
            //random rule
            auto &rs = res->second;
            for (uint32_t ri : *candidates(n, key, nit->first, nit->second)) {
                const auto &rule = rs[ri];
                if (rule.probe_ch) {
                    wchar_t sc = screen_chars[wrap_row(nit->first + rule.probe_dr) * col
                                              + wrap_col(nit->second + rule.probe_dc)];
                    if (sc == L' ') sc = L'~';
                    if (sc != rule.probe_ch) continue;
                }
                if (stats_fp) ++stats[stats_key(n, ri)].considered;
                bool app = apply_impl<true>(nit->first - rule.ro, nit->second - rule.co, rule);
                if (app) {
                    if (stats_fp) ++stats[stats_key(n, ri)].applicable_locs;
                    sumw += rule.weight;
                    nr.push_back({n, nit - xx.begin(),
                                  static_cast<std::vector<Grammar2D::Rule>::difference_type>(ri)});
                }
            }
        }
    }
    if (nr.empty()) return false;
    //select a random applicable rule (random() advances only when a rule will be selected,
    //so RNG state evolves only with successful steps — required for deterministic replay)
    prob = static_cast<double>(random()) / RAND_MAX * sumw;
    sumw = 0.0;
    for (auto nit = nr.begin(); nit != nr.end(); ++nit) {
        auto &rule = g.R.find(nit->a)->second[nit->c];
        sumw += rule.weight;
        if (sumw >= prob) {
            auto &rc = xx[nit->b];
            bool applied = apply_impl<false>(rc.first - rule.rq, rc.second - rule.cq, rule);
            if (applied) {
                *dbgrule = rule;
                score += rule.reward;
                if (stats_fp) ++stats[stats_key(nit->a, nit->c)].applied;
                ++event_step;
                ++batch_step;   // one rule, therefore one step
                if (trace_fp) log_apply(score, src, key, nit->a, nit->c, rc.first, rc.second);
                return true;
            }
        }
    }
    return false;
}

void Derivation::restart() {
    active_valid = false;
    x.clear();
    if (display_) display_->clear();
    for (int r = 0; r < row; ++r) {
        for (int c = 0; c < col; ++c) {
            memory[r * col + c] = {L' ', 7, 0, 0, 0};
            screen_chars[r * col + c] = L' ';
        }
    }
}

template<bool DryRun>
bool Derivation::apply_impl(int ro, int co, const Grammar2D::Rule &rule,
                            ProbeSink probe_sink, void* probe_ctx) {
    int r = ro;
    int c = co;

    bool horiz = rule.cq > rule.co;
    const size_t rhs_length = rule.rhs.length();
    bool all_matched = true;
    int body_r = 0, body_c = 0;

    for (size_t i = 0; i < rhs_length; ++i, ++c, ++body_c) {
        wchar_t ch = rule.rhs[i];
        if (ch == L'\n') {
            ++r;
            c = co - 1;
            ++body_r;
            body_c = -1;
            continue;
        }
        if (ch == L' ')
            continue;

        if constexpr (DryRun) {
            if (horiz) {
                if (c - co >= rule.cm) // @ LHS @ >>RHS<<
                    continue;
            } else {
                if (r - ro >= rule.rm)
                    break;
            }
        } else {
            if (rule.cq > rule.co && c - co <= rule.cm) // @ LHS @ >>RHS<<
                continue;
            if (rule.cq <= rule.co && r - ro <= rule.rm)
                continue;
        }

        // Wrap coordinates cyclically for toroidal screen
        int wrapped_r = wrap_row(r);
        int wrapped_c = wrap_col(c);

        if constexpr (DryRun) {
            wchar_t req = ch;
            wchar_t ctx = screen_chars[wrapped_r * col + wrapped_c];
            if (ctx == L' ') ctx = L'~';
            if (req == L'@') req = rule.lhs;
            if (ch == L'&') req = rule.ctx;
            if (req == L' ') req = L'~';
            bool mismatch =
                (req != L'!' && req != L'%' && req != ctx)
                || (req == L'!' && ctx == rule.ctx)
                || (ch == L'%' && ctx != rule.ctxrep && ctx != rule.ctx);
            if (probe_sink) {
                CellProbe p{body_r, body_c, wrapped_r, wrapped_c,
                            ch, req, ctx, !mismatch};
                probe_sink(p, probe_ctx);
                if (mismatch) all_matched = false;
                continue;
            }
            if (mismatch) return false;
        } else {
            G saved = {L' ', 7, 8, 0, 0};
            wchar_t rep = ch;
            if (rep == L'@') rep = rule.rep;
            if (rep == L'&') rep = rule.ctxrep;
            // memory.c is preserved (overlay) only for chars explicitly declared
            // transient via #transient. Default: every write updates memory.c —
            // including non-terminals, fixing bugs where stacked structural
            // markers (e.g. tetris X) couldn't be restored by `$`.
            bool isTransient = g.transient_chars.find(rep) != g.transient_chars.end();
            if (rep != L' ') {
                if (rep == L'~') rep = L' ';
                char back = rule.back;
                int back_attrs = rule.back_attrs;
                if (rule.back > 7) {
                    back = memory[col * wrapped_r + wrapped_c].back;
                    back_attrs = memory[col * wrapped_r + wrapped_c].back_attrs;
                }
                G d = {rep, rule.fore, back, rule.fore_attrs, back_attrs};
                if (rep == L'$') d = memory[col * wrapped_r + wrapped_c];
                if (d.c == -1) d = {L' ', rule.fore, back, rule.fore_attrs, back_attrs};
                int cidx = getColor(d.fore, d.back);
                {
                    int combined_attrs = d.fore_attrs | d.back_attrs;

                    // Critical section: screen and memory updates
                    {
                        std::lock_guard<std::mutex> lock(screen_mutex);
                        // Capture pre-write state for watch logging (only if needed).
                        bool watched = trace_fp && !watch_cells.empty()
                                     && watch_cells.count({wrapped_r, wrapped_c}) > 0;
                        wchar_t old_screen = watched ? screen_chars[wrapped_r * col + wrapped_c] : 0;
                        wchar_t old_memc   = watched ? memory[col * wrapped_r + wrapped_c].c : 0;

                        if (display_) display_->put(wrapped_r, wrapped_c, d.c, cidx, combined_attrs);
                        screen_chars[wrapped_r * col + wrapped_c] = d.c;

                        if (!isTransient) {
                            saved = d;
                        } else {
                            saved = memory[col * wrapped_r + wrapped_c];
                            saved.back = d.back;
                            saved.back_attrs = d.back_attrs;
                        }
                        memory[col * wrapped_r + wrapped_c] = saved;

                        if (watched) {
                            log_cellwrite(event_step + 1, wrapped_r, wrapped_c,
                                          old_screen, d.c, isTransient,
                                          old_memc, saved.c, rule.lhsa.c_str());
                        }
                    }
                }
                // Critical section: x map update.
                // Use d.c (resolved char) not rep so that $ memory-restore puts
                // the restored char in x — otherwise '$' lingers and the cell
                // becomes invisible to lhs-based rule scheduling, breaking any
                // rule whose lhs is the restored char (e.g. ==XTv... after a
                // ==^T$78- walk in tetris). Pre-existing engine bug, masked
                // historically by the old non-sticky memory.c semantics.
                {
                    std::lock_guard<std::mutex> lock(screen_mutex);
                    auto loc = std::pair{wrapped_r, wrapped_c};
                    x[loc] = d.c;
                    if (active_valid) dirty.push_back(wrapped_r * col + wrapped_c);
                }
            }
        }
    }
    return all_matched;
}

bool Derivation::dry_run_explain(int ro, int co, const Grammar2D::Rule &rule,
                                 ProbeSink sink, void* ctx) {
    return apply_impl<true>(ro, co, rule, sink, ctx);
}

int Derivation::getColor(char fore, char back) {
    auto cit = colors.find({fore, back});
    if (cit != colors.end())
        return cit->second;
    return -1;
}

ScreenArea Derivation::calculateRuleArea(int ro, int co, const Grammar2D::Rule &rule) {
    // Conflict footprint = the rule's ACTUAL cells: LHS cells at the
    // dry-run origin, RHS cells at the apply origin (the two-@-anchor
    // geometry), boundary marker excluded. The previous implementation
    // walked the whole body from the apply origin, inflating boxes with
    // phantom cells (e.g. a recovery's @@@ claimed 3 cells), which
    // over-blocked batches anisotropically -- found by the 2-site toy
    // model validation (horizontally adjacent recoveries could never
    // co-fire in one batch).

    ScreenArea area = {INT_MAX, INT_MIN, INT_MAX, INT_MIN};
    bool found_any = false;

    // ro/co is the apply origin (caller passes position - rq/cq);
    // reconstruct the dry-run origin from the rule's anchor offsets.
    bool horiz = rule.cq > rule.co;
    int ro_dry = ro + rule.rq - rule.ro;
    int co_dry = co + rule.cq - rule.co;

    int r = 0;
    int c = 0;

    for (size_t i = 0; i < rule.rhs.length(); ++i, ++c) {
        wchar_t ch = rule.rhs[i];
        if (ch == L'\n') {
            ++r;
            c = -1;
            continue;
        }
        if (ch == L' ') continue;

        // Region split mirrors apply_impl: boundary cell belongs to
        // neither region and is skipped entirely.
        bool is_lhs;
        if (horiz) {
            if (c == rule.cm) continue;      // boundary column marker
            is_lhs = c < rule.cm;
        } else {
            if (r == rule.rm) continue;      // boundary row marker
            is_lhs = r < rule.rm;
        }

        int wrapped_r = is_lhs ? wrap_row(ro_dry + r) : wrap_row(ro + r);
        int wrapped_c = is_lhs ? wrap_col(co_dry + c) : wrap_col(co + c);

        if (!found_any) {
            area.min_row = area.max_row = wrapped_r;
            area.min_col = area.max_col = wrapped_c;
            found_any = true;
        } else {
            area.min_row = std::min(area.min_row, wrapped_r);
            area.max_row = std::max(area.max_row, wrapped_r);
            area.min_col = std::min(area.min_col, wrapped_c);
            area.max_col = std::max(area.max_col, wrapped_c);
        }
    }

    // If no characters found, use a minimal area at rule position
    if (!found_any) {
        int wrapped_r = wrap_row(ro);
        int wrapped_c = wrap_col(co);
        area = {wrapped_r, wrapped_r, wrapped_c, wrapped_c};
    }

    return area;
}

std::vector<RuleApplication> Derivation::gatherApplicableRules(wchar_t key) {
    std::vector<RuleApplication> applicable_rules;

    if (incremental && !stats_fp) {
        Active &act = active_for(key);
        if (act.live == 0) return applicable_rules;
        for (int cell = 0; cell < row * col; ++cell) {
            if (!act.count[cell]) continue;
            const int r = cell / col, c = cell % col;
            each_applicable(key, r, c, [&](uint32_t ri, const Grammar2D::Rule &rule) {
                applicable_rules.push_back({{r, c}, &rule, ri, rule.weight});
            });
        }
        return applicable_rules;
    }

    const auto &a = anchors_for(key);

    std::vector<std::pair<int, int> > xx;
    for (auto nit = x.begin(); nit != x.end(); ++nit) {
        if (a.find(nit->second) != a.end())
            xx.push_back(nit->first);
    }
    // Same canonical ordering as step(): see comment there.
    std::sort(xx.begin(), xx.end());

    for (auto nit = xx.begin(); nit != xx.end(); ++nit) {
        auto &n = x[*nit];
        auto res = g.R.find(n);
        if (res != g.R.end()) {
            auto &rs = res->second;
            for (uint32_t ri : *candidates(n, key, nit->first, nit->second)) {
                const auto &rule = rs[ri];
                if (rule.probe_ch) {
                    wchar_t sc = screen_chars[wrap_row(nit->first + rule.probe_dr) * col
                                              + wrap_col(nit->second + rule.probe_dc)];
                    if (sc == L' ') sc = L'~';
                    if (sc != rule.probe_ch) continue;
                }
                if (stats_fp) ++stats[stats_key(n, ri)].considered;
                bool app = apply_impl<true>(nit->first - rule.ro, nit->second - rule.co, rule);
                if (app) {
                    if (stats_fp) ++stats[stats_key(n, ri)].applicable_locs;
                    applicable_rules.push_back({*nit, &rule, ri, rule.weight});
                }
            }
        }
    }

    return applicable_rules;
}

bool Derivation::stepMultithreaded(wchar_t key, int &score, Grammar2D::Rule *dbgrule,
                                   std::vector<wchar_t> *sounds, char src) {
    // Discrete-event semantics: keypresses and non-zero-interval timings fire
    // exactly one rule per event. Parallel firing only allowed for continuous
    // (interval==0) timings, where many cells naturally update per tick.
    auto tit = g.timing_chars.find(key);
    bool parallel_allowed = (g.thread_count > 1)
                         && (src != 'k')
                         && (tit != g.timing_chars.end())
                         && (tit->second == 0);
    if (!parallel_allowed) {
        bool result = step(key, score, dbgrule, src);
        // Collect sound from the applied rule if successful
        if (result && sounds && dbgrule && dbgrule->sound != 0) {
            sounds->push_back(dbgrule->sound);
        }
        return result;
    }

    auto applicable_rules = gatherApplicableRules(key);
    if (applicable_rules.empty()) {
        return false;
    }

    // Shuffle applicable rules to eliminate order bias in conflict detection
    for (size_t i = applicable_rules.size() - 1; i > 0; --i) {
        size_t j = random() % (i + 1);
        std::swap(applicable_rules[i], applicable_rules[j]);
    }

    std::vector<RuleApplication> selected_rules;
    std::vector<ScreenArea> selected_areas;

    double total_weight = 0.0;
    for (const auto& app : applicable_rules) {
        total_weight += app.weight;
    }

    while (!applicable_rules.empty() && selected_rules.size() < static_cast<size_t>(g.thread_count)) {
        double prob = static_cast<double>(random()) / RAND_MAX * total_weight;
        double sum_weight = 0.0;
        size_t selected_idx = 0;

        for (size_t i = 0; i < applicable_rules.size(); ++i) {
            sum_weight += applicable_rules[i].weight;
            if (sum_weight >= prob) {
                selected_idx = i;
                break;
            }
        }

        auto& selected = applicable_rules[selected_idx];
        ScreenArea area = calculateRuleArea(
            selected.position.first - selected.rule->rq,
            selected.position.second - selected.rule->cq,
            *selected.rule
        );

        bool conflicts = false;
        for (const auto& existing_area : selected_areas) {
            if (area.overlaps(existing_area)) {
                conflicts = true;
                break;
            }
        }

        if (!conflicts) {
            selected_rules.push_back(selected);
            selected_areas.push_back(area);
            if (dbgrule && selected_rules.size() == 1) {
                *dbgrule = *selected.rule;
            }
        }

        total_weight -= selected.weight;
        applicable_rules.erase(applicable_rules.begin() + selected_idx);
    }

    if (selected_rules.empty()) {
        return false;
    }

    // Track threading stats for debugging
    g_total_steps++;
    if (selected_rules.size() > 1) g_parallel_steps++;

    if (selected_rules.size() == 1) {
        bool applied = apply_impl<false>(
            selected_rules[0].position.first - selected_rules[0].rule->rq,
            selected_rules[0].position.second - selected_rules[0].rule->cq,
            *selected_rules[0].rule
        );
        if (applied) {
            score += selected_rules[0].rule->reward;
            if (stats_fp) ++stats[stats_key(selected_rules[0].rule->lhs, selected_rules[0].rule_index)].applied;
            ++event_step;
            ++batch_step;
            if (trace_fp) log_apply(score, src, key,
                                    selected_rules[0].rule->lhs, selected_rules[0].rule_index,
                                    selected_rules[0].position.first, selected_rules[0].position.second);
            // Collect sound from successfully applied rule
            if (sounds && selected_rules[0].rule->sound != 0) {
                sounds->push_back(selected_rules[0].rule->sound);
            }
        }
        return applied;
    }

    std::vector<std::future<bool>> futures;
    std::vector<int> rewards;
    std::vector<wchar_t> rule_sounds;

    for (const auto& app : selected_rules) {
        rewards.push_back(app.rule->reward);
        rule_sounds.push_back(app.rule->sound);
        // Use global thread pool (limit tasks to program's thread_count preference)
        if (global_thread_pool && futures.size() < static_cast<size_t>(g.thread_count)) {
            futures.push_back(global_thread_pool->enqueue([this, app]() {
                // Fine-grained locking - most processing happens in parallel
                return apply_impl<false>(
                    app.position.first - app.rule->rq,
                    app.position.second - app.rule->cq,
                    *app.rule
                );
            }));
        } else {
            // If no global pool or exceeding program's thread preference, run sequentially
            bool applied = apply_impl<false>(
                app.position.first - app.rule->rq,
                app.position.second - app.rule->cq,
                *app.rule
            );
            // Create a resolved future for consistency
            std::promise<bool> promise;
            promise.set_value(applied);
            futures.push_back(promise.get_future());
        }
    }

    bool any_applied = false;
    for (size_t i = 0; i < futures.size(); ++i) {
        if (futures[i].get()) {
            score += rewards[i];
            // The batch is one step however many rules it carries, so the
            // counter advances on the first rule that lands and then holds.
            if (!any_applied) ++batch_step;
            any_applied = true;
            if (stats_fp) ++stats[stats_key(selected_rules[i].rule->lhs, selected_rules[i].rule_index)].applied;
            ++event_step;
            if (trace_fp) log_apply(score, src, key,
                                    selected_rules[i].rule->lhs, selected_rules[i].rule_index,
                                    selected_rules[i].position.first, selected_rules[i].position.second);
            // Collect sound from successfully applied rule
            if (sounds && rule_sounds[i] != 0) {
                sounds->push_back(rule_sounds[i]);
            }
        }
    }

    return any_applied;
}

std::pair<int, int> Derivation::getThreadingStats() {
    return {g_parallel_steps, g_total_steps};
}

void Derivation::initializeGlobalThreadPool(int max_threads) {
    if (!global_thread_pool) {
        // Use provided max_threads, or auto-detect if 0
        size_t thread_count;
        if (max_threads > 0) {
            thread_count = static_cast<size_t>(max_threads);
        } else {
            thread_count = std::thread::hardware_concurrency();
            if (thread_count == 0) thread_count = 4; // fallback
        }
        global_thread_pool = std::make_unique<ThreadPool>(thread_count);
    }
}

// --- Instrumentation ---

bool Derivation::apply_recorded(wchar_t lhs, size_t idx, int ro, int co) {
    auto it = g.R.find(lhs);
    if (it == g.R.end() || idx >= it->second.size()) return false;
    const auto &rule = it->second[idx];
    return apply_impl<false>(ro - rule.rq, co - rule.cq, rule);
}

void Derivation::log_apply(int score, char src, wchar_t trig, wchar_t lhs, size_t idx, int ro, int co) {
    if (!trace_fp) return;
    const wchar_t *head = L"";
    int src_line = 0;
    auto it = g.R.find(lhs);
    if (it != g.R.end() && idx < it->second.size()) {
        head = it->second[idx].lhsa.c_str();
        src_line = it->second[idx].source_line;
    }
    // batch_step trails the rule head (which may contain spaces but never a
    // tab), so every analyzer that indexes columns positively is unaffected.
    fprintf(trace_fp, "apply\t%llu\t%d\t%c\t%lc\t%lc\t%zu\t%d\t%d\t%d\t%ls\t%llu\n",
            (unsigned long long)event_step, score,
            src ? src : '-',
            (wint_t)trig, (wint_t)lhs, idx, ro, co, src_line, head,
            (unsigned long long)batch_step);
}

void Derivation::log_cellwrite(uint64_t step, int r, int c,
                               wchar_t old_char, wchar_t new_char,
                               bool is_transient,
                               wchar_t memc_old, wchar_t memc_new,
                               const wchar_t *head) {
    if (!trace_fp) return;
    auto safe = [](wchar_t w) -> wint_t {
        // null-byte slot for "unknown / off-screen" sentinel; render as '?'
        return w == 0 ? (wint_t)L'?' : (wint_t)w;
    };
    fprintf(trace_fp, "cellwrite\t%llu\t%d\t%d\t%lc\t%lc\t%d\t%lc\t%lc\t%ls\n",
            (unsigned long long)step, r, c,
            safe(old_char), safe(new_char),
            is_transient ? 1 : 0,
            safe(memc_old), safe(memc_new),
            head ? head : L"");
}

void Derivation::dump_memory(FILE *fp, uint64_t step) const {
    if (!fp || !memory) return;
    fprintf(fp, "# memsnap\tstep=%llu\trows=%d\tcols=%d\n",
            (unsigned long long)step, row, col);
    fprintf(fp, "# r\tc\tchar\tfore\tback\tfore_attrs\tback_attrs\n");
    for (int r = 0; r < row; ++r) {
        for (int c = 0; c < col; ++c) {
            const G &g = memory[r * col + c];
            // Skip default cells (matches restart() initial values) to keep dump small.
            if (g.c == L' ' && g.fore == 7 && g.back == 0
                && g.fore_attrs == 0 && g.back_attrs == 0) continue;
            fprintf(fp, "%d\t%d\t%lc\t%d\t%d\t%d\t%d\n",
                    r, c, (wint_t)g.c,
                    (int)g.fore, (int)g.back,
                    g.fore_attrs, g.back_attrs);
        }
    }
}

void Derivation::log_program_load(const std::string &path, int score) {
    if (trace_fp) {
        fprintf(trace_fp, "program_load\t%llu\t%d\t%s\n",
                (unsigned long long)event_step, score, path.c_str());
    }
}

void Derivation::log_program_unload(const std::string &path, int score) {
    if (trace_fp) {
        fprintf(trace_fp, "program_unload\t%llu\t%d\t%s\n",
                (unsigned long long)event_step, score, path.c_str());
    }
}

void Derivation::log_program_exit(int score) {
    if (trace_fp) {
        fprintf(trace_fp, "program_exit\t%llu\t%d\n",
                (unsigned long long)event_step, score);
    }
}

void Derivation::dump_stats_for_program(const std::string &path) {
    if (!stats_fp || stats.empty()) {
        stats.clear();
        return;
    }
    // Build sorted view
    struct Row {
        wchar_t lhs;
        size_t idx;
        RuleStats s;
        const Grammar2D::Rule *rule;
    };
    std::vector<Row> rows;
    rows.reserve(stats.size());
    for (const auto &kv : stats) {
        wchar_t lhs = static_cast<wchar_t>(kv.first >> 32);
        size_t idx = static_cast<size_t>(kv.first & 0xFFFFFFFFu);
        const Grammar2D::Rule *rp = nullptr;
        auto it = g.R.find(lhs);
        if (it != g.R.end() && idx < it->second.size()) rp = &it->second[idx];
        rows.push_back({lhs, idx, kv.second, rp});
    }
    std::sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
        if (a.s.applied != b.s.applied) return a.s.applied > b.s.applied;
        // tie-break: wasted-applicability ratio (applicable_locs / max(applied,1)) desc
        double ra = (double)a.s.applicable_locs / (double)(a.s.applied ? a.s.applied : 1);
        double rb = (double)b.s.applicable_locs / (double)(b.s.applied ? b.s.applied : 1);
        if (ra != rb) return ra > rb;
        if (a.s.applicable_locs != b.s.applicable_locs) return a.s.applicable_locs > b.s.applicable_locs;
        return a.s.considered > b.s.considered;
    });

    fprintf(stats_fp, "# program\t%s\n", path.c_str());
    fprintf(stats_fp, "# applied\tapplicable\tconsidered\treward\trule_key\tlhs\tidx\tsrc_line\tctx\tctxrep\thead\trhs_preview\n");
    for (const auto &r : rows) {
        if (r.rule) {
            // Build RHS preview: first ~24 chars, replace newlines/tabs with spaces
            std::wstring preview = r.rule->rhs.substr(0, 24);
            for (auto &c : preview) {
                if (c == L'\n' || c == L'\t') c = L' ';
            }
            fprintf(stats_fp, "%u\t%u\t%u\t%d\t%lc\t%lc\t%zu\t%d\t%lc\t%lc\t%ls\t%ls\n",
                    r.s.applied, r.s.applicable_locs, r.s.considered,
                    r.rule->reward,
                    (wint_t)r.rule->key, (wint_t)r.lhs, r.idx, r.rule->source_line,
                    (wint_t)(r.rule->ctx == (wchar_t)-1 ? L'?' : r.rule->ctx),
                    (wint_t)r.rule->ctxrep,
                    r.rule->lhsa.c_str(),
                    preview.c_str());
        } else {
            fprintf(stats_fp, "%u\t%u\t%u\t-\t-\t%lc\t%zu\t-\t-\t-\t-\t-\n",
                    r.s.applied, r.s.applicable_locs, r.s.considered,
                    (wint_t)r.lhs, r.idx);
        }
    }
    fprintf(stats_fp, "\n");
    fflush(stats_fp);
    stats.clear();
}

std::string zg::resolve_program_path(const std::string& program_path,
                                     const std::string& current_config) {
    // Absolute paths stand as written.
    if (!program_path.empty() && program_path[0] == '/') {
        return program_path;
    }

    // Relative to the directory of the program that named it, exactly as an
    // #include resolves.
    std::string base_path;
    size_t last_slash = current_config.find_last_of("/");
    if (last_slash != std::string::npos) {
        base_path = current_config.substr(0, last_slash) + "/" + program_path;
    } else {
        base_path = program_path;
    }

    struct stat buffer;
    if (stat(base_path.c_str(), &buffer) == 0 && S_ISREG(buffer.st_mode)) {
        return base_path;
    }

    // A directory names its index; a missing file may be the compressed one.
    if (!base_path.ends_with(".cfg") && !base_path.ends_with(".cfg.gz")) {
        std::string index_path = base_path + "/index.cfg";
        if (stat(index_path.c_str(), &buffer) == 0) {
            return index_path;
        }
        std::string index_gz_path = index_path + ".gz";
        if (stat(index_gz_path.c_str(), &buffer) == 0) {
            return index_gz_path;
        }
    } else {
        std::string gz_path = base_path + ".gz";
        if (stat(gz_path.c_str(), &buffer) == 0) {
            return gz_path;
        }
    }

    // Nothing matched: hand back the plain path and let the load report it.
    return base_path;
}
