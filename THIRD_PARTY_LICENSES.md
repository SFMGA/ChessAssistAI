# Third-party licenses

Chess Assist AI is distributed under the GNU General Public License v3 (see `LICENSE`)
because it links Stockfish, Rodent IV and lc0-derived tables and ships Maia weights, all
GPL-3.0. Anyone who receives the app must be able to get the complete corresponding source,
including the engine patches and build scripts in this repository.

## Included in the app

| Component | Version / source | License | Where it lives | Notes |
|---|---|---|---|---|
| Stockfish 18 | official-stockfish/Stockfish, tag `sf_18`, commit `cb3d4ee9b47d0c5aae855b12379378ea1439675c` | GPL-3.0 | fetched by `Engines/scripts/fetch_engines.py`, linked into `ChessEngines.xcframework` | Patched for in-process use: standard streams routed through a bridge, `exit()` turned into an exception, namespace renamed so 18 and 19 coexist. The patch is applied by the script, so the exact change is reproducible. |
| Stockfish 19 | same repository, tag `sf_19`, commit `edb0d9db6731067ec50ce619ff372b463bc4dd5d` | GPL-3.0 | same | Same patches. |
| Stockfish NNUE networks | `nn-c288c895ea92.nnue`, `nn-37f18f62d772.nnue` (Stockfish 18), `nn-1a298aa575a0.nnue` (Stockfish 19) | Released by the Stockfish project for Stockfish; shipped here as part of the GPL-3.0 Stockfish distribution | downloaded by `Scripts/fetch_nets.sh` into `Resources/Nets` (not in the source zip) | Each file is checked against the SHA-256 prefix in its name. |
| Rodent IV 0.33 | nescitus/rodent-iv, commit `5760f4752a84172ffc20fa28f542bdf86f77dcec` | GPL-3.0 | engine code via `fetch_engines.py`; personality files in `Resources/Rodent` | Opening books are not included. |
| Maia weights 1100–1900 | CSSLab/maia-chess, release v1.0 (`maia_weights/`, repository commit `749204cf5979ce7f8b0412e804a4ee7c83c49ff8`) | GPL-3.0 | `Resources/Maia/*.pb.gz` + `Resources/Maia/LICENSE` | Hashes in `MODEL_PROVENANCE.md`. Inference is our own C++ code. |
| lc0 move-index and policy-map tables | LeelaChessZero/lc0 tag `v0.32.1` | GPL-3.0 | generated into `Packages/ChessCore/Sources/CChessCore/lc0_policy_tables.h` by `Scripts/ml/gen_lc0_tables.py` | Data tables only; no lc0 code is linked. |
| Opening names (ECO) | lichess-org/chess-openings, commit `48a8c0e733facfdc9a3723fe882e51ec28014074` | CC0-1.0 | `Resources/Openings/eco.tsv` | Converted to UCI moves; 3,865 openings plus two comment lines. |
| Polyglot Zobrist keys | the 781 keys of the Polyglot book format, taken from python-chess 2.0.0 (`POLYGLOT_RANDOM_ARRAY`) | Format data (the keys are fixed by the Polyglot format); python-chess itself is GPL-3.0 | `Packages/ChessCore/Sources/CChessCore/polyglot_random.h` | Verified against the published Polyglot test-vector hashes. |
| zlib | system library on iOS | zlib license | linked from the SDK | Used to read `.pb.gz` weights. |

Piece glyphs are drawn with the Unicode chess symbols of the system font; no artwork, fonts
or sounds are bundled.

## Used only for development (not shipped)

| Tool | License | Use |
|---|---|---|
| lc0 v0.32.1 (built locally) | GPL-3.0 | Reference output for `Scripts/ml/verify_maia_vs_lc0.py` |
| python-chess 2.0.0 | GPL-3.0 | Test-vector checks, table generation, evaluation scripts |
| npm `stockfish` 18.0.8 and 19.0.2 (GPL-3.0) | GPL-3.0 | Source of the NNUE files in the development workspace where GitHub LFS was unreachable; each extracted file matched its official hash |
| DejaVu fonts (system package) | Bitstream Vera / DejaVu license | Draw synthetic test boards in `Scripts/ml/eval_digital_recognition.py` |
| XcodeGen, Xcode, CMake | their own licenses | Build tools |

## Not included

| Component | Reason |
|---|---|
| Komodo Dragon 3.3 | Proprietary. No iOS build and no redistribution licence. The engine list shows it as unavailable. |
| Polyglot opening books | None with clear redistribution terms was found. Users can import their own `.bin` files or build one from their PGN games. |
| Rodent IV opening books | Not needed for play; not bundled. |
| A trained photo piece classifier | No licensed photo dataset exists for it yet (see `DATASET_PROVENANCE.md`). |

## Distribution note

GPLv3 requires that recipients can obtain the source and are not restricted from
redistributing it. The Apple App Store's terms of use are widely considered to conflict
with GPLv3 for apps that include third-party GPL code, unless every copyright holder agrees
otherwise. Ad-hoc, development and enterprise distribution of the IPA together with this
source is straightforward; get legal advice before submitting to the App Store.
