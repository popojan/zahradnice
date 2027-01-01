#include "grammar.h"
#include "wide_io.h"
#include <map>
#include <tuple>
#include <cwchar>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <zlib.h>
#include <algorithm>
#include <climits>
#include <cctype>

#ifdef __GLIBCXX__
// The library's own handler prints the type of a stray exception, and for that
// links a demangler, a tenth of a static binary. There are none to print here.
namespace __gnu_cxx { void __verbose_terminate_handler() { std::abort(); } }
#endif

static std::string decompress_gzip_file(const std::string& filename) {
    gzFile file = gzopen(filename.c_str(), "rb");
    if (!file) return "";

    std::string result;
    char buffer[4096];
    int bytes_read;

    while ((bytes_read = gzread(file, buffer, sizeof(buffer))) > 0) {
        result.append(buffer, bytes_read);
    }

    gzclose_r(file);         // gzclose would link the compressor too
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

    // Changed, or the original (only if it's a regular file)
    if (const std::string own = zg::changed(fname); own != fname) filename = own;
    else if (stat(filename.c_str(), &buffer) == 0 && S_ISREG(buffer.st_mode)) {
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
        if (!read_file(filename, content)) return "";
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

        // Substitution sites: a directive's arguments, a starting symbol, or a
        // rule header's score/weight tail (from column 10 -- everything before it is a
        // single-character positional field). Bodies, `#!` and plain comments
        // are left verbatim.
        if (line.size() > 1 && line[0] == '#' && line[1] != '!') {
            size_t sp = line.find(' ');
            if (sp != std::string::npos && sp > 1
                && !substituteParams(line, sp + 1, fname, lineno)) return "";
        } else if (!line.empty() && line[0] == '=') {
            if (!substituteParams(line, 10, fname, lineno)) return "";
        } else if (!line.empty() && line[0] == '^') {
            if (!substituteParams(line, 1, fname, lineno)) return "";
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
        std::fprintf(stderr, "%s\n", load_error.c_str());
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
                                double interval = std::wcstod(args.c_str() + space_pos + 1, nullptr);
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
                            // #mouse left b [w h]
                            size_t sp = args.find(L' ');
                            std::string event(args.begin(), args.begin() + std::min(sp, args.size()));
                            static const std::set<std::string> known = {
                                "left", "middle", "right", "drag", "rightdrag", "wheelup", "wheeldown"};
                            if (sp == std::wstring::npos || sp + 1 >= args.size() || !known.count(event)) {
                                load_error = fname + ": bad #mouse directive: " + event;
                                std::fprintf(stderr, "%s\n", load_error.c_str());
                                return false;
                            }
                            mouse[event] = args[sp + 1];
                            if (args.size() > sp + 2) {
                                int w = 0, h = 0;
                                if (std::swscanf(args.c_str() + sp + 2, L"%d %d", &w, &h) != 2 || w < 1 || h < 1) {
                                    load_error = fname + ": bad #mouse tile, want <width> <height>: " + event;
                                    std::fprintf(stderr, "%s\n", load_error.c_str());
                                    return false;
                                }
                                mouse_tile[args[sp + 1]] = {w, h};
                            }
                        } else if (keyword == L"sound") {
                            // #sound S sine 440 100, or a path to a WAV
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
                                        engine_actions[control_char] = to_utf8(args.substr(action_start));
                                    }
                                }
                            }
                        } else if (keyword == L"help") {
                            // #help Help text for status line
                            help_text = args;
                        } else if (keyword == L"world") {
                            int vals[2] = {0, 0};
                            parse_ints<2>(args, vals);
                            if (vals[0] < 1 || vals[1] < 1 || 1.0 * vals[0] * vals[1] * grid_width * grid_height > 4e6) {
                                load_error = "#world needs a width and a height, of four million cells at most";
                                return false;
                            }
                            world_width = vals[0];
                            world_height = vals[1];
                        } else if (keyword == L"follow") {
                            if (!args.empty()) follow = args[0];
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
                S.push_back({'^', '^', L"^"});  // Special marker for clear request
            } else {
                // A last `?`: this symbol is the caller's to choose.
                const bool param = line.length() > 4 && line.back() == L'?';
                const size_t end = line.length() - param;
                // Whatever stands before the two positions is the word.
                const size_t at = std::max<size_t>(end, 4) - 2;
                // Position indicators are still ASCII, so we can convert back
                char ul = at < end ? static_cast<char>(line[at]) : 'c';
                char lr = at + 1 < end ? static_cast<char>(line[at + 1]) : 'c';
                S.push_back({ul, lr, line.substr(1, at - 1), param});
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
    // Last, for a rule may come before the #transient that concerns it.
    for (auto &family : R)
        for (auto &r : family.second) compile(r);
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
        if (!(weight > 0)) return;   // switched off: it never fires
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
    triggers.insert(rule.key);
    std::replace(rule.rhs.begin(), rule.rhs.end(), L'*', rule.lhs);
    R[s].push_back(rule);
}

