#!/usr/bin/env python3
"""Play a match between two UCI engines and report the score and Elo difference.

Needs python-chess (pip install chess), which also referees: an illegal move, a crash or a
flag (clock below zero) loses the game.

Example, this engine against Stockfish limited to 2000 Elo:
  python tools/match.py build/engine stockfish --games 40 --tc 10+0.1 \
      --opt-b UCI_LimitStrength=true --opt-b UCI_Elo=2000
"""
import argparse
import concurrent.futures
import math
import os
import time

import chess
import chess.engine
import chess.pgn

# Short, balanced opening lines. Every line is played twice, once with each engine as white.
# Games start from the resulting FEN, so neither engine can use an opening book.
OPENINGS = [
    "e2e4 e7e5 g1f3 b8c6 f1b5 a7a6",              # Ruy Lopez
    "e2e4 e7e5 g1f3 b8c6 f1c4 f8c5",              # Italian
    "e2e4 c7c5 g1f3 d7d6 d2d4 c5d4 f3d4 g8f6 b1c3",  # Open Sicilian
    "e2e4 c7c5 b1c3 b8c6 g2g3",                   # Closed Sicilian
    "e2e4 e7e6 d2d4 d7d5 b1c3 f8b4",              # French Winawer
    "e2e4 c7c6 d2d4 d7d5 e4e5 c8f5",              # Caro-Kann Advance
    "e2e4 d7d5 e4d5 d8d5 b1c3 d5a5",              # Scandinavian
    "e2e4 g8f6 e4e5 f6d5 d2d4 d7d6",              # Alekhine
    "e2e4 d7d6 d2d4 g8f6 b1c3 g7g6",              # Pirc
    "d2d4 d7d5 c2c4 e7e6 b1c3 g8f6",              # Queen's Gambit Declined
    "d2d4 d7d5 c2c4 c7c6 g1f3 g8f6",              # Slav
    "d2d4 d7d5 c2c4 d5c4 g1f3 g8f6",              # Queen's Gambit Accepted
    "d2d4 g8f6 c2c4 g7g6 b1c3 f8g7 e2e4 d7d6",    # King's Indian
    "d2d4 g8f6 c2c4 e7e6 b1c3 f8b4",              # Nimzo-Indian
    "d2d4 g8f6 c2c4 e7e6 g1f3 b7b6",              # Queen's Indian
    "d2d4 g8f6 c2c4 c7c5 d4d5 e7e6",              # Benoni
    "d2d4 f7f5 g2g3 g8f6 f1g2",                   # Dutch
    "c2c4 e7e5 b1c3 g8f6 g1f3 b8c6",              # English, four knights
    "c2c4 c7c5 g1f3 g8f6 b1c3 b8c6",              # Symmetrical English
    "g1f3 d7d5 g2g3 g8f6 f1g2 c7c6",              # Reti
    "e2e4 e7e5 g1f3 g8f6 f3e5 d7d6 e5f3 f6e4",    # Petrov
    "e2e4 e7e5 b1c3 g8f6 f2f4",                   # Vienna
    "d2d4 d7d5 c1f4 g8f6 e2e3 c7c5",              # London
    "e2e4 c7c5 g1f3 b8c6 d2d4 c5d4 f3d4 g7g6",    # Accelerated Dragon
]

MAX_PLIES = 400       # adjudicated as a draw after this many plies
FLAG_TOLERANCE = 0.1  # seconds of harness latency forgiven before a flag counts


def parse_options(pairs):
    options = {}
    for pair in pairs:
        name, value = pair.split("=", 1)
        options[name] = value
    return options


