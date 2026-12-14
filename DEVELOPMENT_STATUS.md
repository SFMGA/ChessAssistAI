# Development status — Chess Assist AI

Last updated: 2026-12-14. All 12 phases are implemented in code. Everything builds and
passes its tests on GitHub Actions (macOS 15, arm64, Xcode 16.4), and the workflow
produces an unsigned IPA (168 MB). **Nothing has run on a physical iPhone or iPad yet.**

Status words used below:

- **Verified** — automated tests ran and passed (where stated).
- **Written** — implemented and compiled; no automated test checks its behaviour.
- **Limited** — works within the stated limits.
- **Unavailable** — not in this build, with the reason.

## What was run, where, and the result

Linux runs: x86-64, GCC 13, Release. CI runs: GitHub Actions macos-15 (Apple silicon),
Xcode 16.4.

| Check | Result |
|---|---|
| `chesscore_tests` — rules, FEN, SAN, PGN, draws, perft | 244 / 244. Perft start position d1–5 = 20 / 400 / 8,902 / 197,281 / 4,865,609; Kiwipete d4, positions 3 (d5), 4, 5, 6 (d4) match the reference counts |
| `maia_tests` — weight loading (all 9 models), encoding, inference, human engine, personalities | 561 / 561 |
| `analysis_tests` — Polyglot hashing and books, ECO, UCI parsing, review, exercises, profile, session policy | 153 / 153. Polyglot keys match the published test vectors |
| `vision_tests` — homography, board location, template classifier (with learning), live synchroniser, physical-board change detection | 115 / 115 (synthetic images) |
| All four suites under AddressSanitizer + UBSan | 0 failures, no sanitizer reports |
| `engine_tests` — Stockfish 18, Stockfish 19, Rodent IV in-process | 79 / 79 on x86-64-avx2, x86-64-sse41, and arm64 NEON (aarch64 cross-build run under qemu) |
| Maia inference vs lc0 v0.32.1 | maia-1100, 1500, 1900 × 20 positions (586 moves per model): 0 policy mismatches at lc0 print precision, largest value difference 0.00005 |
| Digital recognition, synthetic screenshots | Independent positions (200 boards): board found 100 %, squares 99.55 %, whole position 73.5 %. Following games with learning (320 boards): squares 99.98 %, whole position 98.4 %. 2.1 ms per board |
| Maia inference speed | 6.5 ms per position on the x86 test machine (not an iPhone figure) |
| CI: C++ suites, native engine tests (arm64) | Pass |
| CI: `ChessEngines.xcframework` (iOS device, simulator, macOS) | Builds |
| CI: Swift package tests (`ChessCore`, `EngineKit` with real Stockfish and Rodent searches) | Pass |
| CI: app, broadcast extension and UI tests built for the simulator | Build with no errors |
| CI: UI tests (tabs, two-player game and PGN export, live session policy, engines and settings, FEN loading) | 5 / 5 pass |
| CI: unsigned IPA (Release archive) | Built, 168 MB |

### Not run

- The signed-IPA job (no signing secrets yet).
- Anything on an iPhone or iPad: speed, memory, heat, camera tracking on real boards,
  ReplayKit capture of real apps.
- `Scripts/ml/train_piece_classifier.py` (no dataset).

## Features by phase