// The drawing, once and for all: which cells to read and which to write, as
// offsets from the anchor. `@`, `&`, `%`, `~` and the direction of the body
// mean nothing from here on.
void Grammar2D::compile(Rule &rule) const {
    const bool horiz = rule.cq > rule.co;
    // On the screen a blank is a space, whatever the field calls it.
    auto blank = [](wchar_t c) { return c == L'~' ? L' ' : c; };
    std::vector<Read> &reads = rule.reads;
    reads.assign(1, {0, 0, L'@', rule.lhs, rule.lhs});
    int br = 0, bc = 0;
    for (size_t i = 0; i < rule.rhs.size(); ++i, ++bc) {
        const wchar_t ch = rule.rhs[i];
        if (ch == L'\n') { ++br; bc = -1; continue; }
        if (ch == L' ') continue;
        const int side = horiz ? bc - rule.cm : br - rule.rm;
        if (side < 0) {
            if (br == rule.ro && bc == rule.co) continue;
            wchar_t a = blank(ch), b = a;
            if (ch == L'@') a = b = rule.lhs;
            else if (ch == L'&' || ch == L'!') a = b = blank(rule.ctx);
            else if (ch == L'%') {
                a = blank(rule.ctx);
                b = rule.ctxrep == L' ' ? NONE : blank(rule.ctxrep);
            }
            reads.push_back({static_cast<short>(br - rule.ro), static_cast<short>(bc - rule.co), ch, a, b});
        } else if (side > 0) {
            wchar_t c = ch == L'@' ? rule.rep : ch;
            if (c == L'&') c = rule.ctxrep;
            if (c == L' ') continue;
            rule.writes.push_back({static_cast<short>(br - rule.rq), static_cast<short>(bc - rule.cq),
                                   blank(c), c == L'$', transient_chars.count(c) > 0,
                                   ch == L'@' && rule.typed()});
        }
    }
    auto pin = std::find_if(reads.begin() + 1, reads.end(), [](const Read &r) { return r.exact(); });
    if (pin != reads.end()) std::rotate(reads.begin() + 1, pin, pin + 1);
}

Derivation::Derivation(): memory(nullptr), screen_chars(nullptr), clear_needed(true), row(0), col(0) {
}

