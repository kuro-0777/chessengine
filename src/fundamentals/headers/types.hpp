#pragma once

#include <cstdint>
#include <vector>

using U64 = std::uint64_t;

// 0x88 layout: square = rank * 16 + file, a1 = 0.
enum Square : int {
    A1=0x00, B1, C1, D1, E1, F1, G1, H1,
    A2=0x10, B2, C2, D2, E2, F2, G2, H2,
    A3=0x20, B3, C3, D3, E3, F3, G3, H3,
    A4=0x30, B4, C4, D4, E4, F4, G4, H4,
    A5=0x40, B5, C5, D5, E5, F5, G5, H5,
    A6=0x50, B6, C6, D6, E6, F6, G6, H6,
    A7=0x60, B7, C7, D7, E7, F7, G7, H7,
    A8=0x70, B8, C8, D8, E8, F8, G8, H8,
    NO_SQ = -1
};

enum Piece : int {
    W_PAWN, W_KNIGHT, W_BISHOP, W_ROOK, W_QUEEN, W_KING,
    B_PAWN, B_KNIGHT, B_BISHOP, B_ROOK, B_QUEEN, B_KING,
    EMPTY
};

enum Color : int { WHITE, BLACK, COLOR_NB };

// Promotion flags: bits 0-1 = piece (N,B,R,Q), bit 2 = capture.
enum MoveFlag : std::uint8_t {
    MF_QUIET = 0,
    MF_DOUBLE_PAWN = 1,
    MF_CASTLE_K = 2,
    MF_CASTLE_Q = 3,
    MF_CAPTURE = 4,
    MF_EP = 5,
    MF_PROMO_N = 8,
    MF_PROMO_B = 9,
    MF_PROMO_R = 10,
    MF_PROMO_Q = 11,
    MF_PROMO_N_CAPTURE = 12,
    MF_PROMO_B_CAPTURE = 13,
    MF_PROMO_R_CAPTURE = 14,
    MF_PROMO_Q_CAPTURE = 15
};

enum Castling : std::uint8_t { WK = 1, WQ = 2, BK = 4, BQ = 8 };

constexpr char PIECE_CHARS[] = "PNBRQKpnbrqk";

constexpr int KNIGHT_DIRS[8] = {33, 31, 18, 14, -14, -18, -31, -33};
constexpr int KING_DIRS[8] = {1, -1, 16, -16, 17, 15, -15, -17};
constexpr int BISHOP_DIRS[4] = {17, 15, -15, -17};
constexpr int ROOK_DIRS[4] = {1, -1, 16, -16};

struct Move {
    std::uint8_t from = 0;
    std::uint8_t to = 0;
    std::uint8_t flag = MF_QUIET;

    Move() = default;
    Move(int f, int t, int fl)
        : from(static_cast<std::uint8_t>(f)),
          to(static_cast<std::uint8_t>(t)),
          flag(static_cast<std::uint8_t>(fl)) {}
};

inline bool sameMove(const Move &a, const Move &b) {
    return a.from == b.from && a.to == b.to && a.flag == b.flag;
}

inline bool isNullMove(const Move &m) { return m.from == m.to; } // default Move() is a1a1

// Fixed-size list: no heap allocation per search node. 256 covers any reachable position
// (the most legal moves known is 218).
struct MoveList {
    Move moves[256];
    int count = 0;

    void add(int from, int to, int flag) { moves[count++] = Move(from, to, flag); }
    bool empty() const { return count == 0; }
    Move *begin() { return moves; }
    Move *end() { return moves + count; }
    const Move *begin() const { return moves; }
    const Move *end() const { return moves + count; }
};

struct Undo {
    Piece captured = EMPTY;
    std::uint8_t castling = 0;
    int enPassant = NO_SQ;
    int halfmove = 0;
    U64 hash = 0;
};

struct Position {
    Piece board[128];
    Color side = WHITE;
    std::uint8_t castling = 0;
    int enPassant = NO_SQ;
    int halfmoveClock = 0;
    int fullmoveNumber = 1;
    U64 hash = 0;
    int kingSq[2] = {NO_SQ, NO_SQ};
    std::vector<U64> history; // hash of every position so far, current one last
};

struct SearchLimits {
    int depth = 64;
    int moveTimeMs = -1;
    int whiteTimeMs = -1;
    int blackTimeMs = -1;
    int whiteIncrementMs = 0;
    int blackIncrementMs = 0;
    int movesToGo = 30;
    bool infinite = false;
};

struct SearchResult {
    Move bestMove;
    int score = 0;
    int depth = 0;
    U64 nodes = 0;
};

constexpr int MAX_PLY = 128;
constexpr int INF_SCORE = 32000;
constexpr int MATE_SCORE = 31000;
constexpr int MATE_BOUND = MATE_SCORE - MAX_PLY; // scores beyond this are forced mates

inline bool onboard(int sq) { return (sq & 0x88) == 0; }
inline int sqIndex(int file, int rank) { return rank * 16 + file; }
inline int fileOf(int sq) { return sq & 7; }
inline int rankOf(int sq) { return sq >> 4; }

inline Color pieceColor(Piece p) {
    return p == EMPTY ? COLOR_NB : p < B_PAWN ? WHITE : BLACK;
}

inline Piece makePiece(Color c, int type) {
    return static_cast<Piece>(c == WHITE ? type : type + 6);
}

inline int pieceType(Piece p) { return p == EMPTY ? -1 : p % 6; }

inline Color opposite(Color c) { return c == WHITE ? BLACK : WHITE; }

inline bool isCaptureFlag(int f) {
    return f == MF_CAPTURE || f == MF_EP || f >= MF_PROMO_N_CAPTURE;
}

inline bool isPromoFlag(int f) { return f >= MF_PROMO_N; }

inline Piece promoPiece(Color c, int f) { return makePiece(c, W_KNIGHT + (f & 3)); }