| # | Feature | Status | Evidence | Limits |
|---|---|---|---|---|
| 1 | Rules: legal moves, check/mate/stalemate, castling, en passant, promotion | Verified | perft + unit tests | — |
| 1 | FEN, SAN, UCI, PGN import/export, all draw rules, undo/redo | Verified | unit tests | PGN import keeps the mainline; comments, NAGs and variations are dropped |
| 1 | SwiftData persistence, backup/restore, delete all | Written | — | — |
| 2 | Stockfish 18 and 19, in-process, MultiPV, stop, restart | Verified (C++ bridge) | engine_tests | On-device speed and memory not measured. The three nets add about 210 MB to the app |
| 2 | Rodent IV 0.33 with personality files | Verified (C++ bridge) | engine_tests | Rodent opening books not bundled |
| 2 | Komodo Dragon 3.3 | Unavailable | — | Proprietary; no iOS build or licence |
| 2 | Engine manager, per-engine settings, benchmarks | Written | — | Benchmark numbers are measured on the device when run |
| 3 | Maia 1100–1900 (Lichess ratings) | Verified | lc0 comparison, maia_tests | 600–1000 and 2000–2600 unavailable: no models exist. CPU inference, no Core ML |
| 3 | 12 personalities and 10 style parameters | Limited | maia_tests check the direction of aggressiveness, king safety, move diversity and tactical-awareness blending | Hand-set, not fitted to human games; the other six parameters are not direction-tested |
| 3 | Human-move probabilities next to engine lines | Written | — | — |
| 4–5 | Physical board: corner detection, homography, grid alignment, move detection by change scores | Limited | vision_tests on synthetic camera images | Needs the start position (or a known position) to begin; cannot read an arbitrary position. Accuracy on real boards unmeasured |
| 4–5 | 13-class photo piece classifier | Unavailable | — | No dataset; training script written, not run |
| 6 | Digital board: locate board in screenshot, orientation, templates, learning | Limited | vision_tests + synthetic evaluation | Needs one start-position screenshot per board style. Real app screenshots unmeasured |
| 6 | Screenshot / photo import to a position | Written | — | Uses the same recogniser; the user confirms or edits the position |
| 6 | Video import to a game (including iOS Screen Recording videos) | Written | — | Uses a board profile, or learns the pieces from the video's first steady start position (orientation detected by piece brightness; 32/32 on synthetic boards) |
| 6 | Screen capture (ReplayKit broadcast extension) | Written | — | **Recording only.** Needs an App Group in the signing profile (the configured one or any group the profile grants). Without one, the screen offers iOS Screen Recording + video import |
| 7 | Session policy | Verified (C++) | analysis_tests | See the table below |
| 7 | Display modes Normal, Professional, Board, Presentation, Training | Written | — | Camera and Recording are separate screens (Live tab), not display modes |
| 7 | Offline play vs AI, engine vs engine, two players on one device, clocks | Written | — | — |
| 8 | Polyglot read, build from PGN, weighted and dynamic selection | Verified (C++) | analysis_tests, published vectors | No default book is shipped |
| 8 | ECO names, transpositions, book-move marking | Verified (C++) | analysis_tests | — |
| 9 | Game review: classes, accuracy, critical moments, graph | Verified (C++) | analysis_tests | Definitions: `Documentation/GAME_REVIEW.md` |
| 9 | Exercises from your mistakes, hints, player profile, coach | Verified (C++) / Written (UI) | analysis_tests | Explanations only reference engine lines |
| 9 | Guess-the-move and opening practice | Written | — | — |
| 10 | Performance profiles, thermal and low-power throttling | Written | — | Not measured on a device |
| 11 | XCUITest suite (5 tests), Swift unit tests (18) | Verified | CI | Simulator only |
| 11 | Dependency and licence audit | Done | `THIRD_PARTY_LICENSES.md`, provenance files | — |
| 12 | CI workflow: tests, unsigned IPA, signed IPA from secrets | Verified (unsigned) | CI | Signed path not exercised yet |

## Session policy (fair play)

| Session | Live engine / human-move output during the game | After the game |
|---|---|---|
| Offline vs AI, engine vs engine, analysis board, training | Yes | Yes |
| Physical board — assisted training | Yes, with a permanent "ASSISTED" label | Yes |
| Two players on one device | No | Yes |
| Physical board — recording only | No | Yes |
| Screen capture of another app | No (recording only) | Yes |
| Imported screenshot or video | Yes (it is a review of existing material) | Yes |

The app does not draw over other apps, does not make moves in other apps, and has no
hidden or disguised modes. The policy lives in one function (`capabilitiesFor` in
`live.cpp`). The play, camera and screen-capture screens ask it before showing any
analysis; the Analyze tab is always an analysis-board session. A screenshot or video the
user imports is treated as existing material to review; the app cannot tell whether it
comes from a game that is still being played.

## Known limitations

1. Nothing has run on a physical device; speed, memory and heat are unknown.
2. Physical-board tracking starts from a known position and follows moves; it does not
   recognise pieces in a photo. Fast hand movements, pieces knocked over and poor light
   will cause missed or ambiguous moves (the app asks the user in those cases).
3. Digital recognition works with flat 2-D boards whose start position was captured
   once. 3-D boards, piece sets that change mid-game and heavy overlays are not handled.
4. Promotion seen only as a changed square pair is assumed to be a queen and flagged.
5. Maia covers 1100–1900 Lichess only.
6. Stockfish networks make the app large (about 210 MB for the nets alone).
7. GPL-3.0 applies to the whole app (see `THIRD_PARTY_LICENSES.md`).
8. No default Polyglot book is shipped.

## Next steps

1. Download the unsigned IPA from the latest workflow run and re-sign it, or add the
   signing secrets so the workflow produces a signed IPA (see `README.md`).
2. On a device: run the engine benchmarks, play against each engine, try the camera on a
   real board, and capture a game from another app.
3. Collect a licensed photo dataset and train the piece classifier.

## Play vs AI analysis overlay (default on)

- Arrows (best lines from an engine that is not one of the players), evaluation bar, Maia human-move percentages and engine lines are shown from the first move in games against the computer. One toggle hides them; the choice is stored (Settings › Board › "Analysis overlay on in Play vs AI").
- Policy unchanged: the overlay exists only on the app's own board and only where `capabilitiesFor` allows live analysis. Two-person games and recording sessions never show it.
- Status: compiled and UI-tested only if the latest CI run says so; not tried on a device.
