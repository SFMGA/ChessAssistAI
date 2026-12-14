# ML and measurement scripts

| Script | Purpose | Run in this delivery? |
|---|---|---|
| `gen_lc0_tables.py <lc0 checkout> <output header>` | Copies lc0's policy move list and policy map into `lc0_policy_tables.h` | Yes (lc0 v0.32.1) |
| `verify_maia_vs_lc0.py <lc0> <maia_policy_dump> <weights.pb.gz> <positions.txt>` | Compares our Maia inference with lc0 move by move | Yes: 1100, 1500, 1900, 0 mismatches |
| `maia_reference_positions.txt` | The 20 comparison positions | — |
| `eval_digital_recognition.py <recognize_cli> <out_dir> [--boards N] [--seed S] [--sequence]` | Renders synthetic screenshots and measures board location and piece recognition | Yes (numbers in `DEVELOPMENT_STATUS.md`) |
| `train_piece_classifier.py --data <root> --out <dir>` | Trains and exports the physical-board square classifier to Core ML | **No** — no dataset exists yet |

`maia_policy_dump` and `recognize_cli` are built by the CMake project in
`Packages/ChessCore`. Details and the dataset format: `Documentation/ML_PIPELINE.md`.
