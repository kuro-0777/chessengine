#include "headers/search.hpp"
#include "headers/eval.hpp"
#include "../fundamentals/headers/board.hpp"
#include "../fundamentals/headers/movegeneration.hpp"
#include "../fundamentals/headers/move.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <mutex>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

// ---------------------------------------------------------------- transposition table

enum Bound : std::uint8_t { BOUND_NONE, BOUND_UPPER, BOUND_LOWER, BOUND_EXACT };

struct TTEntry {
    U64 key = 0;
    Move move;
    std::int16_t score = 0;
    std::int8_t depth = 0;
    std::uint8_t bound = BOUND_NONE;
};

std::vector<TTEntry> tt;
std::size_t ttMask = 0;

// Mate scores are stored relative to the node, not the root, so they stay right at any ply.
int toTT(int score, int ply) { return score > MATE_BOUND ? score + ply : score < -MATE_BOUND ? score - ply : score; }
int fromTT(int score, int ply) { return score > MATE_BOUND ? score - ply : score < -MATE_BOUND ? score + ply : score; }

bool ttCutoff(const TTEntry &e, int score, int alpha, int beta) {
    return e.bound == BOUND_EXACT || (e.bound == BOUND_LOWER && score >= beta) || (e.bound == BOUND_UPPER && score <= alpha);
}

void ttStore(U64 key, int depth, int score, int bound, Move move, int ply) {
    TTEntry &e = tt[key & ttMask];
    if (e.key == key && depth < e.depth - 2 && bound != BOUND_EXACT) return; // keep the deeper result
    if (isNullMove(move) && e.key == key) move = e.move;
    e.key = key;
    e.move = move;
    e.score = static_cast<std::int16_t>(toTT(score, ply));
    e.depth = static_cast<std::int8_t>(depth);
    e.bound = static_cast<std::uint8_t>(bound);
}

// ---------------------------------------------------------------- search state

constexpr int SEE_VAL[6] = {100, 320, 330, 500, 950, 20000};

// Move-ordering bands; quiet moves sit in between, ordered by history (|history| <= 16384).
constexpr int TT_MOVE = 4000000;
constexpr int GOOD_CAPTURE = 2000000;
constexpr int KILLER_1 = 1000000;
constexpr int KILLER_2 = 900000;
constexpr int BAD_CAPTURE = -2000000;
constexpr int UNDER_PROMOTION = -3000000;

struct Searcher {
    Position *pos = nullptr;
    const std::atomic<bool> *stopFlag = nullptr;
    Clock::time_point start;
    int softMs = -1; // don't start a new iteration after half of this (-1 = no limit)
    int hardMs = -1; // abort the search here (-1 = no limit)
    U64 nodes = 0;
    int selDepth = 0;
    bool stopped = false;
    Move rootBest;
    Move killers[MAX_PLY + 1][2];
    int history[2][128][128];
    Move pv[MAX_PLY + 1][MAX_PLY + 1];
    int pvLen[MAX_PLY + 1];
};

Searcher S; // one search at a time

// Late-move reduction in plies, by depth and move number.
struct LmrTable {
    int r[64][64] = {};
    LmrTable() {
        for (int d = 1; d < 64; ++d)
            for (int m = 1; m < 64; ++m) r[d][m] = static_cast<int>(0.75 + std::log(d) * std::log(m) / 2.25);
    }
};
const LmrTable LMR;

std::mutex outputMutex;

int elapsedMs() {
    return static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - S.start).count());
}

void checkTime() {
    if (S.stopFlag->load(std::memory_order_relaxed) || (S.hardMs >= 0 && elapsedMs() >= S.hardMs)) S.stopped = true;
}

void setTimeLimits(const SearchLimits &limits, Color side) {
    S.softMs = S.hardMs = -1;
    if (limits.infinite) return;
    const int overhead = 30; // GUI and OS lag
    if (limits.moveTimeMs >= 0) {
        S.hardMs = std::max(limits.moveTimeMs - overhead, 1); // use all of it
        return;
    }
    const int time = side == WHITE ? limits.whiteTimeMs : limits.blackTimeMs;
    if (time < 0) return;
    const int inc = side == WHITE ? limits.whiteIncrementMs : limits.blackIncrementMs;
    const int usable = std::max(time - overhead, 1);
    const int movesToGo = limits.movesToGo > 0 ? limits.movesToGo : 30;
    S.hardMs = std::max(std::min((usable / movesToGo + inc * 3 / 4) * 3, usable / 2), 1);
    S.softMs = std::min(usable / movesToGo + inc * 3 / 4, S.hardMs);
}

