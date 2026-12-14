# Model provenance

Every model file the app ships or downloads, where it came from, how it was checked, and
what it may be used for. Nothing in the app was trained by this project.

## Maia (human-like move prediction)

- Source: CSSLab/maia-chess, release v1.0, `maia_weights/` (repository commit
  `749204cf5979ce7f8b0412e804a4ee7c83c49ff8`). Paper: McIlroy-Young et al., "Aligning
  Superhuman AI with Human Behavior: Chess as a Model System", KDD 2020 (arXiv:2006.01855).
- License: GPL-3.0 (`Resources/Maia/LICENSE`).
- Training data (as stated by the authors): Lichess games from January 2017 to November
  2019, one model per 100-point rating band. Ratings are **Lichess** ratings; they are not
  FIDE or Chess.com ratings and the app labels them as Lichess.
- Architecture: lc0-format residual network (6 blocks × 64 filters, squeeze-excitation),
  convolutional policy head, WDL value head. Weights stored as LINEAR16.
- Runtime: our C++ loader and inference (`maia.cpp`), CPU only, one evaluation per
  decision (no search), the way the authors run them (`go nodes 1`).

| File | Bytes | SHA-256 |
|---|---|---|
| maia-1100.pb.gz | 1,313,193 | `e1cf1cd0c96b8a4fa6a275f4b9fd54ed1ffebf9fe44641b9fceded310e9619c4` |
| maia-1200.pb.gz | 1,249,692 | `ead4ba953f233ae732999ebc1e2b675378148527ebcfad2f0acbc5e4c224d98e` |
| maia-1300.pb.gz | 1,244,431 | `36195f87bf4761834baa0bf87472b18509a7261a9d7d6f1a8443261369a733f2` |
| maia-1400.pb.gz | 1,328,977 | `d5353ea6766356dad2d28920c6692f37a5f30963767f1a3105d33b4d0af011e8` |
| maia-1500.pb.gz | 1,258,199 | `35ab6f20421d59e1df3b17c5a5016947af4c6761368ef84044a9a9c7619a9a00` |
| maia-1600.pb.gz | 1,313,870 | `d2c9e5948581acf4b9fc0b1e720c5dc0fe64ce80cfc4a239d3f8a42e1176c876` |
| maia-1700.pb.gz | 1,313,415 | `d277eacd792d340a30abb464dc65127254e65cac57abca17facc469889b96478` |
| maia-1800.pb.gz | 1,289,431 | `0031ad7c4256b1fd09fbebd28418d644d68b26cd2a45df4967ccf5c7ec9c4965` |
| maia-1900.pb.gz | 1,262,607 | `e2f565f42d7cd9f122557e6dc4eb84e5bbaedceda1d404dc485d3611c7c97a12` |

### Validation of our inference

`Scripts/ml/verify_maia_vs_lc0.py` compares our policy and value output with lc0 v0.32.1
(`--backend=blas`, one thread, `go nodes 1`, verbose move stats) on the 20 positions in
`Scripts/ml/maia_reference_positions.txt` (openings, middlegames, endgames, castling,
en passant, promotions, repetitions). The script reproduces lc0's display rounding
(lc0 stores priors as 16-bit values and uses a fast exponential approximation).

Result for maia-1100, maia-1500 and maia-1900: 586 legal moves compared per model,
0 policy mismatches at lc0's print resolution, largest value difference 0.00005.
Models 1200–1400 and 1600–1800 share the same loader and architecture but were not run
through this comparison; the unit tests load all nine.

### Ratings offered

Only 1100–1900 are offered, because only those models exist. Ratings outside that range
are shown as unavailable rather than extrapolated. The tactical-awareness and endgame
style settings blend the chosen model with a stronger or weaker one; the rating shown is
always the chosen model's own band.

### Personalities

The 12 personalities are hand-set style parameters applied on top of a Maia model
(see `human_engine.cpp`). They change real move choices, but they were not fitted to the
games of players with those styles. Treat them as flavours, not as validated models of
human playing styles.

## Stockfish NNUE networks

| File | Used by | Bytes | Check |
|---|---|---|---|
| nn-c288c895ea92.nnue | Stockfish 18 (big net) | 108,919,594 | SHA-256 starts with `c288c895ea92` |
| nn-37f18f62d772.nnue | Stockfish 18 (small net) | 3,519,630 | SHA-256 starts with `37f18f62d772` |
| nn-1a298aa575a0.nnue | Stockfish 19 | 98,511,183 | SHA-256 starts with `1a298aa575a0` |

Names come from the `EvalFileDefaultName*` macros in each tagged release's
`src/evaluate.h`. `Scripts/fetch_nets.sh` downloads them from the official networks
repository (or the Stockfish testing server) and refuses any file whose hash does not
match its name. They are not in the source zip because of their size.

## Photo piece classifier (physical boards)

Not trained. `Scripts/ml/train_piece_classifier.py` is ready to train a 13-class square
classifier and convert it to Core ML once a licensed, labelled dataset exists; it has not
been run. The app currently tracks physical boards by change detection from a known start
position and does not use a learned classifier.

## Digital board templates

Not a trained model: templates are cut from a start-position screenshot the user provides
and refined from positions the synchroniser has confirmed. They stay on the device.
