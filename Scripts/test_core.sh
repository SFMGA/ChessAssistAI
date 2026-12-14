#!/usr/bin/env bash
# Builds the C++ rules core and runs its tests (perft included). Works on macOS and Linux.
set -euo pipefail
cd "$(dirname "$0")/../Packages/ChessCore"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel "$(sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo 2)"
./build/chesscore_tests "$@"
./build/maia_tests ../../Resources/Maia
./build/analysis_tests ../../Resources/Openings/eco.tsv
./build/vision_tests
