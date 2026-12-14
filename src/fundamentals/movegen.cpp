#include "headers/movegeneration.hpp"
#include "headers/board.hpp"

namespace {

void addPawnMove(MoveList &moves, int from, int to, bool capture) {
    if (rankOf(to) == 0 || rankOf(to) == 7) {
        const int first = capture ? MF_PROMO_N_CAPTURE : MF_PROMO_N;
        for (int i = 0; i < 4; ++i) moves.add(from, to, first + i); // N, B, R, Q
    } else {
        moves.add(from, to, capture ? MF_CAPTURE : MF_QUIET);
    }
}

// Knights and kings take one step per direction; sliders continue until blocked.
template <std::size_t N>
void addPieceMoves(const Position &pos, int from, const int (&dirs)[N], bool slide, bool capturesOnly,
                   MoveList &moves) {
    const Color them = opposite(pos.side);
    for (int d : dirs) {
        for (int to = from + d; onboard(to); to += d) {
            const Piece target = pos.board[to];
            if (target != EMPTY) {
                if (pieceColor(target) == them) moves.add(from, to, MF_CAPTURE);
                break;
            }
            if (!capturesOnly) moves.add(from, to, MF_QUIET);
            if (!slide) break;
        }
    }
}

void addCastles(const Position &pos, int from, MoveList &moves) {
    const Color us = pos.side, them = opposite(us);
    const int base = us == WHITE ? 0 : 0x70; // shifts the rank-1 square names to rank 8 for black
    if (from != base + E1) return;
    auto empty = [&](int sq) { return pos.board[base + sq] == EMPTY; };
    auto safe = [&](int sq) { return !Board::isSquareAttacked(pos, base + sq, them); };
    const bool kingSide = pos.castling & (us == WHITE ? WK : BK);
    const bool queenSide = pos.castling & (us == WHITE ? WQ : BQ);
    if (kingSide && empty(F1) && empty(G1) && safe(E1) && safe(F1) && safe(G1))
        moves.add(from, base + G1, MF_CASTLE_K);
    if (queenSide && empty(D1) && empty(C1) && empty(B1) && safe(E1) && safe(D1) && safe(C1))
        moves.add(from, base + C1, MF_CASTLE_Q);
}

} // namespace

namespace MoveGen {

void generatePseudoLegal(const Position &pos, MoveList &moves, bool capturesOnly) {
    moves.count = 0;
    const Color us = pos.side;
    const int push = us == WHITE ? 16 : -16;
    const int startRank = us == WHITE ? 1 : 6;

    for (int from = 0; from < 128; ++from) {
        if (!onboard(from)) continue;
        const Piece p = pos.board[from];
        if (pieceColor(p) != us) continue;
        switch (pieceType(p)) {
            case W_PAWN: {
                const int one = from + push;
                const bool promotes = rankOf(one) == 0 || rankOf(one) == 7;
                if (onboard(one) && pos.board[one] == EMPTY && (!capturesOnly || promotes)) {
                    addPawnMove(moves, from, one, false);
                    if (!capturesOnly && rankOf(from) == startRank && pos.board[one + push] == EMPTY)
                        moves.add(from, one + push, MF_DOUBLE_PAWN);
                }
                for (int to : {one - 1, one + 1}) {
                    if (!onboard(to)) continue;
                    if (pieceColor(pos.board[to]) == opposite(us)) addPawnMove(moves, from, to, true);
                    else if (to == pos.enPassant) moves.add(from, to, MF_EP);
                }
                break;
            }
            case W_KNIGHT: addPieceMoves(pos, from, KNIGHT_DIRS, false, capturesOnly, moves); break;
            case W_BISHOP: addPieceMoves(pos, from, BISHOP_DIRS, true, capturesOnly, moves); break;
            case W_ROOK: addPieceMoves(pos, from, ROOK_DIRS, true, capturesOnly, moves); break;
            case W_QUEEN:
                addPieceMoves(pos, from, BISHOP_DIRS, true, capturesOnly, moves);
                addPieceMoves(pos, from, ROOK_DIRS, true, capturesOnly, moves);
                break;
            case W_KING:
                addPieceMoves(pos, from, KING_DIRS, false, capturesOnly, moves);
                if (!capturesOnly) addCastles(pos, from, moves);
                break;
        }
    }
}

void generateLegal(Position &pos, MoveList &moves) {
    MoveList pseudo;
    generatePseudoLegal(pos, pseudo);
    moves.count = 0;
    const Color us = pos.side;
    for (const Move &m : pseudo) {
        Undo u;
        Board::makeMove(pos, m, u);
        if (!Board::inCheck(pos, us)) moves.moves[moves.count++] = m;
        Board::undoMove(pos, m, u);
    }
}

} // namespace MoveGen
