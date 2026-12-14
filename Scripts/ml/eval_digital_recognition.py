#!/usr/bin/env python3
"""Measures digital-board recognition on synthetic screenshots rendered with real chess
font glyphs (DejaVu Sans), several board themes, sizes, offsets and UI clutter.

Usage: eval_digital_recognition.py <recognize_cli> <out_dir> [--boards N] [--seed S] [--sequence]

Default: independent random positions, classifier calibrated from the start position only.
--sequence: the positions of one random game per theme in order; after each frame the
classifier learns from the confirmed placement, as during live capture.

Reports board-location accuracy, square accuracy, full-position accuracy and latency.
Positions come from random legal games (python-chess). These are synthetic images: the
numbers say nothing about screenshots of other apps' piece sets until measured on them.
"""
import argparse, json, pathlib, random, subprocess, sys, time
import chess
from PIL import Image, ImageDraw, ImageFilter, ImageFont

FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
GLYPH = {"K": "♔", "Q": "♕", "R": "♖", "B": "♗", "N": "♘", "P": "♙",
         "k": "♚", "q": "♛", "r": "♜", "b": "♝", "n": "♞", "p": "♟"}
THEMES = [((238, 238, 210), (118, 150, 86)), ((240, 217, 181), (181, 136, 99)),
          ((222, 227, 230), (140, 162, 173)), ((200, 205, 211), (91, 101, 115))]


def random_position(rng, plies):
    board = chess.Board()
    for _ in range(plies):
        moves = list(board.legal_moves)
        if not moves or board.is_game_over():
            break
        board.push(rng.choice(moves))
    return board


def render(board, theme, sq, canvas_size, origin, rng, font):
    light, dark = theme
    img = Image.new("RGB", canvas_size, (40, 44, 52))
    d = ImageDraw.Draw(img)
    d.rectangle([0, 0, canvas_size[0], 80], fill=(30, 30, 36))
    for _ in range(25):  # UI clutter outside the board area
        x, y = rng.randrange(0, canvas_size[0] - 40), rng.choice([rng.randrange(90, max(91, origin[1] - 20)),
                                                                  rng.randrange(origin[1] + 8 * sq + 10, canvas_size[1] - 20)])
        d.rectangle([x, y, x + rng.randrange(10, 60), y + 12], fill=tuple(rng.randrange(60, 220) for _ in range(3)))
    ox, oy = origin
    for rank in range(8):
        for file in range(8):
            x0, y0 = ox + file * sq, oy + (7 - rank) * sq
            is_light = (file + rank) % 2 == 1
            d.rectangle([x0, y0, x0 + sq - 1, y0 + sq - 1], fill=light if is_light else dark)
            piece = board.piece_at(chess.square(file, rank))
            if piece:
                g = GLYPH[piece.symbol()]
                # White pieces: white fill under an outline glyph; black pieces: solid glyph.
                if piece.color == chess.WHITE:
                    d.text((x0 + sq / 2, y0 + sq / 2), GLYPH[piece.symbol().lower()], font=font, fill=(250, 250, 250), anchor="mm")
                    d.text((x0 + sq / 2, y0 + sq / 2), g, font=font, fill=(20, 20, 20), anchor="mm")
                else:
                    d.text((x0 + sq / 2, y0 + sq / 2), g, font=font, fill=(15, 15, 15), anchor="mm")
    img = img.filter(ImageFilter.GaussianBlur(0.4))
    return img.convert("L")


def placement_string(board):
    s = ["."] * 64
    for sq, p in board.piece_map().items():
        s[sq] = p.symbol()
    return "".join(s)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cli")
    ap.add_argument("out")
    ap.add_argument("--boards", type=int, default=50)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--sequence", action="store_true")
    a = ap.parse_args()
    rng = random.Random(a.seed)
    out = pathlib.Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    results = []
    for t, theme in enumerate(THEMES):
        sq = rng.choice([48, 56, 64, 72])
        canvas = (sq * 8 + 120, sq * 8 + 600)
        origin = (rng.randrange(10, 100), rng.randrange(150, 300))
        font = ImageFont.truetype(FONT, int(sq * 0.82))
        render(chess.Board(), theme, sq, canvas, origin, rng, font).save(out / f"calib_{t}.pgm")
        paths, truths = [], []
        game = chess.Board()
        for i in range(a.boards):
            if a.sequence:
                moves = list(game.legal_moves)
                if not moves or game.is_game_over():
                    game = chess.Board()
                    moves = list(game.legal_moves)
                game.push(rng.choice(moves))
                board = game.copy()
            else:
                board = random_position(rng, rng.randrange(4, 80))
            p = out / f"theme{t}_{i:03d}.pgm"
            render(board, theme, sq, canvas, origin, rng, font).save(p)
            truths.append(placement_string(board))
            paths.append(f"{p}:{truths[-1]}" if a.sequence else str(p))
        command = [a.cli] + (["--learn"] if a.sequence else []) + [str(out / f"calib_{t}.pgm")] + paths
        proc = subprocess.run(command, capture_output=True, text=True)
        lines = [l for l in proc.stdout.splitlines() if not l.startswith("calibration")]
        if len(lines) != len(paths):
            sys.exit(f"theme {t}: recognizer failed: {proc.stdout[:300]} {proc.stderr[:300]}")
        for line, truth in zip(lines, truths):
            parts = line.split()
            # "<path> found <0|1> x y size ms placement minConfidence"
            found = parts[2] == "1"
            x, y, size, ms, placement = int(parts[3]), int(parts[4]), int(parts[5]), float(parts[6]), parts[7]
            located = found and abs(x - origin[0]) <= 3 and abs(y - origin[1]) <= 3 and abs(size - 8 * sq) <= 4
            correct = sum(1 for p, q in zip(placement, truth) if p == q) if found else 0
            results.append({"theme": t, "located": located, "squares": correct, "full": correct == 64, "ms": ms})
    n = len(results)
    summary = {
        "boards": n,
        "board_location_accuracy": sum(r["located"] for r in results) / n,
        "square_accuracy": sum(r["squares"] for r in results) / (64 * n),
        "full_position_accuracy": sum(r["full"] for r in results) / n,
        "mean_latency_ms": sum(r["ms"] for r in results) / n,
        "per_theme_full_position": {t: sum(r["full"] for r in results if r["theme"] == t) / max(1, sum(1 for r in results if r["theme"] == t))
                                    for t in range(len(THEMES))},
        "mode": "sequence with learning" if a.sequence else "independent positions, start-position calibration only",
        "note": "Synthetic boards rendered with DejaVu Sans chess glyphs; latency measured on the machine that ran this script.",
    }
    print(json.dumps(summary, indent=2))


if __name__ == "__main__":
    main()
