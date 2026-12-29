#pragma once

#include "grammar.h"
#include <string>
#include <vector>

// A derivation on file. The state of a program is what is on the screen, so the
// file is a coloured picture of it, good for `cat`, under one line that says of
// which program. What a sprite covers is struck over, as on a typewriter: the
// covered character, back one cell, the sprite.
namespace zg {
    struct Picture {
        int rows = 0, cols = 0;
        int score = 0, moves = 0;
        uint64_t steps = 0;
        bool paused = false;
        std::string program;
        struct Cell { Derivation::G top, under; };
        std::vector<Cell> cells;        // rows x cols, row 0 unused

        // False if there is no such file or it is no such picture.
        bool read(const std::string& path);
        // By way of a temporary file: an old picture is lost only to a whole new one.
        bool write(const std::string& path) const;
        void take(const Derivation& w);
        void put(Derivation& w) const;
    };

    // The picture named by --from, or else by --save if that one exists.
    // False, with a message, if there is a file but not a picture in it.
    bool load_picture(const std::string& from, const std::string& save,
                      Picture& picture, bool& found);
}
