# Game review — definitions

Implementation: `Packages/ChessCore/Sources/CChessCore/review.cpp`. Tests:
`Packages/ChessCore/Tests/CppTests/analysis_tests.cpp`. The in-app page
"About game review" shows the same definitions.

Every number in a review comes from engine analysis of each position of the game (the
engine, depth or time and MultiPV are chosen by the user). The review module only does
arithmetic and replays moves with the rules engine. An explanation never mentions a move
or line that is not in the analysis.

## Winning chances

For a score `cp` in centipawns from the side to move's point of view:

    win% = 50 + 50 · (2 / (1 + e^(−0.00368208 · cp)) − 1)

A mate for the side to move is 100 %, a mate against it is 0 %.

## Per move

- **Loss** = win% before the move (the engine's best line) − win% after the move played,
  both from the mover's point of view, floored at 0.
- **Accuracy** = 103.1668 · e^(−0.04354 · loss) − 3.1669, clamped to 0–100.
- **Centipawn loss** = best score − score after the move, scores clamped to ±1000, mate
  counted as ±1000, floored at 0.

## Classes

Checked in this order:

1. **Book** — the caller marked the move as book. The app does this when the position
   after the move lies on any named opening line in `eco.tsv` (by any move order) and every
   earlier move was book too.
2. **Best** — the engine's best move, or the only legal move.
3. **Excellent** loss < 2, **Good** < 5, **Inaccuracy** < 10, **Mistake** < 20,
   **Blunder** ≥ 20.

Then two context rules:

- **Decided positions:** if the mover still has ≥ 90 % after the move, or had ≤ 10 %
  before it, a Mistake or Blunder is shown as an Inaccuracy.
- **Missed opportunity:** the opponent's previous move lost ≥ 10, and this move — not the
  engine's move, not forced, not book — loses ≥ 5 and < 20.

## Per game and side

- Accuracy = mean of move accuracies; harmonic accuracy = harmonic mean (each accuracy
  floored at 1).
- Phase accuracy: opening = plies 0–19 not in an endgame; endgame = no queens and at most
  8 points of pieces each (pawns not counted; N/B 3, R 5, Q 9), or at most 13 points of
  pieces in total; middlegame = everything else.
- Critical moments: moves with loss ≥ 10, largest first.
- Evaluation graph: White's win % after each ply.

The formulas follow Lichess's published approach. The numbers depend on the engine and
depth used and are not interchangeable with any website's figures.

## Exercises

Every Mistake, Blunder or Missed opportunity of the chosen player becomes an exercise:
the position before the move, the engine's move as the solution, and the engine's line
(up to 6 moves). Other moves the engine reported (MultiPV) within 2 % win of the best are
also accepted. Themes: mate, check, capture, promotion, quiet. Hints have three levels:
theme → which piece and from which square → the move and line.

## Player profile

Built only from reviewed games. Insights are produced only when there is data behind them:
average accuracy and centipawn loss; weakest phase (only phases with at least 10 moves);
how many serious errors were positions where the engine move was a check, capture or
mate; best and worst openings (only openings with at least 3 games); average time per move
and moves that took more than three times the average (only when move times were
recorded).
