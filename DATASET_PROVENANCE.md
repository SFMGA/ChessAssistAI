# Dataset provenance

Every dataset used to build, test or measure the app. No user data is collected by the
project, and no dataset of real photos or screenshots was used.

## Shipped with the app

| Data | Source | License | Use |
|---|---|---|---|
| Opening names and move sequences (`Resources/Openings/eco.tsv`) | lichess-org/chess-openings, commit `48a8c0e733facfdc9a3723fe882e51ec28014074` (`a.tsv`–`e.tsv`) | CC0-1.0 | Opening names in play, analysis and review; "Book" move labels. Converted from PGN-style SAN to UCI with python-chess 2.0.0; 3,865 entries. |
| Rodent IV personality files (`Resources/Rodent/personalities`) | nescitus/rodent-iv, commit `5760f4752a84172ffc20fa28f542bdf86f77dcec` | GPL-3.0 | Engine personalities for Rodent. |

## Used to train shipped models

The project trained no models. The Maia weights were trained by their authors on Lichess
games (January 2017 – November 2019); see `MODEL_PROVENANCE.md`.

## Used only for tests and measurements

| Data | How it was made | Used by |
|---|---|---|
| Perft reference counts (start position, Kiwipete, positions 3–6) | Published values from the Chess Programming Wiki | `chesscore_tests` |
| Polyglot test vectors (key per position, e.g. start position `463b96181691fc9c`) | Published with the Polyglot book format specification | `analysis_tests` |
| Maia reference positions (`Scripts/ml/maia_reference_positions.txt`) | 20 hand-picked positions | `verify_maia_vs_lc0.py` |
| Synthetic digital boards | Rendered at test time. `vision_tests`: flat-colour boards with simple drawn piece shapes. `eval_digital_recognition.py`: DejaVu Sans chess glyphs, several themes, sizes, offsets and UI clutter, positions from random legal games with a fixed seed | `vision_tests`, `Scripts/ml/eval_digital_recognition.py` |
| Synthetic camera images of a physical board | Rendered at test time: a board projected with perspective, a lighting gradient and noise | `vision_tests` |

The synthetic images exercise the code paths and give repeatable numbers, but they are
easier than real screenshots and much easier than real photos. The accuracy figures in
`DEVELOPMENT_STATUS.md` are for synthetic data only.

## Needed and not available

**Photos of physical boards with labelled positions** — required to train and measure the
13-class square classifier (`Scripts/ml/train_piece_classifier.py`). Format and collection
procedure: `Documentation/ML_PIPELINE.md`. Every photo set added must be recorded here with
its source, licence, number of sessions/photos, board and piece styles, lighting and camera
devices, and the SHA-256 the training script prints.

**Real screenshots and screen recordings from chess apps** — required to measure digital
recognition on real interfaces. Only use material you have the right to use; record each
source here.
