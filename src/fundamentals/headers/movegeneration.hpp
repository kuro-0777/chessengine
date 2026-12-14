#pragma once

#include "types.hpp"

namespace MoveGen {

// All moves by the side to move, including ones that leave its king in check.
// capturesOnly keeps captures and promotions (for quiescence search).
void generatePseudoLegal(const Position &pos, MoveList &moves, bool capturesOnly = false);

// Pseudo-legal moves that don't leave the mover's king in check. pos is used as scratch and restored.
void generateLegal(Position &pos, MoveList &moves);

} // namespace MoveGen