def play_game(engine_cmds, engine_opts, white_index, opening, base, inc):
    """Plays one game; returns (result string from white's view, reason, pgn game)."""
    board = chess.Board()
    for uci in opening.split():
        board.push_uci(uci)
    board = chess.Board(board.fen())  # new root: engines get "position fen", no book

    engines = []
    try:
        for cmd, opts in zip(engine_cmds, engine_opts):
            engine = chess.engine.SimpleEngine.popen_uci(cmd)
            engine.configure(opts)
            engines.append(engine)
        by_color = {chess.WHITE: engines[white_index], chess.BLACK: engines[1 - white_index]}
        clocks = {chess.WHITE: base, chess.BLACK: base}
        result, reason = None, None
        while result is None:
            if board.is_game_over(claim_draw=True):
                outcome = board.outcome(claim_draw=True)
                result, reason = outcome.result(), outcome.termination.name.lower()
                break
            if board.ply() >= MAX_PLIES:
                result, reason = "1/2-1/2", "move limit"
                break
            side = board.turn
            limit = chess.engine.Limit(white_clock=clocks[chess.WHITE], black_clock=clocks[chess.BLACK],
                                       white_inc=inc, black_inc=inc)
            start = time.monotonic()
            try:
                move = by_color[side].play(board, limit).move
            except (chess.engine.EngineError, chess.engine.EngineTerminatedError) as err:
                result = "0-1" if side == chess.WHITE else "1-0"
                reason = f"engine error: {err}"
                break
            clocks[side] -= time.monotonic() - start
            if clocks[side] < -FLAG_TOLERANCE:
                result, reason = ("0-1" if side == chess.WHITE else "1-0"), "time forfeit"
                break
            clocks[side] += inc
            if move is None or move not in board.legal_moves:
                result, reason = ("0-1" if side == chess.WHITE else "1-0"), f"illegal move {move}"
                break
            board.push(move)
    finally:
        for engine in engines:
            try:
                engine.quit()
            except chess.engine.EngineError:
                pass

    game = chess.pgn.Game.from_board(board)
    game.headers["White"] = engine_cmds[white_index]
    game.headers["Black"] = engine_cmds[1 - white_index]
    game.headers["Result"] = result
    game.headers["Termination"] = reason
    return result, reason, game


def elo(score):
    score = min(max(score, 1e-6), 1 - 1e-6)
    return -400 * math.log10(1 / score - 1)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("engine_a")
    parser.add_argument("engine_b")
    parser.add_argument("--games", type=int, default=48, help="rounded up to an even number")
    parser.add_argument("--tc", default="10+0.1", help="base+increment in seconds")
    parser.add_argument("--concurrency", type=int, default=8)
    parser.add_argument("--opt-a", action="append", default=[], metavar="NAME=VALUE")
    parser.add_argument("--opt-b", action="append", default=[], metavar="NAME=VALUE")
    parser.add_argument("--pgn", help="write all games to this file")
    args = parser.parse_args()

    base, inc = (float(x) for x in args.tc.split("+"))
    # Windows can't start a relative path like build/engine.exe; names found on PATH stay as they are.
    cmds = [os.path.abspath(e) if os.path.isfile(e) else e for e in (args.engine_a, args.engine_b)]
    opts = [parse_options(args.opt_a), parse_options(args.opt_b)]
    jobs = [(OPENINGS[(i // 2) % len(OPENINGS)], i % 2) for i in range(args.games + args.games % 2)]

    points, wins, draws, losses, reasons, games = [], 0, 0, 0, {}, []
    with concurrent.futures.ThreadPoolExecutor(args.concurrency) as pool:
        futures = {pool.submit(play_game, cmds, opts, white, opening, base, inc): white for opening, white in jobs}
        for future in concurrent.futures.as_completed(futures):
            result, reason, game = future.result()
            a_points = {"1-0": 1.0, "0-1": 0.0}.get(result, 0.5)
            if futures[future] != 0:  # engine A had black
                a_points = 1.0 - a_points
            points.append(a_points)
            wins += a_points == 1.0
            draws += a_points == 0.5
            losses += a_points == 0.0
            reasons[reason] = reasons.get(reason, 0) + 1
            games.append(game)
            print(f"game {len(points)}/{len(jobs)}: {result} ({reason})  A: +{wins} ={draws} -{losses}", flush=True)

    n = len(points)
    score = sum(points) / n
    stdev = math.sqrt(sum((p - score) ** 2 for p in points) / n)
    margin = 1.96 * stdev / math.sqrt(n)
    print(f"\n{args.engine_a} vs {args.engine_b}, {n} games at {args.tc}")
    print(f"A: +{wins} ={draws} -{losses}  score {score:.3f}")
    if 0 < score < 1:
        print(f"Elo difference (A - B): {elo(score):+.0f}  "
              f"(95% interval {elo(score - margin):+.0f} .. {elo(score + margin):+.0f})")
    else:  # no variance: only a bound is known
        bound = elo((n - 0.5) / n)
        print(f"Elo difference (A - B): {'>' if score else '<'} {bound if score else -bound:+.0f} (all games one way)")
    print("endings:", ", ".join(f"{k}: {v}" for k, v in sorted(reasons.items())))
    if args.pgn:
        with open(args.pgn, "w") as f:
            for game in games:
                print(game, file=f, end="\n\n")


if __name__ == "__main__":
    main()
