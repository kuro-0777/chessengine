# MyEngine (Chess Engine)

A UCI chess engine in C++17, standard library only. It plays at roughly 2500 on Stockfish's
limited-strength scale at 10 s + 0.1 s games: it beats Stockfish set to `UCI_Elo` 2400 and loses
to it at 2700 (details in [explanation.md](explanation.md#8-measured-strength)).

## Team
- Team name: TODO
- Members: TODO

## Language and requirements

- **Language:** C++17, standard library only. No compiler extensions, no external libraries, no
  neural network. The opening book is compiled into the program, so the engine needs no data files.
- **Compiler:** `g++` with C++17 support (GCC 8 or newer), or Clang. Tested with GCC 16.2 (MinGW-w64)
  on Windows 11.
- **Dependencies:** none for the engine. Only the optional helper scripts in `tools/` need
  Python 3 and python-chess (`pip install chess`).

## Build

The engine is a single executable built from seven source files.

**Windows (PowerShell, MinGW g++):**

```powershell
New-Item -ItemType Directory -Force build | Out-Null
g++ -std=c++17 -O2 -static -pthread -o build/engine.exe src/main.cpp src/fundamentals/board.cpp src/fundamentals/move.cpp src/fundamentals/movegen.cpp src/ai/eval.cpp src/ai/search.cpp src/ai/book.cpp
```

`-static` puts the C++ runtime inside the exe, so it also runs on PCs without MinGW and from chess
GUIs that don't have MinGW on their PATH.

**Linux / macOS:**

```bash
mkdir -p build
g++ -std=c++17 -O2 -Wall -Wextra -pedantic -pthread -o build/engine \
  src/main.cpp \
  src/fundamentals/board.cpp \
  src/fundamentals/move.cpp \
  src/fundamentals/movegen.cpp \
  src/ai/eval.cpp \
  src/ai/search.cpp \
  src/ai/book.cpp
```

**Check the build:** perft counts every legal move sequence to a fixed depth; from the start
position at depth 4 it must be 197281.

```powershell
"position startpos`ngo perft 4" | .\build\engine.exe
```

```bash
printf 'position startpos\ngo perft 4\n' | ./build/engine
```

Both print `info string perft depth 4 nodes 197281 time ...` (then `bestmove 0000`, which is normal
after perft).

## Run

```powershell
.\build\engine.exe
```

```bash
./build/engine
```

The engine then waits for UCI commands on standard input. In Cute Chess, add it as an engine with
command `build/engine.exe` (Windows) or `build/engine` (Linux/macOS) and protocol UCI.

### Play against it in the terminal

The quickest way to play: `tools/play.py` draws the board in the terminal and the engine answers
your moves. Needs Python 3 and python-chess (`pip install chess`). Build the engine first.

```powershell
python tools/play.py
```

```text
You play White against MyEngine. Moves: SAN (e4, Nf3, O-O, exd5, e8=Q) or UCI (e2e4). Commands: undo, fen, help, quit.

 8  r n b q k b n r
 7  p p p p p p p p
 6  . . . . . . . .
 5  . . . . . . . .
 4  . . . . . . . .
 3  . . . . . . . .
 2  P P P P P P P P
 1  R N B Q K B N R
    a b c d e f g h
    (uppercase = White, lowercase = Black)

Your move: e4
MyEngine plays e5  (book)
```

- Type moves in normal chess notation (`e4`, `Nf3`, `nf3`, `O-O`, `exd5`, `e8=Q`) or as
  from-to squares (`e2e4`, `e7e8q`). An illegal move is refused and the legal ones are listed.
- `undo` takes back your last move and the engine's reply, `fen` prints the position, `quit` ends.
- After each engine move it shows the engine's score (`+0.35` means White is a third of a pawn
  better), or `(book)` for an opening-book move.
- When the game ends (mate, stalemate, repetition, 50-move rule, insufficient material) or you quit,
  it prints the game as PGN, which you can paste into lichess.org or chess.com to replay it.

Options:

| Option | Default | Meaning |
|--------|---------|---------|
| `--color white\|black\|random` | `white` | Your side; as Black the board is shown from Black's side |
| `--time <seconds>` | `1` | Engine thinking time per move; more time plays stronger |
| `--fen "<fen>"` | start position | Start from any position |
| engine path | `build/engine.exe` or `build/engine` | Another UCI engine, e.g. Stockfish |

```powershell
python tools/play.py --color black --time 3
```

### Play against it in a chess GUI

The engine has no board of its own: like Stockfish, it speaks the UCI protocol, and a chess GUI
draws the board and sends it the moves. Any UCI GUI works, for example
[Cute Chess](https://github.com/cutechess/cutechess/releases) (Windows, macOS, Linux, free) or
[Arena](http://www.playwitharena.de/) (Windows, free).

**Cute Chess:**
1. *Tools → Settings → Engines → +* (add).
2. *Command:* browse to `build/engine.exe` (or `build/engine`). *Protocol:* UCI. Give it a name, OK.
3. *Game → New:* set one side to *Human* and the other to *CPU* with this engine, pick a time
   control, OK. Make your moves on the board.

**Arena:** *Engines → Install New Engine*, select `build/engine.exe` and answer *UCI* if asked.

To make it think longer or shorter, change the game's time control in the GUI. The engine plays
faster with less time on its clock.

### Talk to it directly

Start it, then type UCI commands. It answers on the same window:

```text
> .\build\engine.exe                      (./build/engine on Linux/macOS)
uci
id name MyEngine
id author Team
option name Hash type spin default 64 min 1 max 4096
uciok
position startpos moves g1f3 d7d5 g2g3
go movetime 2000
info depth 1 seldepth 2 score cp 54 nodes 34 nps 34000 time 0 pv g8f6
...
info depth 14 seldepth 25 score cp 22 nodes 561457 nps 442092 time 1270 pv b8c6 d2d4 c8f5 e2e3 g8f6 b1c3 e7e6 f1d3 f8b4 d3f5 e6f5 e1g1 e8g8 d1d3
bestmove b8c6
quit
```

- Scores are from the side to move's view: `score cp 22` means Black (to move here) is 0.22 pawns
  better; `score mate 3` means it mates in 3 moves, `score mate -3` that it gets mated.
- `depth` is how many moves ahead it searched, `pv` the line it expects, `bestmove` the move it plays.
- Numbers vary from run to run and PC to PC, since the search depth depends on speed.
- `d` prints the current position as FEN, useful to check what the engine thinks the board is.

Or pipe commands in. Without a final `quit`, the engine finishes the search before exiting:

```powershell
"position fen r1bqkbnr/pppp1ppp/8/4p3/2BnP3/5Q2/PPPP1PPP/RNB1K1NR w KQkq - 4 4`ngo movetime 1000" | .\build\engine.exe
```

```bash
printf 'position fen r1bqkbnr/pppp1ppp/8/4p3/2BnP3/5Q2/PPPP1PPP/RNB1K1NR w KQkq - 4 4\ngo movetime 1000\n' | ./build/engine
```

Both end with `bestmove f3f7` (Scholar's mate) and a `score mate 1` line before it.

### Supported UCI commands

| Command | What it does |
|---------|--------------|
| `uci` | Engine name, options, `uciok` |
| `isready` | `readyok`, also while thinking |
| `ucinewgame` | Clears the hash table and history |
| `setoption name Hash value <MB>` | Hash table size, 1-4096 MB (default 64). Any other `setoption` is accepted and ignored |
| `position startpos [moves e2e4 ...]` | Start position plus moves |
| `position fen <fen> [moves ...]` | Any position plus moves |
| `go wtime <ms> btime <ms> [winc <ms> binc <ms>] [movestogo <n>]` | Search with a game clock |
| `go movetime <ms>` / `go depth <n>` / `go infinite` | Fixed time, fixed depth, or until `stop` |
| `go perft <n>` | Count legal move sequences to depth n (testing) |
| `stop` | End the search now and print `bestmove` |
| `d` | Print the current position as FEN |
| `quit` | Exit |

Every `go` is answered with `bestmove` in coordinate notation (`e2e4`, promotions as `e7e8q`), or
`bestmove 0000` when the side to move has no legal move. Every line of output is flushed at once.
A `go` with no limit for the side to move (bare `go`, or only the other side's clock) searches to
depth 6, so a search never runs forever unless `go infinite` asks for it. From the standard start
position the engine first plays from a small opening book (`info string book`).

## Compare it with Stockfish

`tools/match.py` plays a match between two UCI engines and reports the score and Elo difference.
Needs Python 3 and python-chess (`pip install chess`), plus a
[Stockfish binary](https://stockfishchess.org/download/).

This engine against Stockfish limited to 2400 Elo, 48 games of 10 s + 0.1 s, 8 at a time (same
command in PowerShell and bash; on Linux/macOS the engine is `build/engine`):

```powershell
python tools/match.py build/engine.exe path/to/stockfish.exe --games 48 --tc 10+0.1 --concurrency 8 --opt-b UCI_LimitStrength=true --opt-b UCI_Elo=2400 --pgn games.pgn
```

It prints the result when all games are done, for example:

```text
A: +28 =8 -12  score 0.667
Elo difference (A - B): +120  (95% interval +32 .. +227)
endings: checkmate: 40, insufficient_material: 1, threefold_repetition: 7
```

`A` is the first engine: 28 wins, 8 draws, 12 losses, so about 120 Elo stronger than Stockfish at
that setting.

Each opening is played twice with colours swapped. Use at most one game per CPU core, or the
engines run short of time. `--opt-a` / `--opt-b NAME=VALUE` set UCI options of the first / second
engine, and `--pgn` saves the games for viewing in a GUI. `python tools/match.py --help` lists all
options.

## Project structure
- `src/main.cpp` - UCI loop, search thread, perft
- `src/fundamentals/headers/` - core types, board, move, move generation interfaces
- `src/fundamentals/board.cpp` - board state, FEN, make/undo move, Zobrist hash, draw rules
- `src/fundamentals/move.cpp` - UCI move formatting
- `src/fundamentals/movegen.cpp` - pseudo-legal and legal move generation, attack detection
- `src/ai/headers/` - eval, search, book interfaces
- `src/ai/eval.cpp` - tapered evaluation: material, piece-square tables, pawn structure, mobility, king safety
- `src/ai/search.cpp` - principal variation search, transposition table, pruning, reductions, quiescence, time control
- `src/ai/book.cpp` - small self-written opening book (start position lines only)
- `tools/play.py` - play against the engine in the terminal
- `tools/match.py` - engine-vs-engine matches with Elo estimate
- [`explanation.md`](explanation.md) - how every part works, measured strength, comparison with Stockfish, known issues
- `plan.md` - development plan and checklist

## Algorithms
- Board: 0x88 representation (128-square array, off-board mask), Zobrist hashing, make/undo.
- Move generation: pseudo-legal moves, made legal by testing king safety after each move.
  Castling, en passant and promotions included; verified with perft on six standard positions.
- Search: iterative deepening, aspiration windows, principal variation search, transposition table,
  null-move pruning, late move reductions, reverse futility pruning, razoring, futility and late
  move pruning, check extension, mate distance pruning, quiescence search with SEE.
- Move ordering: hash move, good captures (SEE + MVV-LVA), killer moves, history heuristic.
- Evaluation: tapered middlegame/endgame score, piece-square tables, pawn structure, mobility,
  bishop pair, rooks on open files, king shelter and attack, mop-up against a bare king.
- Time management: soft and hard limits from the remaining time and increment.
- Draws: 50-move rule, repetition (hash history), insufficient material.

[explanation.md](explanation.md) explains each of these in detail.

## Resource use
- **CPU:** one search thread, so one core. A second thread only waits for UCI input (`stop`,
  `isready`, `quit`) while the search runs and uses no CPU.
- **Memory:** about 64 MB, almost all of it the hash table; lower it with
  `setoption name Hash value <MB>`. Nothing else grows during a game.
- **Stack:** search depth is capped at 128 plies, about 300 KB of stack at most.
- **Time:** keeps 30 ms per move in reserve for GUI and OS lag, and never plans to use more than
  half of the remaining clock on one move. A fixed `movetime` is respected the same way.
- **Files, network, processes:** none. The engine reads only standard input and writes only
  standard output.