void Derivation::reset(const Grammar2D &g, int row, int col) {
    this->g = g;
    followed_ = -1;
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
    if (!display_) return;
    for (char fore = 0; fore < 8; ++fore)
        for (char back = 0; back < 8; ++back) display_->register_pair(getColor(fore, back), fore, back);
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
    if (!g.S.empty() && g.S[0].ul == '^' && g.S[0].lr == '^' && g.S[0].s == L"^") {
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
        const std::wstring word = (s.param && param_key) ? std::wstring(1, param_key) : s.s;
        const int len = word.size();
        // Use grid-aligned effective dimensions consistent with wrap functions
        int effective_col = (col / g.grid_width) * g.grid_width;
        int effective_row = ((row - 1) / g.grid_height) * g.grid_height;
        int c = col / 2;
        int r = row / 2;
        if (s.lr == 'l') {
            c = 0;
        } else if (s.lr == 'r') {
            c = effective_col - len;
        } else if (s.lr == 'c') {
            c = col / 2 - (len - 1) / 2;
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
        const bool fill = s.lr == '*';
        int r_lo = (r == -1) ? 1 : r, r_hi = (r == -1) ? row - 1 : r;
        int c_lo = fill ? 0 : c, c_hi = fill ? col - 1 : c + len - 1;
        for (int rr = r_lo; rr <= r_hi; ++rr) {
            for (int cc = std::max(c_lo, 0); cc <= std::min(c_hi, col - 1); ++cc) {
                const wchar_t sym = word[(cc - c_lo) % len];
                if (display_) display_->put(rr, cc, sym, 0, 0);
                screen_chars[rr * col + cc] = sym;
                if (sym == g.follow) followed_ = rr * col + cc;
                ink[rr * col + cc] = {0, 0};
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
            if (g.hears(rrr, key)) a.insert(rrr.lhs);
        }
    }
    return anchor_cache.emplace(key, std::move(a)).first->second;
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
        auto pinned = [](const Grammar2D::Rule &r) { return r.reads.size() > 1 && r.reads[1].exact(); };
        // Index on the probe cell most of the family shares.
        std::map<std::pair<int, int>, int> tally;
        for (const auto &r : rs)
            if (g.hears(r, key) && pinned(r))
                ++tally[{r.reads[1].dr, r.reads[1].dc}];
        int best = 0;
        for (const auto &t : tally)
            if (t.second > best) { best = t.second; idx.dr = t.first.first;
                                   idx.dc = t.first.second; }
        idx.has_probe = best > 0;
        for (size_t i = 0; i < rs.size(); ++i) {
            const auto &r = rs[i];
            if (!g.hears(r, key)) continue;
            if (idx.has_probe && pinned(r)
                && r.reads[1].dr == idx.dr && r.reads[1].dc == idx.dc)
                idx.by_char[r.reads[1].a].push_back(static_cast<uint32_t>(i));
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
    if (n == L' ') return;      // a blank is nothing to rewrite
    auto res = g.R.find(n);
    if (res == g.R.end()) return;
    // Those the pinned character admits and those it says nothing of, both
    // ascending, merged into plain scan order.
    static const std::vector<uint32_t> none;
    const RuleIndex &idx = rules_for(n, key);
    const std::vector<uint32_t> *hit = &none;
    if (idx.has_probe) {
        auto it = idx.by_char.find(screen_chars[wrap_row(r + idx.dr) * col + wrap_col(c + idx.dc)]);
        if (it != idx.by_char.end()) hit = &it->second;
    }
    for (size_t i = 0, j = 0; i < hit->size() || j < idx.others.size();) {
        const bool first = j == idx.others.size() || (i < hit->size() && (*hit)[i] < idx.others[j]);
        const uint32_t ri = first ? (*hit)[i++] : idx.others[j++];
        const auto &rule = res->second[ri];
        if (stats_fp) ++stats[stats_key(n, ri)].considered;
        if (matches(r, c, rule)) f(ri, rule);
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
        // Several writes to a cell are one change, from what it was before them.
        std::stable_sort(dirty.begin(), dirty.end(),
                         [](const Dirty &x, const Dirty &y) { return x.cell < y.cell; });
        dirty.erase(std::unique(dirty.begin(), dirty.end(),
                                [](const Dirty &x, const Dirty &y) { return x.cell == y.cell; }), dirty.end());
        for (auto &ka : active) {
            Active &a = ka.second;
            if (++stamp_now == 0) { std::fill(stamp.begin(), stamp.end(), 0); stamp_now = 1; }
            auto touch = [&](int cell) {
                if (stamp[cell] == stamp_now) return;
                stamp[cell] = stamp_now;
                active_refresh(ka.first, a, cell);
            };
            for (const Dirty &d : dirty) {
                const wchar_t is = screen_chars[d.cell];
                if (is == d.was) continue;
                if (a.count[d.cell] || a.rewrites(is)) touch(d.cell);
                const int r = d.cell / col, c = d.cell % col;
                for (wchar_t ch : {d.was, is}) {
                    auto it = a.readers.find(ch);
                    if (it == a.readers.end()) continue;
                    const Active::Reader *last = nullptr;       // sorted by offset
                    int cell = 0;
                    for (const auto &rd : it->second) {
                        if (!last || rd.dr != last->dr || rd.dc != last->dc)
                            cell = wrap_row(r - rd.dr) * col + wrap_col(c - rd.dc);
                        last = &rd;
                        if (screen_chars[cell] == rd.anchor) touch(cell);
                    }
                }
            }
            for (int cell : a.fringe) touch(cell);
            if (a.updates > (1u << 20)) active_rebuild_tree(a);
        }
        dirty.clear();
    }
    auto it = active.find(key);
    if (it != active.end()) return it->second;

    Active &a = active[key];
    std::set<std::tuple<wchar_t, int, int, wchar_t>> readers;
    for (const auto &rr : g.R)
        for (const auto &rule : rr.second) {
            if (!g.hears(rule, key)) continue;
            for (size_t i = 1; i < rule.reads.size(); ++i) {
                const auto &rd = rule.reads[i];
                for (wchar_t ch : {rd.a, rd.b})
                    if (ch != Grammar2D::NONE) readers.insert({ch, rd.dr, rd.dc, rule.lhs});
            }
        }
    for (const auto &[ch, dr, dc, anchor] : readers)
        a.readers[ch].push_back({static_cast<short>(dr), static_cast<short>(dc), anchor});
    a.anchor.assign(0x10000, 0);
    for (wchar_t s : anchors_for(key))
        if (static_cast<uint32_t>(s) < a.anchor.size()) a.anchor[s] = 1;
    a.weight.assign(row * col, 0.0);
    a.count.assign(row * col, 0);
    a.tree.assign(row * col + 1, 0.0);
    for (int cell = 0; cell < row * col; ++cell) active_refresh(key, a, cell);
    // These read wrapped neighbours but are nobody's, and nothing writes there.
    for (int r = 1; r < row; ++r)
        for (int c = r > effective_max_row ? 0 : effective_max_col; c < col; ++c)
            if (a.rewrites(screen_chars[r * col + c])) a.fringe.push_back(r * col + c);
    active_rebuild_tree(a);
    return a;
}

bool Derivation::step_incremental(wchar_t key, int &score, Grammar2D::Fired *fired, char src) {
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
    return fire(key, r, c, *pick, pick_idx, score, fired, src);
}

bool Derivation::fire(wchar_t key, int r, int c, const Grammar2D::Rule &rule, size_t idx,
                      int &score, Grammar2D::Fired *fired, char src) {
    apply(r, c, rule, key);
    *fired = rule;
    score += rule.reward;
    if (stats_fp) ++stats[stats_key(rule.lhs, idx)].applied;
    ++event_step;
    if (trace_fp) log_apply(score, src, key == L'?' && letter ? letter : key, rule.lhs, idx, r, c);
    return true;
}

bool Derivation::step_scan(wchar_t key, int r0, int r1, int c0, int c1,
                           int &score, Grammar2D::Fired *fired, char src) {
    struct Cand { int r, c; uint32_t idx; const Grammar2D::Rule *rule; };
    std::vector<Cand> cands;
    double sumw = 0.0;
    for (int r = r0; r < std::min(r1, row); ++r)
        for (int c = c0; c < std::min(c1, col); ++c)
            each_applicable(key, r, c, [&](uint32_t ri, const Grammar2D::Rule &rule) {
                if (stats_fp) ++stats[stats_key(rule.lhs, ri)].applicable_locs;
                cands.push_back({r, c, ri, &rule});
                sumw += rule.weight;
            });
    // random() advances only when a rule is selected, which replay relies on.
    if (cands.empty()) return false;
    double prob = static_cast<double>(random()) / RAND_MAX * sumw;
    const Cand *pick = &cands.back();
    double cum = 0.0;
    for (const auto &k : cands)
        if ((cum += k.rule->weight) >= prob) { pick = &k; break; }
    return fire(key, pick->r, pick->c, *pick->rule, pick->idx, score, fired, src);
}

wchar_t Derivation::heard(wchar_t key) {
    if (key == L'?' || !g.triggers.count(L'?')) return key;
    letter = key;
    return g.triggers.count(key) || !g.is_letter(key) ? key : L'?';
}

bool Derivation::step_at(wchar_t key, int r, int c, int &score,
                         Grammar2D::Fired *fired, char src) {
    key = heard(key);
    if (r < 1 || r >= row || c < 0 || c >= col) return false;
    const auto [tw, th] = g.tile_of(key);
    const int r0 = (r - 1) / th * th + 1;
    const int c0 = c / tw * tw;
    return step_scan(key, r0, r0 + th, c0, c0 + tw, score, fired, src);
}

bool Derivation::step(wchar_t key, int &score, Grammar2D::Fired *fired, char src) {
    key = heard(key);
    if (incremental && !stats_fp) return step_incremental(key, score, fired, src);
    return step_scan(key, 1, row, 0, col, score, fired, src);
}

void Derivation::restart() {
    active_valid = false;
    if (display_) display_->clear();
    ink.assign(row * col, {0, 0});
    for (int r = 0; r < row; ++r) {
        for (int c = 0; c < col; ++c) {
            memory[r * col + c] = {L' ', 7, 0, 0, 0};
            screen_chars[r * col + c] = L' ';
        }
    }
}

bool Derivation::matches(int r, int c, const Grammar2D::Rule &rule) const {
    auto holds = [&](const Grammar2D::Read &rd) {
        return rd.matches(screen_chars[wrap_row(r + rd.dr) * col + wrap_col(c + rd.dc)]);
    };
    for (size_t i = 1; i < rule.reads.size(); ++i)
        if (!holds(rule.reads[i])) return false;
    // The anchor too: past the last whole #grid tile it is read off the wrapped field.
    return holds(rule.reads[0]);
}

std::vector<CellProbe> Derivation::explain(int r, int c, const Grammar2D::Rule &rule) const {
    std::vector<CellProbe> probes;
    auto shown = [](wchar_t ch) { return ch == L' ' ? L'~' : ch; };
    for (const auto &rd : rule.reads) {
        const int sr = wrap_row(r + rd.dr), sc = wrap_col(c + rd.dc);
        const wchar_t ch = screen_chars[sr * col + sc];
        const bool open = rd.token == L'!' || rd.token == L'%';
        probes.push_back({rd.dr + rule.ro, rd.dc + rule.co, sr, sc, rd.token,
                          open ? rd.token : shown(rd.a), shown(ch), rd.matches(ch)});
    }
    return probes;
}

void Derivation::apply(int r, int c, const Grammar2D::Rule &rule, wchar_t key) {
    for (const auto &w : rule.writes) {
        const int wr = wrap_row(r + w.dr), wc = wrap_col(c + w.dc), cell = wr * col + wc;
        G &mem = memory[cell];
        G d = {w.c, rule.fore, rule.back, rule.fore_attrs, rule.back_attrs};
        if (w.typed) d.c = quoted(key == L'?' && letter ? letter : key);
        if (w.restore) d = mem;
        else if (rule.back > 7) { d.back = mem.back; d.back_attrs = mem.back_attrs; }

        const wchar_t old_screen = screen_chars[cell], old_memc = mem.c;
        const int pair = getColor(d.fore, d.back), attrs = d.fore_attrs | d.back_attrs;
        if (display_) display_->put(wr, wc, awake(d.c), pair, attrs);
        screen_chars[cell] = d.c;
        if (d.c == g.follow) followed_ = cell;
        ink[cell] = {static_cast<short>(pair), static_cast<short>(attrs)};
        // A transient character leaves what is underneath, but for the paper.
        if (!w.transient) mem = d;
        else { mem.back = d.back; mem.back_attrs = d.back_attrs; }

        if (trace_fp && !watch_cells.empty() && watch_cells.count({wr, wc}))
            log_cellwrite(event_step + 1, wr, wc, old_screen, d.c, w.transient,
                          old_memc, mem.c, rule.lhsa.c_str());
        if (active_valid && d.c != old_screen) dirty.push_back({cell, old_screen});
    }
}

void Derivation::redraw() {
    if (!display_) return;
    display_->clear();
    for (int cell = col; cell < row * col; ++cell)
        if (screen_chars[cell] != L' ' || ink[cell].pair)
            display_->put(cell / col, cell % col, awake(screen_chars[cell]), ink[cell].pair, ink[cell].attrs);
}

Derivation::G Derivation::shown(int cell) const {
    // Pairs are numbered from 1, eight backgrounds to a foreground; 0 is a
    // cell no rule has written.
    const Ink &i = ink[cell];
    const int pair = i.pair > 0 ? i.pair - 1 : 7 * 8;
    return {screen_chars[cell], static_cast<char>(pair / 8), static_cast<char>(pair % 8), i.attrs, 0};
}

void Derivation::paint(int cell, const G &top, const G &under) {
    const int pair = getColor(top.fore, top.back);
    screen_chars[cell] = top.c;
    if (top.c == g.follow) followed_ = cell;
    ink[cell] = {static_cast<short>(pair), static_cast<short>(top.fore_attrs)};
    memory[cell] = under;
    active_valid = false;
    if (display_ && (top.c != L' ' || top.back)) display_->put(cell / col, cell % col, awake(top.c), pair, top.fore_attrs);
}

int Derivation::getColor(char fore, char back) {
    const bool known = fore >= 0 && fore < 8 && back >= 0 && back < 8;
    return known ? fore * 8 + back + 1 : -1;
}

bool Derivation::apply_recorded(wchar_t lhs, size_t idx, int ro, int co, wchar_t key) {
    auto it = g.R.find(lhs);
    if (it == g.R.end() || idx >= it->second.size()) return false;
    apply(ro, co, it->second[idx], key);
    return true;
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
    fprintf(trace_fp, "apply\t%llu\t%d\t%c\t%lc\t%lc\t%zu\t%d\t%d\t%d\t%ls\n",
            (unsigned long long)event_step, score,
            src ? src : '-',
            (wint_t)trig, (wint_t)lhs, idx, ro, co, src_line, head);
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

bool zg::use_changes = false;

std::string zg::change_of(const std::string& path) {
    const std::string dir = path.substr(0, path.find('/') + 1);
    if (dir == "user/" || dir == "changes/") return path;
    return "changes/" + path.substr(std::min(path.find_first_not_of("./"), path.size()));
}

std::string zg::changed(const std::string& path) {
    struct stat buffer;
    const std::string own = change_of(path);
    return use_changes && own != path && stat(own.c_str(), &buffer) == 0 && S_ISREG(buffer.st_mode) ? own : path;
}

// One name for one file: `a/../b` is `b`, for paths are compared.
static std::string tidy_path(const std::string& path) {
    std::vector<std::string> parts;
    for (size_t i = 0; i <= path.size();) {
        size_t j = std::min(path.find('/', i), path.size());
        std::string part = path.substr(i, j - i);
        i = j + 1;
        if (part == ".." && !parts.empty() && !parts.back().empty() && parts.back() != "..")
            parts.pop_back();
        else if (part != "." && (!part.empty() || j == 0))
            parts.push_back(part);
    }
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) out += (i ? "/" : "") + parts[i];
    return out.empty() ? path : out;
}

static std::string find_program(const std::string& program_path,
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

std::string zg::resolve_program_path(const std::string& program_path,
                                     const std::string& current_config) {
    return tidy_path(find_program(program_path, current_config));
}

bool zg::print_text(const std::string& action, std::string& text) {
    if (action != "print" && action.compare(0, 6, "print ") != 0) return false;
    text = action.size() > 6 ? action.substr(6) : "";
    for (size_t at = 0; (at = text.find("\\n", at)) != std::string::npos; ++at)
        text.replace(at, 2, "\n");
    return true;
}

std::string zg::quit_reason(const std::string& action) {
    return action.compare(0, 5, "quit ") == 0 ? action.substr(5) : "";
}

std::string zg::leave_for(const std::string& action, const std::string& config,
                          const std::string& home) {
    if (action == "quit" || !quit_reason(action).empty()) return "quit";
    if (action == "reset") return home;
    if (action.compare(0, 6, "return") != 0) return "";
    if (config == home) return "quit";
    const size_t at = action.find_first_not_of(" \t", 6);
    return at == std::string::npos ? home : resolve_program_path(action.substr(at), config);
}

wchar_t zg::entry_key(const Grammar2D& g, const std::string& config, const std::string& from) {
    auto folder = [](const std::string& p) { return p.substr(0, p.find_last_of('/') + 1); };
    wchar_t near = 0;
    int nears = 0;
    for (const auto& [key, path] : g.program_paths) {
        const std::string to = resolve_program_path(path, config);
        if (to == from) return key;
        if (folder(to) == folder(from)) { near = key; ++nears; }
    }
    return nears == 1 ? near : 0;
}
