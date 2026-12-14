# Chess Assist AI

Native iOS/iPadOS chess app (iOS 17+, SwiftUI + C++17): play against Stockfish 18/19,
Rodent IV or human-like Maia opponents with personalities; analyse positions; follow a
game on a physical board with the camera; read positions from screenshots and videos;
record games from other apps by screen capture (recording only); review games with
classified moves, accuracy, exercises and a coach. Everything runs on the device.

**State:** everything builds and passes its tests on GitHub Actions (C++ core, engines,
Swift packages, 5 UI tests on the simulator) and the workflow produces an unsigned IPA.
Nothing has run on a physical device yet. Read `DEVELOPMENT_STATUS.md` for details.

## Layout

```
App/                       SwiftUI app (Home, Live, Play, Analyze, More tabs)
BroadcastExtension/        ReplayKit broadcast upload extension (screen capture, recording only)
UITests/                   XCUITest suite
Packages/ChessCore/        Swift package + C++17 core
  Sources/CChessCore/      rules, Maia inference, human engine, Polyglot, ECO, UCI parsing,
                           review, vision, live synchroniser, session policy (C API in include/)
  Sources/ChessCore/       Swift wrappers
  Tests/                   XCTest + C++ tests (CMake)
Packages/EngineKit/        Swift package around ChessEngines.xcframework (in-process UCI engines)
Engines/                   engine bridge, CMake build, fetch-and-patch script, engine tests
Resources/                 Maia weights, Rodent personalities, ECO table (Stockfish nets are downloaded)
Scripts/                   build, test, IPA scripts; Scripts/ml/ for ML and measurement scripts
Documentation/             game review definitions, ML pipeline
.github/workflows/ios.yml  CI: all tests, unsigned IPA, signed IPA when secrets are set
project.yml                XcodeGen spec
```

## Build the IPA on GitHub (no Mac needed)

1. Create a GitHub repository and push this folder to it (keep `.github/` and the
   executable bits; `git add . && git commit && git push` does both).
2. The **iOS** workflow starts on every push. Open the Actions tab to follow it.
3. When it finishes, download the **ChessAssistAI-unsigned-ipa** artifact. An unsigned
   IPA cannot be installed as is: re-sign it (for example with your own certificate and
   provisioning profile) before installing.
4. For a signed IPA, add these repository secrets (Settings → Secrets and variables →
   Actions), then re-run the workflow; the **ChessAssistAI-signed-ipa** artifact appears:

   | Secret | Value |
   |---|---|
   | `BUILD_CERTIFICATE_BASE64` | `base64 -i cert.p12` of your Apple Development or Distribution certificate |
   | `P12_PASSWORD` | the .p12 password |
   | `APP_PROFILE_BASE64` | base64 of the provisioning profile for `com.example.chessassist.app` |
   | `EXTENSION_PROFILE_BASE64` | base64 of the profile for `com.example.chessassist.app.BroadcastExtension` |
   | `KEYCHAIN_PASSWORD` | any random string |
   | `TEAM_ID` | your 10-character team ID |
   | `EXPORT_METHOD` | optional: `development` (default), `ad-hoc`, `app-store-connect` |

   Both profiles need the App Group `group.com.example.chessassist`. To use your own
   identifiers, change `bundleIdPrefix`, the bundle IDs and the App Group in `project.yml`,
   the App Group in `App/Shared/AppGroup.swift`, and `APP_ID`/`EXT_ID` in
   `Scripts/archive_and_export.sh`.

Never commit certificates, profiles or passwords; `.gitignore` blocks the usual file types.

## Build on a Mac

Needs Xcode 16+, CMake 3.20+, Python 3 and `brew install xcodegen`.

```
Scripts/build_ios.sh                     # tests, nets, engines, project, simulator build
open ChessAssistAI.xcodeproj             # set your team, run on a device
TEAM_ID=ABCDE12345 Scripts/archive_and_export.sh   # signed IPA in build/export
```

## Tests without a Mac

The C++ core and engines build on Linux too:

```
Scripts/test_core.sh                     # rules (perft), Maia, books/ECO/review, vision
Scripts/fetch_nets.sh && Scripts/test_engines_native.sh   # Stockfish 18/19 and Rodent IV
```

## Fair play

Live engine and human-move output is shown only in sessions where it is fair: games
against the computer, analysis, training, and physical-board games the user marks as
assisted training (labelled "ASSISTED" on screen). Two-player games, physical-board
recordings and screen captures of other apps are recording only; analysis opens when the
game is over. Details: "Session policy" in `DEVELOPMENT_STATUS.md`.

## Licence

GPL-3.0 (`LICENSE`), because Stockfish, Rodent IV, the Maia weights and the lc0 tables are
GPL-3.0. See `THIRD_PARTY_LICENSES.md`, `MODEL_PROVENANCE.md`, `DATASET_PROVENANCE.md` and
`PRIVACY_POLICY.md`.
