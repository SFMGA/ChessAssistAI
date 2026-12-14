# ML pipeline

What exists, what was run, and what is still needed. Scripts live in `Scripts/ml/`.

## 1. Maia (shipped, verified)

The app runs the original Maia weights with our own C++ inference; there is no
conversion step and no Core ML model.

| Step | Script | Status |
|---|---|---|
| Generate lc0 move-index and policy-map tables | `gen_lc0_tables.py <lc0 checkout> <output header>` | Run; output committed as `lc0_policy_tables.h` |
| Compare our inference with lc0 | `verify_maia_vs_lc0.py` | Run for maia-1100, 1500, 1900: 0 mismatches (see `MODEL_PROVENANCE.md`) |

To re-run the comparison you need an lc0 build (v0.32.1, BLAS backend) and the
`maia_policy_dump` tool built by CMake from `Packages/ChessCore`:

```
cmake -S Packages/ChessCore -B build-core -DCMAKE_BUILD_TYPE=Release && cmake --build build-core -j2
for r in 1100 1500 1900; do
  python3 Scripts/ml/verify_maia_vs_lc0.py /path/to/lc0 build-core/maia_policy_dump \
      Resources/Maia/maia-$r.pb.gz Scripts/ml/maia_reference_positions.txt
done
```

## 2. Digital board recognition (shipped, measured on synthetic data)

No training: templates are taken from a start-position screenshot and refined from
confirmed positions while a game is followed.

| Step | Script | Status |
|---|---|---|
| Synthetic evaluation, independent positions | `eval_digital_recognition.py <recognize_cli> <out>` | Run: 200 boards, board found 100 %, squares 99.55 %, full position 73.5 % |
| Synthetic evaluation, following games with learning | `eval_digital_recognition.py <recognize_cli> <out> --sequence` | Run: 320 boards, squares 99.98 %, full position 98.4 % |

The remaining errors are pieces that never appeared on one square colour in the
start-position screenshot (for example a white queen on a dark square), whose templates
are synthesised until the piece is seen there. Real app screenshots (anti-aliasing,
highlights, arrows, piece animations) have not been measured.

## 3. Physical-board piece classifier (not trained)

The app follows a physical board by change detection from a known start position, which
works without a learned model but cannot read an arbitrary position from a photo. A
13-class square classifier (empty + 12 pieces) is needed for that.

### Dataset to collect

- At least 30 sessions (a session = one board, one piece set, one lighting set-up, one
  camera position), 40+ photos per session, from several iPhone/iPad models.
- Positions from real games, including crowded middlegames, plus some start positions.
- For each photo `name.jpg`, a `name.json`:
  ```json
  {"corners": [[x, y], [x, y], [x, y], [x, y]], "fen": "<FEN or placement>",
   "license": "CC-BY-4.0", "source": "who took it, where"}
  ```
  Corners are pixel coordinates of the outer corners of a8, h8, h1 and a1, in that order.
- Only photos you have the rights to. Record every source in `DATASET_PROVENANCE.md`.

### Training

```
pip install torch torchvision pillow numpy coremltools
python3 Scripts/ml/train_piece_classifier.py --data <dataset root> --out <out dir>
```

The script splits by session (whole sessions held out), weights classes by frequency,
augments colour, blur and small geometric changes, and writes
`PieceClassifier.mlpackage` plus `model_card.json` with held-out square accuracy,
full-board accuracy, the confusion matrix and the dataset hash. **It has not been run**:
there is no dataset yet.

### Integration (after a model exists)

1. Add `PieceClassifier.mlpackage` to the app target.
2. In `CameraPipeline`, crop each square from the rectified frame with the same headroom
   as the training script (`LIFT = 0.6` of a square above it) and classify with Core ML.
3. Feed the labels and confidences to `LiveSynchronizer` the same way the digital
   classifier does (it already accepts labels alongside change scores).
4. Only ship it after `model_card.json` shows acceptable held-out accuracy, and record
   the numbers in `DEVELOPMENT_STATUS.md` and `MODEL_PROVENANCE.md`.
