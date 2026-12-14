#include "headers/board.hpp"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <iterator>
#include <random>
#include <sstream>

namespace {

struct Zobrist {
    U64 piece[12][128] = {};
    U64 side;
    U64 castle[16];
    U64 ep[8];

    Zobrist() {
        std::mt19937_64 rng(0xC0FFEE1234ULL); // fixed seed: same keys every run
        for (auto &bySquare : piece)
            for (int sq = 0; sq < 128; ++sq)
                if (onboard(sq)) bySquare[sq] = rng();
        side = rng();
        for (U64 &k : castle) k = rng();
        for (U64 &k : ep) k = rng();
    }
};

const Zobrist Z;

bool pieceOn(const Position &pos, int sq, Piece p) { return onboard(sq) && pos.board[sq] == p; }

bool stepAttack(const Position &pos, int sq, const int (&dirs)[8], Piece p) {
    for (int d : dirs)
        if (pieceOn(pos, sq + d, p)) return true;
    return false;
}

// True if the first piece met along any ray is a or b.
bool rayAttack(const Position &pos, int sq, const int (&dirs)[4], Piece a, Piece b) {
    for (int d : dirs) {
        int t = sq + d;
        while (onboard(t) && pos.board[t] == EMPTY) t += d;
        if (pieceOn(pos, t, a) || pieceOn(pos, t, b)) return true;
    }
    return false;
}

// Castling rights lost when a piece moves from or to this square.
std::uint8_t castleMask(int sq) {
    switch (sq) {
        case A1: return WQ;  case E1: return WK | WQ;  case H1: return WK;
        case A8: return BQ;  case E8: return BK | BQ;  case H8: return BK;
        default: return 0;
    }
}

bool isCastle(const Move &m) { return m.flag == MF_CASTLE_K || m.flag == MF_CASTLE_Q; }
// The king lands on the g- or c-file; the rook jumps from its corner to the square the king crossed.
int rookFrom(const Move &m) { return m.flag == MF_CASTLE_K ? m.to + 1 : m.to - 2; }
int rookTo(const Move &m) { return m.flag == MF_CASTLE_K ? m.to - 1 : m.to + 1; }

// En passant captures the pawn beside the destination, not on it.
int captureSquare(const Move &m, Color us) {
    if (m.flag != MF_EP) return m.to;
    return us == WHITE ? m.to - 16 : m.to + 16;
}

U64 computeHash(const Position &pos) {
    U64 h = 0;
    for (int sq = 0; sq < 128; ++sq)
        if (onboard(sq) && pos.board[sq] != EMPTY) h ^= Z.piece[pos.board[sq]][sq];
    if (pos.side == BLACK) h ^= Z.side;
    h ^= Z.castle[pos.castling];
    if (pos.enPassant != NO_SQ) h ^= Z.ep[fileOf(pos.enPassant)];
    return h;
}

} // namespace