bool hasNonPawnMaterial(const Position &pos, Color c) {
    for (int sq = 0; sq < 128; ++sq) {
        const int type = pieceType(pos.board[sq]);
        if (onboard(sq) && type > W_PAWN && type < W_KING && pieceColor(pos.board[sq]) == c) return true;
    }
    return false;
}

// ---------------------------------------------------------------- static exchange evaluation

// Square of the cheapest `side` piece attacking sq on board b, or NO_SQ.
int leastValuableAttacker(const Piece *b, int sq, Color side) {
    const int behind = side == WHITE ? -16 : 16;
    for (int t : {sq + behind - 1, sq + behind + 1})
        if (onboard(t) && b[t] == makePiece(side, W_PAWN)) return t;
    for (int d : KNIGHT_DIRS)
        if (onboard(sq + d) && b[sq + d] == makePiece(side, W_KNIGHT)) return sq + d;
    int best = NO_SQ, bestType = W_KING;
    for (int i = 0; i < 8; ++i) { // KING_DIRS: four straight rays, then four diagonals
        const int d = KING_DIRS[i];
        int t = sq + d;
        while (onboard(t) && b[t] == EMPTY) t += d;
        if (!onboard(t) || pieceColor(b[t]) != side) continue;
        const int type = pieceType(b[t]);
        const bool slides = type == W_QUEEN || type == (i < 4 ? W_ROOK : W_BISHOP);
        if (slides && type < bestType) { best = t; bestType = type; }
    }
    if (best != NO_SQ) return best;
    for (int d : KING_DIRS)
        if (onboard(sq + d) && b[sq + d] == makePiece(side, W_KING)) return sq + d;
    return NO_SQ;
}

// Material balance of the capture sequence on m.to, both sides always taking with their cheapest piece.
int see(const Position &pos, const Move &m) {
    Piece b[128];
    std::copy(std::begin(pos.board), std::end(pos.board), b);
    int gain[32];
    int d = 0;
    gain[0] = m.flag == MF_EP ? SEE_VAL[W_PAWN] : b[m.to] == EMPTY ? 0 : SEE_VAL[pieceType(b[m.to])];
    Piece attacker = b[m.from];
    b[m.from] = EMPTY;
    if (m.flag == MF_EP) b[pos.side == WHITE ? m.to - 16 : m.to + 16] = EMPTY;
    Color side = opposite(pos.side);
    for (;;) {
        d++;
        gain[d] = SEE_VAL[pieceType(attacker)] - gain[d - 1]; // if the piece now on m.to gets taken
        if (std::max(-gain[d - 1], gain[d]) < 0 || d == 31) break;
        const int from = leastValuableAttacker(b, m.to, side);
        if (from == NO_SQ) break;
        attacker = b[from];
        b[from] = EMPTY; // uncovers any slider behind it
        side = opposite(side);
    }
    while (--d) gain[d - 1] = -std::max(-gain[d - 1], gain[d]);
    return gain[0];
}

// ---------------------------------------------------------------- move ordering

struct MovePicker {
    MoveList list;
    int scores[256];
    int next = 0;

    // Hands out the best remaining move: sorting fully is wasted work when an early move cuts off.
    bool pick(Move &m, int &score) {
        if (next >= list.count) return false;
        int best = next;
        for (int i = next + 1; i < list.count; ++i)
            if (scores[i] > scores[best]) best = i;
        std::swap(list.moves[next], list.moves[best]);
        std::swap(scores[next], scores[best]);
        m = list.moves[next];
        score = scores[next++];
        return true;
    }
};

