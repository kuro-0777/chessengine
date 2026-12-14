"""Play chess against the engine in the terminal.

    python tools/play.py                         you play White, engine thinks 1 s per move
    python tools/play.py --color black --time 3
    python tools/play.py --fen "<fen>"           start from any position

Type moves as SAN (e4, Nf3, O-O, exd5, e8=Q) or UCI (e2e4, e7e8q).
Needs python-chess (pip install chess), which also checks that every move is legal.
"""

import argparse
import os
import random
import shutil
import sys

import chess
import chess.engine
import chess.pgn

HELP = "Moves: SAN (e4, Nf3, O-O, exd5, e8=Q) or UCI (e2e4). Commands: undo, fen, help, quit."


def default_engine():
    for path in ("build/engine.exe", "build/engine"):
        if os.path.isfile(path):
            return path
    return "build/engine"


def show(board, white_bottom):
    ranks = range(7, -1, -1) if white_bottom else range(8)
    files = range(8) if white_bottom else range(7, -1, -1)
    print()
    for r in ranks:
        row = [board.piece_at(chess.square(f, r)) for f in files]
        print(f" {r + 1}  " + " ".join(p.symbol() if p else "." for p in row))
    print("    " + " ".join("abcdefgh"[f] for f in files))
    print("    (uppercase = White, lowercase = Black)\n")


def parse_move(board, text):
    # As typed first, so "bxc3" stays a pawn capture; then capitalised, so "nf3" means Nf3.
    for t in (text, text[:1].upper() + text[1:]):
        for parse in (board.parse_san, board.parse_uci):
            try:
                return parse(t)
            except ValueError:  # illegal, ambiguous or not a move at all
                pass
    return None


def describe(score):
    s = score.white()
    if s.is_mate():
        return f"mate in {abs(s.mate())} for {'White' if s.mate() > 0 else 'Black'}"
    return f"{s.score() / 100:+.2f}, + is good for White"


def main():
    ap = argparse.ArgumentParser(description="Play chess against a UCI engine in the terminal.", epilog=HELP)
    ap.add_argument("engine", nargs="?", default=default_engine(), help="engine executable (default: %(default)s)")
    ap.add_argument("--color", choices=("white", "black", "random"), default="white", help="your side")
    ap.add_argument("--time", type=float, default=1.0, help="engine thinking time per move in seconds (default 1)")
    ap.add_argument("--fen", help="start from this position instead of the normal start")
    args = ap.parse_args()

    path = args.engine
    if os.path.isfile(path):
        path = os.path.abspath(path)  # Windows can't start a relative path like build/engine.exe
    elif not shutil.which(path):
        sys.exit(f"Engine not found: {path}. Build it first (see README).")
    try:
        board = chess.Board(args.fen) if args.fen else chess.Board()
    except ValueError as e:
        sys.exit(f"Bad FEN: {e}")

    human = {"white": chess.WHITE, "black": chess.BLACK}.get(args.color, random.choice([chess.WHITE, chess.BLACK]))
    engine = chess.engine.SimpleEngine.popen_uci(path)
    name = engine.id.get("name", "engine")
    print(f"You play {'White' if human else 'Black'} against {name}. {HELP}")

    redraw = True
    try:
        while not board.is_game_over(claim_draw=True):
            if board.turn != human:
                result = engine.play(board, chess.engine.Limit(time=args.time), info=chess.engine.INFO_SCORE)
                note = f"  ({describe(result.info['score'])})" if "score" in result.info else "  (book)"
                print(f"{name} plays {board.san(result.move)}{note}")
                board.push(result.move)
                redraw = True
                continue

            if redraw:
                show(board, human == chess.WHITE)
            redraw = False
            text = input("Your move: ").strip()
            if text in ("quit", "exit", "resign"):
                break
            if text == "help":
                print(HELP)
            elif text == "fen":
                print(board.fen())
            elif text == "undo":
                if len(board.move_stack) >= 2:
                    board.pop()  # the engine's reply
                    board.pop()  # your move
                    redraw = True
                else:
                    print("Nothing to undo.")
            elif text:
                move = parse_move(board, text)
                if move is None:
                    print(f"'{text}' is not a legal move here. Legal: "
                          + " ".join(sorted(board.san(m) for m in board.legal_moves)))
                else:
                    board.push(move)
    except (EOFError, KeyboardInterrupt):
        print()
    finally:
        engine.quit()

    outcome = board.outcome(claim_draw=True)
    if outcome:
        show(board, human == chess.WHITE)
        verdict = "Draw" if outcome.winner is None else ("You win" if outcome.winner == human else f"{name} wins")
        print(f"{verdict}: {outcome.termination.name.lower().replace('_', ' ')}.")
    if board.move_stack:
        game = chess.pgn.Game.from_board(board)
        game.headers["White"], game.headers["Black"] = ("You", name) if human == chess.WHITE else (name, "You")
        game.headers["Event"] = "Casual game"
        game.headers["Result"] = outcome.result() if outcome else "*"
        print("\nGame (PGN, paste into any chess site to replay):\n")
        print(game)


if __name__ == "__main__":
    main()
