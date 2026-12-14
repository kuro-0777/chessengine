#include "headers/book.hpp"

#include <sstream>

namespace {

// Space-separated UCI moves from the start position.
const char *const LINES[] = {
    "d2d4 d7d5 c1f4 g8f6 e2e3 e7e6 g1f3 c7c5 c2c3 b8c6 b1d2 f8d6 f4d6 d8d6", // London
    "d2d4 g8f6 c1f4 d7d5 e2e3 e7e6 g1f3 c7c5 c2c3 b8c6 b1d2 f8d6 f4d6 d8d6", // London ...Nf6
    "d2d4 e7e6 c1f4 d7d5 e2e3 g8f6 g1f3 c7c5 c2c3 b8c6 b1d2 f8d6 f4d6 d8d6", // London ...e6
    "d2d4 d7d5 g1f3 g8f6 c2c4 e7e6 b1c3 c7c6 e2e3 b8d7 f1d3 f8d6",           // Queen's pawn
    "e2e4 e7e5 g1f3 b8c6 f1c4 f8c5 c2c3 g8f6 d2d3 d7d6 e1g1 e8g8",           // Italian
    "e2e4 e7e5 g1f3 b8c6 d2d4 e5d4 f3d4 g8f6 d4c6 b7c6 e4e5 d8e7 d1e2 f6d5", // Scotch
    "e2e4 c7c6 d2d4 d7d5 b1c3 d5e4 c3e4 b8d7 g1f3 g8f6 e4f6 d7f6",           // Caro-Kann
    "e2e4 c7c5 g1f3 d7d6 d2d4 c5d4 f3d4 g8f6 b1c3 a7a6",                     // Sicilian
    "e2e4 e7e6 d2d4 d7d5 b1c3 g8f6 e4e5 f6d7 f2f4 c7c5 g1f3 b8c6",           // French
    "c2c4 e7e5 b1c3 g8f6 g1f3 b8c6 g2g3 d7d5 c4d5 f6d5 f1g2 d5b6",           // English
};

} // namespace

namespace Book {

std::string probe(const std::vector<std::string> &movesPlayed) {
    for (const char *line : LINES) { // first matching line wins
        std::istringstream ss(line);
        std::string mv;
        for (std::size_t i = 0; ss >> mv; ++i) {
            if (i == movesPlayed.size()) return mv;
            if (mv != movesPlayed[i]) break;
        }
    }
    return "";
}

} // namespace Book