namespace Board {

bool setFromFEN(Position &pos, const std::string &fen) {
    std::istringstream ss(fen);
    std::string boardPart, sidePart, castlingPart, epPart;
    int half = 0, full = 1;
    if (!(ss >> boardPart >> sidePart >> castlingPart >> epPart)) return false;
    ss >> half >> full;

    pos = Position{};
    std::fill(std::begin(pos.board), std::end(pos.board), EMPTY);

    int rank = 7, file = 0;
    for (char c : boardPart) {
        if (c == '/') {
            if (--rank < 0) return false;
            file = 0;
        } else if (std::isdigit(static_cast<unsigned char>(c))) {
            file += c - '0';
        } else {
            const char *p = std::strchr(PIECE_CHARS, c);
            if (!p || file > 7) return false;
            pos.board[sqIndex(file++, rank)] = static_cast<Piece>(p - PIECE_CHARS);
        }
    }

    pos.side = sidePart == "w" ? WHITE : BLACK;

    for (char c : castlingPart) {
        if (c == 'K') pos.castling |= WK;
        else if (c == 'Q') pos.castling |= WQ;
        else if (c == 'k') pos.castling |= BK;
        else if (c == 'q') pos.castling |= BQ;
    }

    if (epPart.size() == 2) {
        int f = epPart[0] - 'a';
        int r = epPart[1] - '1';
        if (f >= 0 && f < 8 && r >= 0 && r < 8) pos.enPassant = sqIndex(f, r);
    }

    for (int sq = 0; sq < 128; ++sq)
        if (pieceType(pos.board[sq]) == W_KING) pos.kingSq[pieceColor(pos.board[sq])] = sq;

    pos.halfmoveClock = half;
    pos.fullmoveNumber = full > 0 ? full : 1;
    pos.hash = computeHash(pos);
    pos.history.reserve(1024);
    pos.history.push_back(pos.hash);
    return true;
}

void setStartPos(Position &pos) {
    setFromFEN(pos, "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
}

std::string toFEN(const Position &pos) {
    std::string fen;
    for (int rank = 7; rank >= 0; --rank) {
        int empty = 0;
        for (int file = 0; file < 8; ++file) {
            Piece p = pos.board[sqIndex(file, rank)];
            if (p == EMPTY) { empty++; continue; }
            if (empty) { fen += char('0' + empty); empty = 0; }
            fen += PIECE_CHARS[p];
        }
        if (empty) fen += char('0' + empty);
        if (rank > 0) fen += '/';
    }
    fen += pos.side == WHITE ? " w " : " b ";
    std::string cas;
    if (pos.castling & WK) cas += 'K';
    if (pos.castling & WQ) cas += 'Q';
    if (pos.castling & BK) cas += 'k';
    if (pos.castling & BQ) cas += 'q';
    fen += cas.empty() ? "-" : cas;
    fen += ' ';
    if (pos.enPassant == NO_SQ) fen += '-';
    else {
        fen += char('a' + fileOf(pos.enPassant));
        fen += char('1' + rankOf(pos.enPassant));
    }
    fen += ' ' + std::to_string(pos.halfmoveClock);
    fen += ' ' + std::to_string(pos.fullmoveNumber);
    return fen;
}

bool isSquareAttacked(const Position &pos, int sq, Color by) {
    const Piece pawn = makePiece(by, W_PAWN);
    const int behind = by == WHITE ? -16 : 16; // an attacking pawn stands one rank behind sq
    const Piece queen = makePiece(by, W_QUEEN);
    return pieceOn(pos, sq + behind - 1, pawn) || pieceOn(pos, sq + behind + 1, pawn)
        || stepAttack(pos, sq, KNIGHT_DIRS, makePiece(by, W_KNIGHT))
        || stepAttack(pos, sq, KING_DIRS, makePiece(by, W_KING))
        || rayAttack(pos, sq, BISHOP_DIRS, makePiece(by, W_BISHOP), queen)
        || rayAttack(pos, sq, ROOK_DIRS, makePiece(by, W_ROOK), queen);
}

bool inCheck(const Position &pos, Color side) {
    const int ks = pos.kingSq[side];
    return ks != NO_SQ && isSquareAttacked(pos, ks, opposite(side));
}

void makeMove(Position &pos, const Move &m, Undo &u) {
    const int from = m.from, to = m.to;
    const Color us = pos.side;
    const Piece moving = pos.board[from];
    const int capSq = captureSquare(m, us);

    u.captured = pos.board[capSq];
    u.castling = pos.castling;
    u.enPassant = pos.enPassant;
    u.halfmove = pos.halfmoveClock;
    u.hash = pos.hash;

    if (u.captured != EMPTY) {
        pos.board[capSq] = EMPTY;
        pos.hash ^= Z.piece[u.captured][capSq];
    }

    const Piece placed = isPromoFlag(m.flag) ? promoPiece(us, m.flag) : moving;
    pos.board[from] = EMPTY;
    pos.board[to] = placed;
    pos.hash ^= Z.piece[moving][from] ^ Z.piece[placed][to];
    if (pieceType(moving) == W_KING) pos.kingSq[us] = to;

    if (isCastle(m)) {
        const Piece rook = makePiece(us, W_ROOK);
        pos.board[rookFrom(m)] = EMPTY;
        pos.board[rookTo(m)] = rook;
        pos.hash ^= Z.piece[rook][rookFrom(m)] ^ Z.piece[rook][rookTo(m)];
    }

    pos.hash ^= Z.castle[pos.castling];
    pos.castling &= ~(castleMask(from) | castleMask(to));
    pos.hash ^= Z.castle[pos.castling];

    if (pos.enPassant != NO_SQ) pos.hash ^= Z.ep[fileOf(pos.enPassant)];
    pos.enPassant = NO_SQ;
    if (m.flag == MF_DOUBLE_PAWN) {
        pos.enPassant = (from + to) / 2;
        pos.hash ^= Z.ep[fileOf(pos.enPassant)];
    }

    const bool irreversible = pieceType(moving) == W_PAWN || u.captured != EMPTY;
    pos.halfmoveClock = irreversible ? 0 : pos.halfmoveClock + 1;
    if (us == BLACK) pos.fullmoveNumber++;
    pos.side = opposite(us);
    pos.hash ^= Z.side;
    pos.history.push_back(pos.hash);
}

void undoMove(Position &pos, const Move &m, const Undo &u) {
    const Color us = opposite(pos.side); // side that made the move
    pos.side = us;
    if (us == BLACK) pos.fullmoveNumber--;

    if (isCastle(m)) {
        pos.board[rookTo(m)] = EMPTY;
        pos.board[rookFrom(m)] = makePiece(us, W_ROOK);
    }
    pos.board[m.from] = isPromoFlag(m.flag) ? makePiece(us, W_PAWN) : pos.board[m.to];
    pos.board[m.to] = EMPTY;
    if (pieceType(pos.board[m.from]) == W_KING) pos.kingSq[us] = m.from;
    if (u.captured != EMPTY) pos.board[captureSquare(m, us)] = u.captured;

    pos.castling = u.castling;
    pos.enPassant = u.enPassant;
    pos.halfmoveClock = u.halfmove;
    pos.hash = u.hash;
    pos.history.pop_back();
}

void makeNullMove(Position &pos, Undo &u) {
    u.enPassant = pos.enPassant;
    u.halfmove = pos.halfmoveClock;
    u.hash = pos.hash;
    if (pos.enPassant != NO_SQ) pos.hash ^= Z.ep[fileOf(pos.enPassant)];
    pos.enPassant = NO_SQ;
    pos.side = opposite(pos.side);
    pos.hash ^= Z.side;
    pos.halfmoveClock = 0; // repetition checks must not look back across a null move
    pos.history.push_back(pos.hash);
}

void undoNullMove(Position &pos, const Undo &u) {
    pos.side = opposite(pos.side);
    pos.enPassant = u.enPassant;
    pos.halfmoveClock = u.halfmove;
    pos.hash = u.hash;
    pos.history.pop_back();
}

// Draw by repetition since the last irreversible move: a repeat of any position inside the
// search tree (the last `ply` plies) counts at once, older ones only on the third occurrence.
bool isRepetition(const Position &pos, int ply) {
    const int last = static_cast<int>(pos.history.size()) - 1;
    const int limit = std::max(0, last - pos.halfmoveClock);
    int count = 0;
    for (int i = last - 2; i >= limit; i -= 2) // same side to move as now
        if (pos.history[i] == pos.hash && (i > last - ply || ++count >= 2)) return true;
    return false;
}

bool insufficientMaterial(const Position &pos) {
    int minors[2] = {0, 0}, knights = 0, bishopShade[2] = {-1, -1};
    for (int sq = 0; sq < 128; ++sq) {
        if (!onboard(sq)) continue;
        const Piece p = pos.board[sq];
        const int type = pieceType(p);
        if (type == -1 || type == W_KING) continue;
        if (type != W_KNIGHT && type != W_BISHOP) return false;
        const Color c = pieceColor(p);
        minors[c]++;
        if (type == W_KNIGHT) knights++;
        else bishopShade[c] = (rankOf(sq) + fileOf(sq)) & 1;
    }
    if (minors[WHITE] + minors[BLACK] <= 1) return true; // K vs K, K+minor vs K
    // K+B vs K+B with both bishops on the same shade
    return minors[WHITE] == 1 && minors[BLACK] == 1 && knights == 0
        && bishopShade[WHITE] == bishopShade[BLACK];
}

} // namespace Board
