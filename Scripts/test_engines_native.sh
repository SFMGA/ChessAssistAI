#!/usr/bin/env bash
# Builds the engine bridge for the host machine and runs engine_tests with the real nets.
# On Apple Silicon this exercises the same arm64 NEON code paths the iOS build uses.
set -euo pipefail
cd "$(dirname "$0")/.."
VENDOR="$(pwd)/build/vendor"
python3 Engines/scripts/fetch_engines.py "$VENDOR"
ARCH="${CA_ENGINE_ARCH:-}"
if [ -z "$ARCH" ]; then
  case "$(uname -m)" in
    arm64|aarch64) ARCH=arm64 ;;
    *) ARCH=x86-64-sse41 ;;
  esac
fi
cmake -S Engines -B build/engines-native -DCMAKE_BUILD_TYPE=Release -DCA_VENDOR_DIR="$VENDOR" -DCA_ENGINE_ARCH="$ARCH"
JOBS="$(sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo 2)"
cmake --build build/engines-native --parallel "$JOBS"
./build/engines-native/engine_tests "$(pwd)/Resources/Nets" "$(pwd)/Resources/Rodent"
