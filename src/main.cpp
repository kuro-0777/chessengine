#include <atomic>
#include <chrono>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "fundamentals/headers/board.hpp"
#include "fundamentals/headers/move.hpp"
#include "fundamentals/headers/movegeneration.hpp"
#include "ai/headers/search.hpp"
#include "ai/headers/book.hpp"

using namespace std;

static vector<string> g_moveHistory; // UCI moves played since the start position, for the book
static bool g_fromStartpos = true;

// The search runs on its own thread so "stop" and "isready" are answered while it thinks.
static thread g_searchThread;
static atomic<bool> g_stop{false};
static bool g_infinite = false; // the running search only ends on "stop"

static void stopSearch() {
    g_stop = true;
    if (g_searchThread.joinable()) g_searchThread.join();
}

static U64 perft(Position &pos, int depth) {
    MoveList moves;
    MoveGen::generateLegal(pos, moves);
    if (depth <= 1) return moves.count;
    U64 nodes = 0;
    for (const Move &m : moves) {
        Undo u;
        Board::makeMove(pos, m, u);
        nodes += perft(pos, depth - 1);
        Board::undoMove(pos, m, u);
    }
    return nodes;
}

static bool findMove(Position &pos, const string &uci, Move &out) {
    MoveList legal;
    MoveGen::generateLegal(pos, legal);
    for (const Move &m : legal)
        if (MoveUtil::toUCI(m) == uci) { out = m; return true; }
    return false;
}

// position (startpos | fen <fen>) [moves <m1> <m2> ...]
static void handlePosition(Position &pos, istringstream &ss) {
    string token;
    ss >> token;
    g_moveHistory.clear();
    g_fromStartpos = token == "startpos";
    if (g_fromStartpos) {
        Board::setStartPos(pos);
        ss >> token; // "moves"
    } else if (token == "fen") {
        string fen;
        while (ss >> token && token != "moves") fen += token + ' ';
        Board::setFromFEN(pos, fen);
    } else {
        return;
    }
    Move m;
    while (ss >> token && findMove(pos, token, m)) {
        Undo u;
        Board::makeMove(pos, m, u);
        g_moveHistory.push_back(token);
    }
}

static void handleGo(Position &pos, istringstream &ss) {
    stopSearch();
    SearchLimits limits;
    bool depthGiven = false;
    int perftDepth = 0;
    string token;
    while (ss >> token) {
        if (token == "depth") { ss >> limits.depth; depthGiven = true; }
        else if (token == "movetime") ss >> limits.moveTimeMs;
        else if (token == "wtime") ss >> limits.whiteTimeMs;
        else if (token == "btime") ss >> limits.blackTimeMs;
        else if (token == "winc") ss >> limits.whiteIncrementMs;
        else if (token == "binc") ss >> limits.blackIncrementMs;
        else if (token == "movestogo") ss >> limits.movesToGo;
        else if (token == "infinite") limits.infinite = true;
        else if (token == "perft") ss >> perftDepth;
    }
    // Nothing limits this search (bare "go", or only the other side's clock): don't run forever.
    const int myTime = pos.side == WHITE ? limits.whiteTimeMs : limits.blackTimeMs;
    if (!limits.infinite && !depthGiven && limits.moveTimeMs < 0 && myTime < 0) limits.depth = 6;

    if (perftDepth > 0) {
        auto t0 = chrono::steady_clock::now();
        U64 nodes = perft(pos, perftDepth);
        auto ms = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now() - t0).count();
        Search::send("info string perft depth " + to_string(perftDepth) + " nodes " + to_string(nodes)
                     + " time " + to_string(ms));
        Search::send("bestmove 0000");
        return;
    }

    Move bookMove;
    string book = g_fromStartpos ? Book::probe(g_moveHistory) : "";
    if (!book.empty() && findMove(pos, book, bookMove)) {
        Search::send("info string book");
        Search::send("bestmove " + book);
        return;
    }

    g_stop = false;
    g_infinite = limits.infinite;
    // Search a copy: the UI thread may already receive the next "position" meanwhile.
    g_searchThread = thread([limits, root = pos]() mutable {
        const SearchResult res = Search::think(root, limits, g_stop);
        while (limits.infinite && !g_stop) this_thread::sleep_for(chrono::milliseconds(1)); // UCI: wait for "stop"
        Search::send("bestmove " + (isNullMove(res.bestMove) ? string("0000") : MoveUtil::toUCI(res.bestMove)));
    });
}

int main() {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);

    Position pos;
    Board::setStartPos(pos);

    string line;
    while (getline(cin, line)) {
        istringstream ss(line);
        string cmd;
        ss >> cmd;

        if (cmd == "uci") {
            Search::send("id name MyEngine");
            Search::send("id author Team");
            Search::send("option name Hash type spin default 64 min 1 max 4096");
            Search::send("uciok");
        } else if (cmd == "isready") {
            Search::send("readyok");
        } else if (cmd == "ucinewgame") {
            stopSearch();
            Board::setStartPos(pos);
            g_moveHistory.clear();
            g_fromStartpos = true;
            Search::clear();
        } else if (cmd == "setoption") {
            string word, name, value;
            ss >> word; // "name"
            while (ss >> word && word != "value") name += (name.empty() ? "" : " ") + word;
            ss >> value;
            int mb = 0;
            if (name == "Hash" && istringstream(value) >> mb) {
                stopSearch();
                Search::setHashSize(mb);
            }
        } else if (cmd == "position") {
            handlePosition(pos, ss);
        } else if (cmd == "go") {
            handleGo(pos, ss);
        } else if (cmd == "stop") {
            stopSearch();
        } else if (cmd == "d") {
            Search::send("info string fen " + Board::toFEN(pos));
        } else if (cmd == "quit") {
            stopSearch();
            return 0;
        }
        // Anything else is ignored.
    }
    // End of input (commands piped in): let a limited search finish and print its move.
    if (g_infinite) g_stop = true;
    if (g_searchThread.joinable()) g_searchThread.join();
    return 0;
}
