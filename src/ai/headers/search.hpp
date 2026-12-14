#pragma once

#include <atomic>
#include <string>
#include "../../fundamentals/headers/types.hpp"

namespace Search {

// Iterative-deepening principal variation search. Prints UCI info lines and returns early once
// `stop` becomes true or time runs out. pos is restored before returning.
SearchResult think(Position &pos, const SearchLimits &limits, const std::atomic<bool> &stop);

void setHashSize(int megabytes); // reallocates and clears the transposition table
void clear();                    // forgets the previous game: hash table and move-ordering history

// Writes one line to stdout; safe to call from the UI and search threads at the same time.
void send(const std::string &line);

} // namespace Search
