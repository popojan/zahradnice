#pragma once

#include "grammar.h"
#include "display_headless.h"
#include <string>
#include <unordered_set>

namespace zg {

struct HeadlessOptions {
    std::string config_path;
    std::string input_arg;     // literal STR | @PATH | @-
    bool stream = false;       // read trigger bytes from stdin as they arrive (closed loop)
    std::string until_chars;   // triggers re-fed while they apply something: one byte = one phase
    uint64_t until_cap = 10000000;  // applications per --until byte before giving up
    std::string trace_path;    // "" = no trace
    std::string stats_path;    // "" = no stats
    std::string from_path;     // start from this picture, not from the seeds
    std::string save_path;     // go on from this picture if it is there, and leave a new one
    std::string dump_path;     // "" = no dump; "-" / "-.ansi" / "-.txt" / file
    int seed = 0;
    size_t reseed_after = 0;   // seed again after so many events, as a run resumed there would
    int rows = 24;
    int cols = 80;
    uint64_t max_steps = 0;
    bool scan = false;         // rescan the screen every step (the reference matcher)
    std::map<std::string, std::string> params;  // --param NAME=VALUE overrides
    std::unordered_set<std::pair<int,int>, hash_pair> watch_cells;
};

bool prepare_input_string(const std::string& arg, std::string& out);

void dump_screen_by_ext(const HeadlessDisplay& d, const std::string& path);

int run_headless_input(const HeadlessOptions& opts);

}
