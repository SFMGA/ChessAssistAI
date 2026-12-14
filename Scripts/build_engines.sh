#!/usr/bin/env bash
# Fetches and patches Stockfish 18, Stockfish 19 and Rodent IV, builds them for iOS,
# the iOS Simulator (arm64) and macOS (arm64), and packages
# Packages/EngineKit/Frameworks/ChessEngines.xcframework.
# Needs macOS with Xcode, CMake 3.20+ and Python 3.
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT="$(pwd)"
BUILD="$ROOT/build/engines"
VENDOR="$ROOT/build/vendor"
OUT="$ROOT/Packages/EngineKit/Frameworks/ChessEngines.xcframework"
JOBS="$(sysctl -n hw.ncpu 2>/dev/null || echo 4)"

python3 Engines/scripts/fetch_engines.py "$VENDOR"

build_slice() {
  local name="$1"; shift
  local dir="$BUILD/$name"
  cmake -S Engines -B "$dir" -DCMAKE_BUILD_TYPE=Release -DCA_VENDOR_DIR="$VENDOR" -DCA_BUILD_ENGINE_TESTS=OFF "$@"
  cmake --build "$dir" --target chessengines --parallel "$JOBS"
}

build_slice ios -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=17.0 -DCA_ENGINE_ARCH=arm64
build_slice sim -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=17.0 -DCA_ENGINE_ARCH=arm64
build_slice macos -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0 -DCA_ENGINE_ARCH=arm64

HEADERS="$BUILD/headers"
rm -rf "$HEADERS" "$OUT"
mkdir -p "$HEADERS"
cp Engines/include/chess_engines.h "$HEADERS/"
cat > "$HEADERS/module.modulemap" <<'EOF'
module ChessEngines {
    header "chess_engines.h"
    export *
}
EOF

xcodebuild -create-xcframework \
  -library "$BUILD/ios/libchessengines.a" -headers "$HEADERS" \
  -library "$BUILD/sim/libchessengines.a" -headers "$HEADERS" \
  -library "$BUILD/macos/libchessengines.a" -headers "$HEADERS" \
  -output "$OUT"
echo "Wrote $OUT"
