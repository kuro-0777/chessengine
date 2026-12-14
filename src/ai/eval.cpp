#include "headers/eval.hpp"

#include <algorithm>
#include <cstdlib>

namespace {

// Material per piece type (P, N, B, R, Q, K), middlegame and endgame.
const int MG_VAL[6] = {100, 320, 330, 480, 950, 0};
const int EG_VAL[6] = {120, 290, 310, 520, 940, 0};
const int PHASE_WEIGHT[6] = {0, 1, 1, 2, 4, 0}; // sums to 24 with all pieces on, 0 in a pawn ending

// Middlegame piece-square tables from white's view, laid out as seen from white: first row is rank 8.
const int PST_PAWN[64] = {
    0,  0,  0,  0,  0,  0,  0,  0,
    50, 50, 50, 50, 50, 50, 50, 50,
    10, 10, 20, 30, 30, 20, 10, 10,
     5,  5, 10, 25, 25, 10,  5,  5,
     0,  0,  0, 20, 20,  0,  0,  0,
     5, -5,-10,  0,  0,-10, -5,  5,
     5, 10, 10,-20,-20, 10, 10,  5,
     0,  0,  0,  0,  0,  0,  0,  0
};
const int PST_KNIGHT[64] = {
   -50,-40,-30,-30,-30,-30,-40,-50,
   -40,-20,  0,  0,  0,  0,-20,-40,
   -30,  0, 10, 15, 15, 10,  0,-30,
   -30,  5, 15, 20, 20, 15,  5,-30,
   -30,  0, 15, 20, 20, 15,  0,-30,
   -30,  5, 10, 15, 15, 10,  5,-30,
   -40,-20,  0,  5,  5,  0,-20,-40,
   -50,-40,-30,-30,-30,-30,-40,-50
};
const int PST_BISHOP[64] = {
   -20,-10,-10,-10,-10,-10,-10,-20,
   -10,  0,  0,  0,  0,  0,  0,-10,
   -10,  0,  5, 10, 10,  5,  0,-10,
   -10,  5,  5, 10, 10,  5,  5,-10,
   -10,  0, 10, 10, 10, 10,  0,-10,
   -10, 10, 10, 10, 10, 10, 10,-10,
   -10,  5,  0,  0,  0,  0,  5,-10,
   -20,-10,-10,-10,-10,-10,-10,-20
};
const int PST_ROOK[64] = {
     0,  0,  0,  0,  0,  0,  0,  0,
     5, 10, 10, 10, 10, 10, 10,  5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
     0,  0,  0,  5,  5,  0,  0,  0
};
const int PST_QUEEN[64] = {
   -20,-10,-10, -5, -5,-10,-10,-20,
   -10,  0,  0,  0,  0,  0,  0,-10,
   -10,  0,  5,  5,  5,  5,  0,-10,
    -5,  0,  5,  5,  5,  5,  0, -5,
     0,  0,  5,  5,  5,  5,  0, -5,
   -10,  5,  5,  5,  5,  5,  0,-10,
   -10,  0,  5,  0,  0,  0,  0,-10,
   -20,-10,-10, -5, -5,-10,-10,-20
};
const int PST_KING_MG[64] = {
   -30,-40,-40,-50,-50,-40,-40,-30,
   -30,-40,-40,-50,-50,-40,-40,-30,
   -30,-40,-40,-50,-50,-40,-40,-30,
   -30,-40,-40,-50,-50,-40,-40,-30,
   -20,-30,-30,-40,-40,-30,-30,-20,
   -10,-20,-20,-20,-20,-20,-20,-10,
    20, 20,  0,  0,  0,  0, 20, 20,
    20, 30, 10,  0,  0, 10, 30, 20
};

const int *const PST_MG[6] = {PST_PAWN, PST_KNIGHT, PST_BISHOP, PST_ROOK, PST_QUEEN, PST_KING_MG};

// Endgame: pawns gain value as they advance; pieces and the king want the centre.
const int EG_PAWN_RANK[8] = {0, 0, 5, 10, 20, 35, 55, 0};    // by rank from the pawn's own side
const int EG_CENTER_WEIGHT[6] = {0, 6, 4, 0, 4, 10};          // per step away from the centre
const int PASSED_MG[8] = {0, 5, 10, 15, 25, 40, 60, 0};
const int PASSED_EG[8] = {0, 10, 15, 30, 50, 80, 120, 0};

// Mobility per safe square for N, B, R, Q, measured against a typical square count.
const int MOB_MG[4] = {4, 5, 2, 1};
const int MOB_EG[4] = {4, 5, 4, 2};
const int MOB_AVG[4] = {4, 6, 7, 13};

// 0 on the four centre squares, 6 in a corner.
int centerDistance(int sq) {
    const int f = fileOf(sq), r = rankOf(sq);
    return std::max(3 - f, f - 4) + std::max(3 - r, r - 4);
}

// King attack: weight per attacked square next to the enemy king, for N, B, R, Q.
const int ATTACK_WEIGHT[4] = {2, 2, 3, 5};

bool nextTo(int a, int b) { return std::abs(fileOf(a) - fileOf(b)) <= 1 && std::abs(rankOf(a) - rankOf(b)) <= 1; }

// Squares a piece reaches that hold no own piece and that no enemy pawn attacks.
// Also counts the reachable squares around the enemy king in kingZoneHits.
int mobility(const Position &pos, int from, const int *dirs, int dirCount, bool slide, Color c,
             const bool *enemyPawnAttacks, int enemyKing, int &kingZoneHits) {
    int count = 0;
    for (int i = 0; i < dirCount; ++i) {
        for (int to = from + dirs[i]; onboard(to); to += dirs[i]) {
            const Piece target = pos.board[to];
            if (target != EMPTY && pieceColor(target) == c) break;
            count += !enemyPawnAttacks[to];
            kingZoneHits += enemyKing != NO_SQ && nextTo(to, enemyKing);
            if (target != EMPTY || !slide) break;
        }
    }
    return count;
}

} // namespace

