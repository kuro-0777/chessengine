# Chess Engine Plan (6-hour hackathon)

## Goal
Build an original, UCI-compatible chess engine (C++17, standard library only) that plays legal chess reliably in Cute Chess.

## Rules to satisfy (non-negotiable)
- Write all engine code during the 6-hour event; no copied engine/source/snippets.
- Languages allowed: C/C++/Python; **chosen: C++17 (single-threaded)** for speed.
- Standard library only; no external chess libs/engines/tablebases.
- No ML/NN/pretrained models; no internet; no AI/code-gen/autocomplete tools.
- Opening book allowed only if self-written from memory during event and included in source.
- Must handle UCI + legal rules: castling, en passant, promotion, check legality.
- Must be stable: no hangs/crashes/infinite loops/excessive resource use; exit cleanly on `quit`.

## Current skeleton (repo)
- `test.cpp` - minimal UCI loop stub (usable reference).
- `src/main.cpp` - empty (main entry point).
- `src/fundamentals/headers/types.hpp` - starter 0x88/struct sketch (needs `<cstdint>`, flags/helpers).
- Empty: `board.hpp/cpp`, `move.hpp`, `movegeneration.hpp`, `movegen.cpp`, `src/ai/*`, `src/uci/*`.

## Architecture

### Board representation
- **0x88** board (`Piece board[128]`, offboard if `sq & 0x88`) as started in `types.hpp`.
- State: `sideToMove`, castling rights, EP square, halfmove clock, fullmove number, Zobrist key.
- `Undo` stores captured piece, castling, EP, halfmove, hash (and any move-state needed for unmake).

### Core modules
```text
src/
  main.cpp                     # UCI loop / command dispatch
  fundamentals/
    headers/types.hpp           # Piece, Color, Move, Position, Undo, flags, sq helpers
    headers/board.hpp           # position API
    board.cpp                   # FEN/startpos, make/unmake, draw helpers, zobrist init
    headers/move.hpp            # move encoding, to/from/promo/flag, UCI string
    move.cpp                    # parse/format UCI move
    headers/movegeneration.hpp  # generation/attack/legal interface
    movegen.cpp                 # pseudo-legal gen, attacks, legal filter
  ai/
    headers/eval.hpp            # evaluation
    eval.cpp                    # material + PST (+ small terms)
    headers/search.hpp          # search interface/limits/result
    search.cpp                  # negamax alpha-beta, ID, quiescence, time control
    headers/book.hpp            # optional tiny opening book
    book.cpp                    # optional book lookup
README.md
```

### Key design decisions
- **Correctness first:** legal move filtering (`make -> inCheck? -> unmake`) over complex legal-gen.
- **Zobrist:** generated at runtime with seeded RNG (no copied tables).
- **PST/eval weights:** hand-written/generated in own source (no copied tables).
- **Single-threaded**, no file/network I/O outside own folder (none needed).

## 6-Hour Milestones

### 0:00-0:30 - Setup & foundations
- [x] Confirm toolchain/build command; disable Wi-Fi/AI autocomplete.
- [x] Finalize `types.hpp`: add `#include <cstdint>`, constants, move flags (`QUIET,CAPTURE,DOUBLE_PAWN,EP,CASTLE_K,CASTLE_Q,PROMO_*`), helpers (`sq(f,r)`, `file/rank/of`, `onboard`, color/piece checks).
- [x] Decide coordinate convention (e.g. `sq = rank*16 + file`, a1=0) and use consistently.
- [x] Build smoke test (`g++ -std=c++17 -O2 -Wall -Wextra -pedantic ...`).

### 0:30-1:45 - Board, make/unmake, move generation (critical)
- [x] `board.cpp`: clear/startpos/FEN parser (`position fen ...`), castling/EP parsing, piece placement.
- [x] Zobrist key init (runtime seeded RNG) + incremental hash updates.
- [x] `makeMove`/`undoMove`: normal/capture/promo/double pawn/EP/castle; update castling rights, EP, halfmove/fullmove, hash.
- [x] Move generation (pseudo-legal): pawns, knights, king, sliding pieces (rook/bishop/queen), promotions, castling, en passant.
- [x] Attack detection `isSquareAttacked` and `inCheck`.
- [x] Legal move list = pseudo-legal filtered by king safety.
- [x] Quick sanity: startpos has 20 legal moves; perft spot checks (depth 1-4 startpos = 20/400/8902/197281).
- [x] Extra perft/FEN edge-case checks (kiwipete/pos3/pos4/pos5 passed).

