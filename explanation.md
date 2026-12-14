# How MyEngine works

MyEngine is a UCI chess engine in C++17, standard library only. This document explains every
algorithm in it, how strong it is (measured against Stockfish), and what can still go wrong.

- [1. The big picture](#1-the-big-picture)
- [2. Board representation](#2-board-representation)
- [3. Move generation](#3-move-generation)
- [4. Evaluation](#4-evaluation)
- [5. Search](#5-search)
- [6. Time management](#6-time-management)
- [7. UCI layer and threads](#7-uci-layer-and-threads)
- [8. Measured strength](#8-measured-strength)
- [9. How it compares to Stockfish](#9-how-it-compares-to-stockfish)
- [10. Possible issues and limitations](#10-possible-issues-and-limitations)
- [11. Testing it yourself](#11-testing-it-yourself)

## 1. The big picture

```text
 GUI (Cute Chess, Arena, ...)
   |  stdin: uci / position / go / stop / quit
   v
 main.cpp ---------- UCI loop on the main thread: parses commands, keeps the game position
   |  go: copies the position, starts a search thread
   v
 search.cpp -------- iterative deepening -> PVS alpha-beta -> quiescence
   |       \
   |        eval.cpp ------- static score of a position
   v
 movegen.cpp / board.cpp --- legal moves, make/undo, check detection, hashing, draw rules
   |
   v
 stdout: info depth ... pv ... / bestmove e2e4
```

| File | Role |
|------|------|
| `src/fundamentals/headers/types.hpp` | Squares, pieces, `Move`, `MoveList`, `Position`, constants |
| `src/fundamentals/board.cpp` | FEN, Zobrist hashing, make/undo move, null move, attacks, draw rules |
| `src/fundamentals/movegen.cpp` | Pseudo-legal and legal move generation |
| `src/fundamentals/move.cpp` | Move to UCI text (`e7e8q`) |
| `src/ai/eval.cpp` | Static evaluation |
| `src/ai/search.cpp` | Search, transposition table, move ordering, time control, UCI output |
| `src/ai/book.cpp` | Ten hand-written opening lines, used only from the start position |
| `src/main.cpp` | UCI command loop, search thread, perft |
| `tools/match.py` | Plays engine-vs-engine matches and estimates the Elo difference |

## 2. Board representation

**0x88 mailbox.** The board is a 128-entry array `Piece board[128]`. Square = `rank * 16 + file`,
so a1 = 0, h1 = 7, a2 = 16. The right half of each 16-wide row is unused. A square is on the board
exactly when `(sq & 0x88) == 0`, so moving off any edge is caught with one AND: a knight jump of
+33 from h-file lands on a square with bit 0x08 set. Directions are fixed offsets: +1 east,
+16 north, +17 north-east, and so on (`KNIGHT_DIRS`, `KING_DIRS`, `BISHOP_DIRS`, `ROOK_DIRS`).

**Position** holds the board, side to move, castling rights (4 bits: `WK WQ BK BQ`), en passant
square, half-move clock, full-move number, Zobrist hash, both king squares (so check detection
never searches for the king) and `history`, the hash of every position reached so far.

**Zobrist hashing.** A 64-bit random number is drawn (fixed seed, so it is the same every run) for
every piece on every square, the side to move, each of the 16 castling-right combinations and each
en passant file. A position's hash is the XOR of the numbers for everything in it. Because XOR undoes
itself, `makeMove` updates the hash in a few XORs (remove piece from `from`, add to `to`, and so on)
instead of recomputing it. The hash is the key for the transposition table and repetition checks.

**Make / undo.** `makeMove` saves everything that cannot be recomputed (captured piece, castling
rights, en passant square, half-move clock, hash) into an `Undo`, then applies the move:
captures (en passant takes the pawn *beside* the target square), promotion, the rook jump for
castling, castling-rights loss (a mask per square: anything moving from or to e1, a1, h1, e8, a8, h8
clears the matching rights), new en passant square after a double push, clocks, side, and pushes the
new hash on `history`. `undoMove` reverses it from the `Undo`.

**Null move.** `makeNullMove` just passes the turn (used by null-move pruning, see 5.5). It resets
the half-move clock in the copy so repetition checks don't look back across it.

**Draw rules.** `isRepetition(pos, ply)` scans `history` backwards in steps of 2 (same side to move)
only as far as the last capture or pawn move. A repeat of a position inside the current search tree
counts as a draw at once (the side that repeats could have done so forever); a repeat of an older
game position only counts on its third occurrence. `insufficientMaterial` catches K v K, K+minor v K
and K+B v K+B with same-coloured bishops. The 50-move rule is `halfmoveClock >= 100`.

## 3. Move generation

`generatePseudoLegal` walks the 64 squares and generates every move for the side to move without
checking whether its own king is left in check:

- **Pawns:** single push, double push from the start rank, diagonal captures, en passant, and four
  promotions (N, B, R, Q) on the last rank.
- **Knights, king:** one step in each of their 8 directions.
- **Bishops, rooks, queens:** slide along their directions until blocked; a capture ends the ray.
- **Castling:** rights still held, squares between king and rook empty, and the king's start square,
  crossing square and destination square not attacked.

With `capturesOnly` it emits only captures and promotions; quiescence search uses that.

Moves are stored in a fixed `MoveList` of 256 slots on the stack (the most legal moves in any known
position is 218), so the search never allocates memory.

**Legality** is checked the simple, safe way: make the move, see if the mover's king is attacked,
undo. `generateLegal` does that for a whole list (used at the root, for perft and for UCI input).
The search does it lazily, one move at a time, so moves after a cutoff are never tested.

**Attack detection** (`isSquareAttacked`) looks outward from the square: pawn squares, knight
squares, king squares, then the first piece along each diagonal (bishop or queen?) and each line
(rook or queen?).

**Correctness: perft.** Perft counts all leaf nodes of the legal move tree to a fixed depth and is
compared with known values. The engine matches all six standard test positions:

| Position | Depth | Nodes |
|----------|-------|-------|
| Start | 5 | 4,865,609 |
| Kiwipete (castling, pins, en passant) | 4 | 4,085,603 |
| Position 3 (en passant, rook endgame) | 5 | 674,624 |
| Position 4 (promotions, castling through check) | 4 | 422,333 |
| Position 5 | 4 | 2,103,487 |
| Position 6 | 4 | 3,894,594 |

## 4. Evaluation

`Eval::evaluate` returns a score in centipawns (100 = one pawn) from the side to move's view.
Every term is computed separately for the **middlegame** (mg) and the **endgame** (eg), then blended
by game phase (*tapered evaluation*):

```text
phase = knights + bishops + 2*rooks + 4*queens   (24 with all pieces on, 0 with only pawns)
score = (mg * phase + eg * (24 - phase)) / 24
```

So a king that hides behind its pawns is good while queens are on, and a king that walks to the
centre is good in the ending, with a smooth transition instead of a jump.

| Term | What it measures |
|------|------------------|
| Material | mg P 100, N 320, B 330, R 480, Q 950; eg P 120, N 290, B 310, R 520, Q 940 |
| Piece-square tables (mg) | Hand-written 64-square tables per piece type: centralise knights, castle the king, push centre pawns |
| Centralisation (eg) | Penalty per step from the centre: king 10, knight 6, bishop and queen 4 |
| Pawn advance (eg) | Bonus rising with the rank a pawn has reached |
| Passed pawns | No enemy pawn ahead on its own or a neighbouring file: bonus by rank, up to 60 mg / 120 eg |
| Isolated pawns | No own pawn on a neighbouring file: -10 mg / -15 eg |
| Doubled pawns | -10 mg / -20 eg per extra pawn on a file |
| Mobility | Squares each N, B, R, Q reaches that no enemy pawn attacks, compared with a typical count |
| Bishop pair | +30 mg / +50 eg |
| Rooks on files | Open file +25 / +10, half-open +12 / +5 |
| King shelter (mg) | +12 per own pawn right in front of the castled king, +6 one rank further, -15 per open file beside it, -20 for leaving the back two ranks |
| King attack (mg) | For each piece hitting squares next to the enemy king: weight N 2, B 2, R 3, Q 5 per square. With two or more attackers, bonus = weight^2 / 4, capped at 400 |
| Drawish scaling | The side ahead has no pawns and at most a minor piece more: score / 4 (K+R v K+B, K+B v K, ...) |
| Mop-up | Against a bare king with at least a rook: bonus for driving it to the edge and bringing our king close, so the search finds the mate |
| Tempo | +10 for the side to move |

Pawn files and pawn attack squares are collected in a first pass over the board; a second pass scores
the pieces. The evaluation is symmetric: a position and its colour-flipped mirror score the same,
which the test in section 11 checks.

## 5. Search

### 5.1 Negamax alpha-beta

Chess search is a game tree: our moves, their replies, our replies to those, and so on. *Negamax*
scores a node as the best of `-score(child)`, because what is good for one side is bad for the other.
*Alpha-beta* keeps a window `[alpha, beta]`: alpha is what we are already guaranteed, beta is what
the opponent will allow. As soon as one move scores `>= beta` (a *cutoff*), the other moves of that
node don't matter, because the opponent would never let us reach it. With good move ordering this
cuts the tree from `b^d` nodes to about `b^(d/2)`.

### 5.2 Iterative deepening and aspiration windows

`think` searches depth 1, then 2, then 3, ... until time runs out. Shallow searches are cheap, and
they fill the transposition table and history tables, so each deeper search starts with the best
move first. If time runs out mid-iteration, any root move that already beat the previous best is
kept; otherwise the last completed iteration's move is played.

From depth 5 on, each iteration starts with a narrow window of +-40 centipawns around the previous
score (*aspiration window*). A narrow window cuts off more. If the result falls outside, the window is
widened on that side (doubling each time) and the depth is searched again.

### 5.3 Principal variation search (PVS)

The first move at each node is searched with the full window. Every later move is first searched
with a *null window* `[alpha, alpha+1]`, which only answers "is it better than alpha?" and is much
cheaper. Only if the answer is yes is it searched again with the full window. With good ordering the
first move is usually best, so the re-searches are rare.

The *principal variation* (the expected line of play, printed after `pv`) is collected in a
triangular array: when a move raises alpha at ply p, the line becomes that move followed by the
child's line.

### 5.4 Transposition table

Different move orders often reach the same position (*transpositions*). The table stores, for each
searched position, keyed by its Zobrist hash:

```text
key (64 bit) | best move | score (16 bit) | depth (8 bit) | bound: exact, lower or upper
```

- Size is set by `setoption name Hash` (default 64 MB, a power-of-two number of 16-byte entries).
  The index is `hash & (entries - 1)`; the full key is stored to recognise collisions.
- On a hit at a non-PV node with enough depth, the stored score is returned directly if its bound
  allows it: exact, a lower bound `>= beta`, or an upper bound `<= alpha`.
- Otherwise the stored move is still tried first. A move from the table is only ever *matched*
  against generated moves, so a hash collision cannot produce an illegal move.
- Mate scores are stored relative to the node (mate in 3 from here), not the root, and converted
  back on read, so they stay right when the same position appears at a different ply.
- Replacement: a new entry replaces the old one unless it is the same position with a result more
  than 2 plies shallower (and not exact). Quiescence search neither reads nor writes the table.

### 5.5 Pruning: skipping work that won't change the result

These run at non-PV nodes (null-window searches) and never when in check:

| Technique | Rule | Why it's safe enough |
|-----------|------|----------------------|
| Reverse futility | Depth <= 6 and static eval - 80 x depth >= beta: return eval | So far ahead that one ply per 80 cp of margin can't lose it |
| Null-move pruning | Depth >= 3, eval >= beta, side has a piece: pass the turn and search depth - 4 - depth/6. If that still holds beta, return | Doing nothing is almost never better than the best move. Skipped in pawn-only endings, where zugzwang breaks this |
| Razoring | Depth <= 2 and eval + 200 x depth <= alpha: if quiescence also stays below alpha, return it | Hopeless near the leaves unless a capture saves it, and quiescence checks exactly that |
| Late move pruning | Depth <= 3: quiet moves after the first 3 + 2 x depth^2 are skipped | Late moves in a well-ordered list almost never cut off |
| Futility pruning | Depth <= 3 and eval + 100 + 120 x depth <= alpha: quiet moves skipped | A quiet move can't make up that much |
| Mate distance pruning | Alpha and beta are clamped to the fastest mate still possible from this ply | Nothing here can beat a shorter mate found already |

Moves that give check are never pruned.

### 5.6 Reductions and extensions

- **Late move reductions (LMR):** from depth 3, quiet moves after the first are searched
  `r = 0.75 + ln(depth) x ln(moveNumber) / 2.25` plies shallower, one ply less at PV nodes, for
  killers and for moves with good history. If the reduced search beats alpha anyway, it is repeated
  at full depth. This is what lets the engine reach depth 15+ in a second or two instead of depth 6.
- **Check extension:** a side in check gets one more ply, so forced sequences of checks are read to
  the end instead of being cut at the horizon.

### 5.7 Move ordering

Alpha-beta is only as good as its ordering. Moves are scored, and the move picker hands out the best
remaining one each time (selection sort, so no time is wasted sorting moves after a cutoff):

1. The transposition table move.
2. Captures that don't lose material by SEE, most valuable victim first, then least valuable
   attacker (MVV-LVA: pawn takes queen before queen takes queen), and queen promotions.
3. Two *killer moves* per ply: quiet moves that caused a cutoff at the same ply in a sibling.
4. Other quiet moves by *history score*: `history[side][from][to]` gains `depth^2` when the move
   causes a cutoff and loses as much for quiet moves tried before it that didn't. Updates use
   `h += bonus - h x |bonus| / 16384`, which keeps values within +-16384 without overflowing.
   History is halved at the start of each search so stale knowledge fades.
5. Captures that lose material, then under-promotions.

### 5.8 Quiescence search and SEE

Stopping the search in the middle of a capture sequence gives nonsense (the *horizon effect*:
"I won a queen" when the queen is recaptured next move). At depth 0 the engine switches to
*quiescence search*, which only searches captures and promotions until the position is quiet:

- **Stand pat:** the side to move may decline all captures, so the static eval is a lower bound.
- **SEE (static exchange evaluation):** plays out all captures on the target square, both sides
  always recapturing with their cheapest piece (sliders behind a capturing piece join in as it
  leaves), and returns the material balance. Captures with a negative result are skipped.
- **Delta pruning:** a capture that couldn't raise the score to alpha even with a 200 cp margin is
  skipped.
- **In check:** all moves (every evasion) are searched instead, without stand pat, so a mate at the
  end of a capture sequence is seen.

## 6. Time management

For `go wtime/btime winc/binc [movestogo]`:

```text
usable = my time - 30 ms (GUI and OS lag)
target = usable / movestogo (30 if not given) + 3/4 of the increment
hard   = min(3 x target, usable / 2)        the search is aborted at this point
soft   = min(target, hard)                  no new iteration starts after soft / 2
```

The next iteration usually takes two to three times as long as all the previous ones together, so
starting it after half the target would mostly be wasted. A forced move (only one legal) is played
at once. `go movetime N` searches until N - 30 ms, `go depth N` to depth N, `go infinite` until
`stop`. The clock is read every 1024 nodes.

## 7. UCI layer and threads

The main thread reads commands; `go` copies the position and starts the search on a second thread.
So `isready` is answered and `stop` takes effect while the engine thinks, and `position` may arrive
for the next move without disturbing the search. `ucinewgame`, `setoption` and a new `go` first stop
and join any running search. All output goes through one mutex-protected function so lines from the
two threads never interleave. In `go infinite` mode, `bestmove` is held back until `stop`, as the
protocol requires.

Supported: `uci`, `isready`, `ucinewgame`, `setoption name Hash value N`, `position startpos|fen ...
[moves ...]`, `go` with `depth movetime wtime btime winc binc movestogo infinite perft`, `stop`,
`quit`, and `d` (prints the FEN, for debugging). `quit` stops a running search at once; when the
input simply ends (commands piped from a file), a timed or depth-limited search is allowed to finish
and print its move first.

**Opening book:** ten hand-written lines (London, Italian, Sicilian, ...). It is used only when the
game started from the standard position and the moves so far match a line exactly; the first match
gives the next move. Games from a FEN never use it.

## 8. Measured strength

**Short answer: about 2500 on Stockfish's `UCI_Elo` scale at 10 seconds + 0.1 s per game, give or
take 100.** It beats Stockfish limited to 2400 and loses to Stockfish limited to 2700. Full-strength
Stockfish wins essentially every game.

### How it was measured

- `tools/match.py`, Stockfish 19 (official Windows build, 1 thread, 16 MB hash) against this engine
  (16 MB hash), 10 s + 0.1 s per side, 12 games at a time on a 16-core Windows PC.
- 24 opening lines, each played twice with colours swapped, starting from the position after the
  opening, so neither side uses a book.
- Stockfish was weakened with `UCI_LimitStrength=true` and `UCI_Elo=N`. Its source says these levels
  are fitted to CCRL Blitz ratings (games at 2 min + 1 s).
- No game in any match ended by an illegal move, a crash or a time forfeit.

### Results

| Opponent | Games | Engine W / D / L | Score | Elo difference (95% interval) |
|----------|-------|------------------|-------|-------------------------------|
| Previous version of this engine (before this rewrite) | 48 | 48 / 0 / 0 | 100% | above +790 |
| Stockfish, UCI_Elo 1320 * | 48 | 48 / 0 / 0 | 100% | above +790 |
| Stockfish, UCI_Elo 1600 * | 48 | 44 / 2 / 2 | 94% | +470 (+339 .. +1357) |
| Stockfish, UCI_Elo 2000 * | 48 | 37 / 7 / 4 | 84% | +293 (+197 .. +452) |
| Stockfish, UCI_Elo 2400 | 48 | 28 / 8 / 12 | 67% | +120 (+32 .. +227) |
| Stockfish, UCI_Elo 2700 | 48 | 5 / 16 / 27 | 27% | -172 (-269 .. -95) |
| Stockfish, UCI_Elo 3000 | 48 | 3 / 14 / 31 | 21% | -232 (-342 .. -152) |
| Stockfish, UCI_Elo 3190 (the highest limited level) | 48 | 0 / 11 / 37 | 12% | -355 (-494 .. -271) |
| Stockfish 19, full strength | 24 | 0 / 1 / 23 | 2% | below -476 |

\* Played by the version just before the final one; the only difference is the king-attack term,
which measured +13 +- 34 Elo against it.

**Reading the table.** The matches closest to 50% say the most: +120 against 2400 and -172 against
2700 both point to about 2520. The 3000 and 3190 levels would imply about 2770-2830, which doesn't
fit: at this fast time control Stockfish's top limited levels play below their label (it weakens
itself by picking among its best moves at a fixed depth, and the calibration was done at a slower
time control). So the honest estimate is **about 2500 +- 100 on that scale at this time control**.
This is not an official CCRL rating; 48-game matches have wide error bars, and engine ratings depend
on time control and hardware.

### Speed

Three positions, 3 seconds each, one thread, nothing else running. Depth is the last iteration that
finished.

| Position | Old engine | This engine | Stockfish 19 |
|----------|-----------|-------------|--------------|
| Start position | depth 6 | depth 15, 534k nodes/s | depth 25, 470k nodes/s |
| Middlegame (r4rk1/1pp1qppp/...) | depth 6 | depth 15, 478k nodes/s | depth 21, 447k nodes/s |
| Rook endgame (8/2p5/3p4/KP5r/...) | depth 8 | depth 20, 780k nodes/s | depth 37, 863k nodes/s |

The engine visits nodes about as fast as Stockfish does on one thread (Stockfish spends its time
on the neural network). The difference is what a node is worth: Stockfish's evaluation is far more
accurate and its search prunes far more, so it sees 6-17 plies deeper in the same time.

### Tried and rejected

Each idea below is standard in strong engines, but in this engine it did not measurably help, so it
was left out. Measured against the version without it, 192 games at 5 s + 0.05 s:

| Change | Elo |
|--------|-----|
| "Improving" heuristic (less pruning when the eval rises) + pruning of losing captures at depth <= 3 | -45 (-81 .. -11), clearly worse |
| Quiescence search reads the hash table + internal iterative reduction | -8, within noise |
| King-attack evaluation term | +13 (-21 .. +47), kept |

192 games can only show differences of about 35 Elo or more. Smaller gains need thousands of games
per change, which is how Stockfish is developed (see below).

## 9. How it compares to Stockfish

| | This engine | Stockfish 19 |
|--|-------------|--------------|
| Board | 0x88 array, scanned square by square | Bitboards (64-bit masks), magic or PEXT lookups for sliding pieces |
| Evaluation | About 15 hand-written terms, weights set by hand | NNUE: a neural network updated incrementally as moves are made, trained on billions of positions |
| Search core | PVS, aspiration windows, transposition table | Same ideas, plus many refinements |
| Pruning and reductions | Null move, reverse futility, razoring, futility, late move pruning, LMR | All of those with tuned, condition-dependent margins, plus singular extensions, multi-cut, ProbCut, SEE pruning and more |
| Move ordering | Hash move, SEE/MVV-LVA, 2 killers, one history table | Staged generation with several history tables (butterfly, capture, continuation over several plies, pawn structure) and correction history for the eval |
| Parameters | Common starting values | Hundreds of parameters tuned automatically (SPSA) on Fishtest, a distributed testing network; every change must pass a statistical test over tens of thousands of games |
| Threads | 1 search thread | Lazy SMP, scales to hundreds of threads |
| Endgames | Mop-up term, drawish scaling | Syzygy tablebases (perfect play with up to 7 pieces) |
| Time management | Fixed fraction of the remaining time | Adjusts to best-move stability and score swings |
| Strength | About 2500 on Stockfish's limited scale (section 8) | About 3600+ on CCRL lists; won 23 of 24 games against this engine and drew 1 |

**What would close the gap the most, roughly in order of expected gain per effort:**

1. **Tune the evaluation weights** on game data (Texel tuning): typically 50-150 Elo for hand-set
   evaluations.
2. **Test every change properly:** thousands of games per change with an SPRT stop rule (for example
   with fastchess or cutechess-cli). Section 8 shows that 192 games can't see a 20-Elo gain or loss.
3. **Bitboards:** 2-4x faster move generation and evaluation, about one extra ply.
4. **More move-ordering knowledge:** capture history, continuation history, counter-moves, then
   singular extensions.
5. **A neural-network evaluation (NNUE):** by far the biggest single jump, but it needs a trained
   network, which the hackathon rules in `plan.md` forbid.

Even with all of these, reaching full Stockfish is not realistic: it is the product of years of work
by hundreds of contributors and billions of test games.

## 10. Possible issues and limitations

**Strength limits**
- **Hand-set evaluation weights.** No term was tuned on game data. Texel tuning (fitting the weights
  to the results of many positions) is the usual next step and typically worth 50-150 Elo for an
  engine like this.
- **Search parameters untuned.** Margins (80 cp per ply, LMR formula, null-move depth, ...) are
  common starting values, not measured optima for this engine.
- **Mailbox board.** Scanning a 128-square array is several times slower than bitboards with magic
  move generation. About 0.5-0.8 million nodes per second on one core, roughly what Stockfish
  manages with its (much more expensive) neural network.
- **One search thread.** No parallel search (Lazy SMP); extra cores don't help.
- **No endgame tablebases.** Hard endings like K+B+N v K are not guaranteed: mop-up drives the king
  to *an* edge, not to the bishop's corner, so the 50-move rule may arrive first.
- **Deterministic book.** From the start position the engine always plays the same opening lines,
  which an opponent can prepare for.

**Rule and protocol edge cases**
- A position with more than 256 pseudo-legal moves would overflow `MoveList`. No position from a
  real game comes close (the record is 218 legal moves), but a hand-made FEN could.
- `halfmoveClock >= 100` is scored as a draw even if that move delivered mate.
- Repeating the root position once is not scored as a draw (same rule as Stockfish), so the engine
  may allow a second occurrence, but it does see the third.
- SEE ignores pins and promotions, so a few captures are misjudged as winning or losing.
- Null-move pruning is off only in pawn-only endings; zugzwang with pieces on can still fool it.
- `insufficientMaterial` misses K+N+N v K and similar dead draws (the evaluation's drawish scaling
  covers some).
- Invalid FEN input is not fully validated: a FEN without kings is accepted and searched.
- 30 ms is reserved per move for communication lag. A slow GUI or a remote connection needs more;
  there is no `Move Overhead` option.
- Not supported: pondering, `MultiPV`, `go nodes`, `go mate`, `searchmoves`, Chess960.

**Resources**
- Each ply of search keeps about 2 KB on the stack (the move list and its scores), at most 128 plies,
  so about 300 KB. That fits the default thread stack on Windows and Linux, and the 512 KB default
  for extra threads on macOS, but not much smaller.
- The hash table allocates its full size (default 64 MB) at the first search.

**Rules of the hackathon**
- `plan.md` says the event forbids AI code-generation tools. This version was refactored and
  extended with an AI assistant, so it should not be submitted where that rule applies.

## 11. Testing it yourself

Build (see README), then:

```bash
# Move generation: must print 197281
printf "position startpos\ngo perft 4\n" | ./build/engine

# Search output and best move (no "quit": at end of input the engine finishes the search first;
# a "quit" would stop it at once)
printf "position startpos moves g1f3 d7d5 g2g3\ngo movetime 2000\n" | ./build/engine

# Match against another engine (needs: pip install chess)
python tools/match.py ./build/engine /path/to/stockfish --games 48 --tc 10+0.1 \
    --opt-b UCI_LimitStrength=true --opt-b UCI_Elo=2000
```

`tools/match.py` plays every opening line twice with colours swapped, starting from the position
after the opening so no book is used. It referees with python-chess: an illegal move, a crash or a
clock below zero loses. At the end it prints wins/draws/losses, the Elo difference with a 95%
interval, and how the games ended.