void scoreMoves(MovePicker &mp, const Position &pos, const Move &ttMove, int ply) {
    for (int i = 0; i < mp.list.count; ++i) {
        const Move &m = mp.list.moves[i];
        int &sc = mp.scores[i];
        if (sameMove(m, ttMove)) {
            sc = TT_MOVE;
        } else if (isPromoFlag(m.flag) && (m.flag & 3) != 3) {
            sc = UNDER_PROMOTION;
        } else if (isCaptureFlag(m.flag)) {
            const int victim = m.flag == MF_EP ? SEE_VAL[W_PAWN] : SEE_VAL[pieceType(pos.board[m.to])];
            const int mvvLva = victim * 10 - SEE_VAL[pieceType(pos.board[m.from])] / 100;
            sc = (see(pos, m) >= 0 ? GOOD_CAPTURE : BAD_CAPTURE) + mvvLva;
        } else if (isPromoFlag(m.flag)) {
            sc = GOOD_CAPTURE; // quiet queen promotion
        } else if (sameMove(m, S.killers[ply][0])) {
            sc = KILLER_1;
        } else if (sameMove(m, S.killers[ply][1])) {
            sc = KILLER_2;
        } else {
            sc = S.history[pos.side][m.from][m.to];
        }
    }
}

// Pulls the value toward +-16384 by bonus; repeated bonuses saturate instead of overflowing.
void updateHistory(Color side, const Move &m, int bonus) {
    int &h = S.history[side][m.from][m.to];
    h += bonus - h * std::abs(bonus) / 16384;
}

// ---------------------------------------------------------------- search

// Searches captures (all evasions when in check) until the position is quiet.
int qsearch(int alpha, int beta, int ply) {
    S.pvLen[ply] = ply;
    if ((++S.nodes & 1023) == 0) checkTime();
    if (S.stopped) return 0;
    S.selDepth = std::max(S.selDepth, ply);
    Position &pos = *S.pos;
    if (ply >= MAX_PLY - 1) return Eval::evaluate(pos);

    const bool inCheck = Board::inCheck(pos, pos.side);
    int best = -INF_SCORE;
    if (!inCheck) {
        best = Eval::evaluate(pos); // "stand pat": we don't have to capture
        if (best >= beta) return best;
        alpha = std::max(alpha, best);
    }
    const int standPat = best;

    MovePicker mp;
    MoveGen::generatePseudoLegal(pos, mp.list, !inCheck);
    scoreMoves(mp, pos, Move(), ply);

    int legal = 0;
    Move m;
    int moveScore;
    while (mp.pick(m, moveScore)) {
        if (!inCheck) {
            if (moveScore < 0) break; // losing captures and under-promotions come last: skip them all
            const int victim = m.flag == MF_EP ? SEE_VAL[W_PAWN] : SEE_VAL[std::max(pieceType(pos.board[m.to]), 0)];
            if (!isPromoFlag(m.flag) && standPat + victim + 200 <= alpha) continue; // delta pruning
        }
        Undo u;
        Board::makeMove(pos, m, u);
        if (Board::inCheck(pos, opposite(pos.side))) {
            Board::undoMove(pos, m, u);
            continue;
        }
        legal++;
        const int score = -qsearch(-beta, -alpha, ply + 1);
        Board::undoMove(pos, m, u);
        if (S.stopped) return 0;
        if (score > best) {
            best = score;
            if (score > alpha) alpha = score;
            if (score >= beta) break;
        }
    }
    if (inCheck && legal == 0) return -MATE_SCORE + ply;
    return best;
}

