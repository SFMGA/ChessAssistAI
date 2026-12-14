#!/usr/bin/env bash
# Local Mac equivalent of the CI "build-test" job, without the IPA step:
#   C++ tests -> Stockfish nets -> engine tests -> ChessEngines.xcframework ->
#   Swift package tests -> Xcode project -> simulator build.
# Needs macOS with Xcode 16+, CMake 3.20+, Python 3 and XcodeGen (brew install xcodegen).
#
#   Scripts/build_ios.sh                    everything
#   SKIP_TESTS=1 Scripts/build_ios.sh       only nets, engines, project and simulator build
#   REBUILD_ENGINES=1 Scripts/build_ios.sh  rebuild the xcframework even if it exists
# For a signed IPA afterwards: TEAM_ID=... Scripts/archive_and_export.sh
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT="$(pwd)"

for tool in xcodebuild xcodegen cmake python3 swift; do
  command -v "$tool" >/dev/null 2>&1 || { echo "Missing tool: $tool" >&2; exit 1; }
done

if [ "${SKIP_TESTS:-0}" != 1 ]; then
  echo "== C++ core tests"
  bash Scripts/test_core.sh
fi

echo "== Stockfish networks"
bash Scripts/fetch_nets.sh

if [ "${SKIP_TESTS:-0}" != 1 ]; then
  echo "== Engine tests (native)"
  bash Scripts/test_engines_native.sh
fi

if [ "${REBUILD_ENGINES:-0}" = 1 ] || [ ! -d Packages/EngineKit/Frameworks/ChessEngines.xcframework ]; then
  echo "== ChessEngines.xcframework"
  bash Scripts/build_engines.sh
fi

if [ "${SKIP_TESTS:-0}" != 1 ]; then
  echo "== Swift package tests"
  (cd Packages/ChessCore && swift test)
  (cd Packages/EngineKit && CHESS_NETS_DIR="$ROOT/Resources/Nets" RODENT_HOME="$ROOT/Resources/Rodent" swift test)
fi

echo "== Xcode project"
xcodegen generate

echo "== Simulator build"
mkdir -p build
xcodebuild build \
  -project ChessAssistAI.xcodeproj \
  -scheme ChessAssistAI \
  -destination 'generic/platform=iOS Simulator' \
  -configuration Debug \
  CODE_SIGNING_ALLOWED=NO | tee build/simulator-build.log
echo "Done. Open ChessAssistAI.xcodeproj, set your team under Signing & Capabilities, and run."