namespace Eval {

int evaluate(const Position &pos) {
    int mg[2] = {0, 0}, eg[2] = {0, 0}, phase = 0;
    int pawns[2] = {0, 0}, bishops[2] = {0, 0}, nonPawn[2] = {0, 0};
    int kingAttackers[2] = {0, 0}, kingAttackWeight[2] = {0, 0};
    int pawnsOnFile[2][8] = {};
    int rearmost[2][8]; // rank of each side's least advanced pawn per file
    bool pawnAttacks[2][128] = {};
    std::fill(rearmost[WHITE], rearmost[WHITE] + 8, 8);
    std::fill(rearmost[BLACK], rearmost[BLACK] + 8, -1);

    for (int sq = 0; sq < 128; ++sq) {
        if (!onboard(sq) || pieceType(pos.board[sq]) != W_PAWN) continue;
        const Color c = pieceColor(pos.board[sq]);
        const int f = fileOf(sq), r = rankOf(sq);
        pawns[c]++;
        pawnsOnFile[c][f]++;
        rearmost[c][f] = c == WHITE ? std::min(rearmost[c][f], r) : std::max(rearmost[c][f], r);
        const int ahead = sq + (c == WHITE ? 16 : -16);
        for (int t : {ahead - 1, ahead + 1})
            if (onboard(t)) pawnAttacks[c][t] = true;
    }

    for (int sq = 0; sq < 128; ++sq) {
        if (!onboard(sq) || pos.board[sq] == EMPTY) continue;
        const Piece p = pos.board[sq];
        const int type = pieceType(p);
        const Color c = pieceColor(p), them = opposite(c);
        const int f = fileOf(sq), r = rankOf(sq);
        const int relRank = c == WHITE ? r : 7 - r;
        const int idx = r * 8 + f;

        mg[c] += MG_VAL[type] + PST_MG[type][c == WHITE ? idx ^ 56 : idx];
        eg[c] += EG_VAL[type] - EG_CENTER_WEIGHT[type] * centerDistance(sq);
        phase += PHASE_WEIGHT[type];
        if (type != W_PAWN && type != W_KING) nonPawn[c] += MG_VAL[type];

        switch (type) {
            case W_PAWN: {
                eg[c] += EG_PAWN_RANK[relRank];
                bool passed = true, isolated = true;
                for (int af = std::max(f - 1, 0); af <= std::min(f + 1, 7); ++af) {
                    // an enemy pawn on this or a neighbouring file stands in front of ours
                    if (c == WHITE ? rearmost[BLACK][af] > r : rearmost[WHITE][af] < r) passed = false;
                    if (af != f && pawnsOnFile[c][af]) isolated = false;
                }
                if (passed) { mg[c] += PASSED_MG[relRank]; eg[c] += PASSED_EG[relRank]; }
                if (isolated) { mg[c] -= 10; eg[c] -= 15; }
                break;
            }
            case W_KNIGHT:
            case W_BISHOP:
            case W_ROOK:
            case W_QUEEN: {
                const bool *threats = pawnAttacks[them];
                const int ek = pos.kingSq[them];
                int zoneHits = 0;
                const int m = type == W_KNIGHT ? mobility(pos, sq, KNIGHT_DIRS, 8, false, c, threats, ek, zoneHits)
                            : type == W_BISHOP ? mobility(pos, sq, BISHOP_DIRS, 4, true, c, threats, ek, zoneHits)
                            : type == W_ROOK   ? mobility(pos, sq, ROOK_DIRS, 4, true, c, threats, ek, zoneHits)
                                               : mobility(pos, sq, KING_DIRS, 8, true, c, threats, ek, zoneHits);
                if (zoneHits) {
                    kingAttackers[c]++;
                    kingAttackWeight[c] += ATTACK_WEIGHT[type - 1] * zoneHits;
                }
                mg[c] += MOB_MG[type - 1] * (m - MOB_AVG[type - 1]);
                eg[c] += MOB_EG[type - 1] * (m - MOB_AVG[type - 1]);
                if (type == W_BISHOP) bishops[c]++;
                if (type == W_ROOK && !pawnsOnFile[c][f]) {
                    const bool open = !pawnsOnFile[them][f];
                    mg[c] += open ? 25 : 12;
                    eg[c] += open ? 10 : 5;
                }
                break;
            }
            case W_KING: {
                if (relRank > 1) { mg[c] -= 20; break; } // king left its shelter
                const int fwd = c == WHITE ? 16 : -16;
                const Piece ownPawn = makePiece(c, W_PAWN);
                for (int af = std::max(f - 1, 0); af <= std::min(f + 1, 7); ++af) {
                    const int s1 = sqIndex(af, r) + fwd;
                    if (pos.board[s1] == ownPawn) mg[c] += 12;
                    else if (onboard(s1 + fwd) && pos.board[s1 + fwd] == ownPawn) mg[c] += 6;
                    if (!pawnsOnFile[c][af]) mg[c] -= 15; // open file next to the king
                }
                break;
            }
        }
    }

    for (Color c : {WHITE, BLACK}) {
        if (bishops[c] >= 2) { mg[c] += 30; eg[c] += 50; }
        // One piece near the king is rarely dangerous; several together grow quadratically.
        if (kingAttackers[c] >= 2) mg[c] += std::min(kingAttackWeight[c] * kingAttackWeight[c] / 4, 400);
        for (int f = 0; f < 8; ++f)
            if (pawnsOnFile[c][f] > 1) { mg[c] -= 10 * (pawnsOnFile[c][f] - 1); eg[c] -= 20 * (pawnsOnFile[c][f] - 1); }
    }

    phase = std::min(phase, 24);
    int score = ((mg[WHITE] - mg[BLACK]) * phase + (eg[WHITE] - eg[BLACK]) * (24 - phase)) / 24;

    const Color strong = score > 0 ? WHITE : BLACK, weak = opposite(strong);
    // Without pawns, a minor piece more is usually not enough to win.
    if (pawns[strong] == 0 && nonPawn[strong] - nonPawn[weak] <= MG_VAL[W_BISHOP]) score /= 4;
    // Against a bare king: push it to the edge and bring our king closer, so the mate is found.
    if (pawns[weak] == 0 && nonPawn[weak] == 0 && nonPawn[strong] >= MG_VAL[W_ROOK]
        && pos.kingSq[WHITE] != NO_SQ && pos.kingSq[BLACK] != NO_SQ) {
        const int ks = pos.kingSq[strong], kw = pos.kingSq[weak];
        const int kingDist = std::abs(fileOf(ks) - fileOf(kw)) + std::abs(rankOf(ks) - rankOf(kw));
        const int mopUp = 10 * centerDistance(kw) + 4 * (14 - kingDist);
        score += strong == WHITE ? mopUp : -mopUp;
    }

    const int tempo = 10;
    return (pos.side == WHITE ? score : -score) + tempo;
}

} // namespace Eval