int search(int alpha, int beta, int depth, int ply, bool allowNull) {
    S.pvLen[ply] = ply;
    Position &pos = *S.pos;
    const bool root = ply == 0;
    const bool pvNode = beta - alpha > 1;

    if (!root) {
        if (pos.halfmoveClock >= 100 || Board::isRepetition(pos, ply) || Board::insufficientMaterial(pos)) return 0;
        if (ply >= MAX_PLY - 1) return Eval::evaluate(pos);
        // Mate distance pruning: nothing here can beat a mate already found nearer the root.
        alpha = std::max(alpha, -MATE_SCORE + ply);
        beta = std::min(beta, MATE_SCORE - ply - 1);
        if (alpha >= beta) return alpha;
    }

    const bool inCheck = Board::inCheck(pos, pos.side);
    if (inCheck) depth++; // check extension
    if (depth <= 0) return qsearch(alpha, beta, ply);
    if ((++S.nodes & 1023) == 0) checkTime();
    if (S.stopped) return 0;

    const TTEntry e = tt[pos.hash & ttMask];
    const bool ttHit = e.key == pos.hash;
    const Move ttMove = ttHit ? e.move : Move();
    if (ttHit && !pvNode && e.depth >= depth && ttCutoff(e, fromTT(e.score, ply), alpha, beta))
        return fromTT(e.score, ply);

    const int staticEval = inCheck ? -INF_SCORE : Eval::evaluate(pos);
    if (!pvNode && !inCheck) {
        // Reverse futility: so far above beta that a margin per ply of depth can't bring it back.
        if (depth <= 6 && staticEval - 80 * depth >= beta && std::abs(beta) < MATE_BOUND) return staticEval;

        // Null move: if passing the turn still holds beta, a real move almost surely does.
        // Skipped without pieces, where zugzwang makes passing a bad guide.
        if (allowNull && depth >= 3 && staticEval >= beta && hasNonPawnMaterial(pos, pos.side)) {
            const int r = 3 + depth / 6;
            Undo u;
            Board::makeNullMove(pos, u);
            const int s = -search(-beta, -beta + 1, depth - 1 - r, ply + 1, false);
            Board::undoNullMove(pos, u);
            if (S.stopped) return 0;
            if (s >= beta) return s > MATE_BOUND ? beta : s;
        }

        // Razoring: far below alpha near the leaves; only a capture could save it.
        if (depth <= 2 && staticEval + 200 * depth <= alpha) {
            const int s = qsearch(alpha, beta, ply);
            if (s <= alpha) return s;
        }
    }

    MovePicker mp;
    MoveGen::generatePseudoLegal(pos, mp.list);
    scoreMoves(mp, pos, ttMove, ply);

    const int originalAlpha = alpha;
    int best = -INF_SCORE, legal = 0, quietCount = 0;
    Move bestMove, quiets[64];
    Move m;
    int moveScore;
    while (mp.pick(m, moveScore)) {
        const bool quiet = !isCaptureFlag(m.flag) && !isPromoFlag(m.flag);
        Undo u;
        Board::makeMove(pos, m, u);
        if (Board::inCheck(pos, opposite(pos.side))) { // illegal: own king left in check
            Board::undoMove(pos, m, u);
            continue;
        }
        legal++;
        const bool givesCheck = Board::inCheck(pos, pos.side);

        // Shallow pruning of late quiet moves; never the first move, checks or check evasions.
        if (!pvNode && !inCheck && !givesCheck && quiet && best > -MATE_BOUND && depth <= 3
            && (legal > 3 + 2 * depth * depth || staticEval + 100 + 120 * depth <= alpha)) {
            Board::undoMove(pos, m, u);
            continue;
        }

        int score;
        const int newDepth = depth - 1;
        if (legal == 1) {
            score = -search(-beta, -alpha, newDepth, ply + 1, true);
        } else {
            // Late move reductions: later quiet moves are searched shallower, and again at full
            // depth only if they beat alpha. Then PVS: a null window first, the full one if needed.
            int r = 0;
            if (depth >= 3 && quiet && !inCheck && !givesCheck) {
                r = LMR.r[std::min(depth, 63)][std::min(legal, 63)];
                if (pvNode) r--;
                if (moveScore >= KILLER_2) r--;
                else r -= moveScore / 8192; // history
                r = std::max(0, std::min(r, newDepth - 1));
            }
            score = -search(-alpha - 1, -alpha, newDepth - r, ply + 1, true);
            if (score > alpha && r > 0) score = -search(-alpha - 1, -alpha, newDepth, ply + 1, true);
            if (score > alpha && score < beta) score = -search(-beta, -alpha, newDepth, ply + 1, true);
        }
        Board::undoMove(pos, m, u);
        if (S.stopped) return 0;

        if (score > best) {
            best = score;
            bestMove = m;
            if (score > alpha) {
                alpha = score;
                S.pv[ply][ply] = m;
                for (int i = ply + 1; i < S.pvLen[ply + 1]; ++i) S.pv[ply][i] = S.pv[ply + 1][i];
                S.pvLen[ply] = std::max(S.pvLen[ply + 1], ply + 1);
                if (root) S.rootBest = m;
                if (score >= beta) {
                    if (quiet) {
                        if (!sameMove(S.killers[ply][0], m)) {
                            S.killers[ply][1] = S.killers[ply][0];
                            S.killers[ply][0] = m;
                        }
                        const int bonus = std::min(depth * depth, 1200);
                        updateHistory(pos.side, m, bonus);
                        for (int i = 0; i < quietCount; ++i) updateHistory(pos.side, quiets[i], -bonus);
                    }
                    break;
                }
            }
        }
        if (quiet && quietCount < 64) quiets[quietCount++] = m;
    }

    if (legal == 0) return inCheck ? -MATE_SCORE + ply : 0;

    const int bound = best >= beta ? BOUND_LOWER : best > originalAlpha ? BOUND_EXACT : BOUND_UPPER;
    ttStore(pos.hash, depth, best, bound, bestMove, ply);
    return best;
}