### 1:45-2:15 - UCI protocol (minimum playable)
- [x] Loop on stdin; parse commands; flush every response with `endl`.
- [x] `uci` -> `id name`, `id author`, `uciok`.
- [x] `isready` -> `readyok`; `ucinewgame` resets state; `quit` exits cleanly.
- [x] `position startpos [moves ...]` and `position fen <fen> [moves ...]`.
- [x] Apply moves by matching legal move (including promotion char).
- [x] `go` parses `wtime btime winc binc movetime movestogo depth`; return `bestmove` (placeholder picker).
- [x] `stop`/unknown/`setoption` handled safely (no crash/hang).
- [x] No debug on stdout (use `cerr` or `info string` only).

### 2:15-3:15 - Search v1
- [x] Negamax alpha-beta with iterative deepening.
- [x] Mate/stalemate detection; basic draw handling (50-move, repetition by hash history if easy).
- [x] Move ordering: captures (MVV-LVA), promotions, quiets.
- [x] Quiescence search (captures/promotions) to reduce horizon effects.
- [x] Time/node checks in search; always return a legal best move on time.
- [x] `SearchResult` with best move/score/depth/nodes.
- [x] Basic time management defaults (safe fallback when no time given).

### 3:15-4:15 - Evaluation & time management
- [x] Material values + piece-square tables (own values).
- [x] Eval from side-to-move perspective; clear mate scores.
- [x] Time allocation: e.g. `alloc = time/20 + inc*3/4`; clamp; keep safety margin (~50-100ms); honor `movetime`/`depth`.
- [ ] Optional only if stable: TT (hash-indexed), simple killer/history.

### 4:15-4:45 - Optional book / polish
- [x] Tiny self-written opening book (London/system lines from memory) as code or plain text in repo.
- [x] Probe by position key/FEN; fallback to search.
- [x] Basic move ordering/eval in place (safe baseline; further tuning optional).

### 4:45-5:30 - Testing & hardening
- [x] Clean rebuild from README commands.
- [x] UCI smoke script: `uci`, `isready`, `position startpos`, `go depth 5`, `position startpos moves e2e4 e7e5`, `go movetime 1000`, `quit`.
- [x] Perft checks (catch EP/castle/promo bugs).
- [x] Automated self-play smoke (random+search plies, no illegal bestmoves).
- [x] Edge cases: EP, castling rights/rook capture, promotions, 50-move reset by pawn.
- [x] Added `guide.md` + debug `go perft <depth>` / `d` commands for testing.
- [ ] Manual Cute Chess GUI games (do on event machine).

### 5:30-6:00 - Submission
- [ ] Final clean build; remove debug junk; ensure no forbidden deps/files.
- [ ] Write `README.md` (team, language, structure, build/run, UCI support, algorithm summary).
- [ ] Copy full source + README to USB; verify contents.

## Minimum viable engine (if behind schedule)
1. Legal move gen + make/unmake + FEN/startpos.
2. UCI (`uci/isready/position/go/quit`) with legal `bestmove`.
3. Alpha-beta depth-limited search + material eval + quiescence.
4. Basic time management (`movetime` + `wtime/btime`).
This is enough to compete safely (correct > strong).

## UCI compliance checklist
- [x] `uci` -> id lines + `uciok`
- [x] `isready` -> `readyok`
- [x] `ucinewgame`, `position startpos|fen ... moves ...`
- [x] `go` supports `depth`, `movetime`, `wtime`, `btime`, `winc`, `binc` (ignore unknown safely)
- [x] `bestmove` in coordinate notation (`e2e4`, `e7e8q`)
- [x] Handles `stop`, `quit`, `setoption` without crashing
- [x] Flush after every output; no stdout noise
- [x] Legal moves only (castling/EP/promotion)

## Stability/risk checklist
- [ ] No infinite loop in search (depth/time limit checked).
- [ ] No recursion blowup / stack issues (iterative deepening, bounded quiescence).
- [ ] No null/invalid move returned.
- [ ] No network, no external process, no file writes outside folder.
- [ ] Single thread.

## Suggested build/run commands (to finalize in README)
```bash
# build
mkdir -p build
g++ -std=c++17 -O2 -Wall -Wextra -pedantic -o build/engine \
  src/main.cpp src/fundamentals/board.cpp src/fundamentals/move.cpp \
  src/fundamentals/movegen.cpp src/ai/eval.cpp src/ai/search.cpp src/ai/book.cpp

# run (UCI)
./build/engine
```
(Adjust file list to actual final structure; keep commands exact in README.)

## Manual test script
```text
uci
isready
ucinewgame
position startpos
go depth 4
position startpos moves e2e4 e7e5 g1f3 b8c6
go wtime 60000 btime 60000 winc 0 binc 0
quit
```
Expected: valid UCI replies and a legal `bestmove` each `go`. 
