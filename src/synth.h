#pragma once
#include <string>

// Sounds told in words, for `#sound`: see GRAMMAR.md, "Sounds".
namespace zg {
    // Does it begin as a sound, and not as a path?
    bool is_tone(const std::string& words);
    // As a WAV file in memory. Empty if the words make no sense.
    std::string tone_wav(const std::string& words);
}
