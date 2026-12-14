#pragma once

#include <string>
#include <vector>

namespace Book {

// Returns a UCI move string (e.g. "d2d4") or empty string if no book move.
std::string probe(const std::vector<std::string> &movesPlayed);

} // namespace Book
