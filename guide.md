# Testing Guide (MyEngine)

## 1. Build

```bash
cd /Users/amirmaharjan/pratik/liphistudio/chessEngine
mkdir -p build
g++ -std=c++17 -O2 -Wall -Wextra -pedantic -o build/engine \
  src/main.cpp \
  src/fundamentals/board.cpp \
  src/fundamentals/move.cpp \
  src/fundamentals/movegen.cpp \
  src/ai/eval.cpp \
  src/ai/search.cpp \
  src/ai/book.cpp
```

Expected: no output, exit code 0.

## 2. Quick UCI smoke test

Run:

```bash
printf "uci\nisready\nucinewgame\nposition startpos\ngo depth 4\nquit\n" | ./build/engine
```

Expected:
- `id name ...`
- `id author ...`
- `uciok`
- `readyok`
- one or more `info depth ...` lines
- final `bestmove <move>` (e.g. `e2e4`, `g1f3`, etc.)

## 3. Manual interactive test

Run engine:

```bash
./build/engine
```

Then type commands (one per line):

```text
uci
isready
position startpos
go depth 5
position startpos moves e2e4 e7e5 g1f3 b8c6
go movetime 1000
quit
```

What to check:
- Engine replies immediately to `uci`/`isready`.
- `bestmove` is always a legal move.
- No random text on stdout except UCI/info/bestmove lines.

## 4. Time-control test

```bash
printf "position startpos\ngo wtime 60000 btime 60000 winc 1000 binc 1000\nquit\n" | ./build/engine
```

Expected:
- Search stops on its own and prints `bestmove` quickly (within the allocated time budget).

## 5. Perft correctness test (move generator)

This build includes a debug perft command:

```bash
printf "position startpos\ngo perft 4\nquit\n" | ./build/engine
```

Expected:
- `info string perft depth 4 nodes 197281 ...`
- `bestmove 0000` (perft mode)

Useful perft positions (FENs):

```text
# Kiwipete (depth 3 => 97862)
position fen r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1
go perft 3

# EP/castling/promo heavy (depth 3 => 9467)
position fen r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1
go perft 3
```

If node counts differ, move generation/make-unmake/castling/EP is buggy.

## 6. Cute Chess (recommended)

1. Open Cute Chess.
2. Add engine:
   - Command: `/Users/amirmaharjan/pratik/liphistudio/chessEngine/build/engine`
   - Protocol: `UCI`
3. Run engine vs engine (self) or engine vs a weak engine.
4. Use short time control first (e.g. 10+0.1 or 30+0.3).

Watch for:
- Illegal moves (should be none)
- Timeouts/stalls
- Crashes
- Engine not responding to stop/quit

## 7. Debug a specific position

Use FEN + moves:

```text
position fen rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1 moves e2e4 e7e5 g1f3
go depth 6
d
quit
```

`d` prints the current FEN as `info string fen ...` (debug helper).

## 8. Common problems

- **No bestmove**: search got stuck or command parsing bug. Test with `go depth 1`.
- **Illegal move in Cute Chess**: check perft positions; usually castle/EP/promotion/king-safety bug.
- **Build fails on event machine**: make sure g++/clang++ supports C++17 and use the exact build command.
- **Engine too slow**: reduce depth (already bounded) or keep default time management.
- **Book not playing**: book only applies for `position startpos ...` lines.

## 9. Pre-submission checklist

- Build from clean folder using README command.
- `uci` / `isready` / `position` / `go` / `quit` all work.
- Perft startpos depth 4 = `197281`.
- No files/network access needed by engine.
- `README.md` has correct team/build/run info.