void printInfo(const SearchResult &r) {
    const int ms = elapsedMs();
    std::string line = "info depth " + std::to_string(r.depth) + " seldepth " + std::to_string(S.selDepth) + " score ";
    if (r.score > MATE_BOUND) line += "mate " + std::to_string((MATE_SCORE - r.score + 1) / 2);
    else if (r.score < -MATE_BOUND) line += "mate " + std::to_string(-(MATE_SCORE + r.score + 1) / 2);
    else line += "cp " + std::to_string(r.score);
    line += " nodes " + std::to_string(r.nodes) + " nps " + std::to_string(r.nodes * 1000 / std::max(ms, 1))
          + " time " + std::to_string(ms) + " pv";
    for (int i = 0; i < S.pvLen[0]; ++i) line += " " + MoveUtil::toUCI(S.pv[0][i]);
    Search::send(line);
}

} // namespace

namespace Search {

void send(const std::string &line) {
    std::lock_guard<std::mutex> lock(outputMutex);
    std::cout << line << std::endl;
}

void setHashSize(int megabytes) {
    const std::size_t bytes = static_cast<std::size_t>(std::max(megabytes, 1)) << 20;
    std::size_t entries = 1;
    while (entries * 2 * sizeof(TTEntry) <= bytes) entries *= 2;
    std::vector<TTEntry>(entries).swap(tt); // swap releases the old table's memory
    ttMask = entries - 1;
}

void clear() {
    std::fill(tt.begin(), tt.end(), TTEntry{});
    std::memset(S.history, 0, sizeof(S.history));
    for (auto &k : S.killers) k[0] = k[1] = Move();
}

SearchResult think(Position &pos, const SearchLimits &limits, const std::atomic<bool> &stop) {
    if (tt.empty()) setHashSize(64);
    S.pos = &pos;
    S.stopFlag = &stop;
    S.start = Clock::now();
    S.nodes = 0;
    S.stopped = false;
    setTimeLimits(limits, pos.side);
    for (auto &k : S.killers) k[0] = k[1] = Move();
    for (auto &bySide : S.history) // old history still helps ordering, at half weight
        for (auto &byFrom : bySide)
            for (int &h : byFrom) h /= 2;

    SearchResult result;
    MoveList legal;
    MoveGen::generateLegal(pos, legal);
    if (legal.empty()) {
        result.score = Board::inCheck(pos, pos.side) ? -MATE_SCORE : 0;
        return result;
    }
    result.bestMove = S.rootBest = legal.moves[0];
    if (legal.count == 1 && S.hardMs >= 0) return result; // forced move: don't spend clock time

    const int maxDepth = std::clamp(limits.depth, 1, MAX_PLY - 2); // "go depth 0" still answers
    int score = 0;
    for (int depth = 1; depth <= maxDepth; ++depth) {
        S.selDepth = 0;
        // Aspiration window: expect a score near the last one; widen and retry when it falls outside.
        int window = 40;
        int alpha = depth >= 5 ? std::max(score - window, -INF_SCORE) : -INF_SCORE;
        int beta = depth >= 5 ? std::min(score + window, INF_SCORE) : INF_SCORE;
        for (;;) {
            const int s = search(alpha, beta, depth, 0, false);
            if (S.stopped) break;
            if (s <= alpha) alpha = std::max(s - window, -INF_SCORE);
            else if (s >= beta) beta = std::min(s + window, INF_SCORE);
            else { score = s; break; }
            window *= 2;
        }
        result.bestMove = S.rootBest; // a move that beat the previous best counts even mid-iteration
        if (S.stopped) break;

        result.score = score;
        result.depth = depth;
        result.nodes = S.nodes;
        printInfo(result);

        if (!limits.infinite && score > MATE_BOUND) break; // found a mate
        if (S.softMs >= 0 && elapsedMs() >= S.softMs / 2) break; // the next depth would not finish in time
    }
    return result;
}

} // namespace Search
