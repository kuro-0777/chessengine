#pragma once

#include <string>
#include "types.hpp"

namespace Board {

void setStartPos(Position &pos);
bool setFromFEN(Position &pos, const std::string &fen);
std::string toFEN(const Position &pos);

void makeMove(Position &pos, const Move &m, Undo &u);
void undoMove(Position &pos, const Move &m, const Undo &u);

bool isSquareAttacked(const Position &pos, int sq, Color by);
bool inCheck(const Position &pos, Color side);

// Null move for null-move pruning: passes the turn.
void makeNullMove(Position &pos, Undo &u);
void undoNullMove(Position &pos, const Undo &u);

bool isRepetition(const Position &pos, int ply = 0);
bool insufficientMaterial(const Position &pos);

} // namespace Board
