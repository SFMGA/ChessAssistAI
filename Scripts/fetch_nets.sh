#!/usr/bin/env bash
# Downloads the official Stockfish NNUE networks into Resources/Nets and verifies each
# file's SHA-256 against the hash in its name (Stockfish names nets nn-<sha256[:12]>.nnue).
# Sources, tried in order: the official networks repository on GitHub, then the Stockfish
# testing server (the same two locations Stockfish's own scripts/net.sh uses).
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p Resources/Nets

sha12() {
  if command -v shasum >/dev/null 2>&1; then shasum -a 256 "$1" | cut -c1-12; else sha256sum "$1" | cut -c1-12; fi
}

for net in nn-c288c895ea92.nnue nn-37f18f62d772.nnue nn-1a298aa575a0.nnue; do
  target="Resources/Nets/$net"
  if [ -f "$target" ] && [ "nn-$(sha12 "$target").nnue" = "$net" ]; then
    echo "$net: present"
    continue
  fi
  ok=0
  for url in "https://github.com/official-stockfish/networks/raw/master/$net" \
             "https://tests.stockfishchess.org/api/nn/$net"; do
    rm -f "$target.part"
    if curl -fL --retry 3 -o "$target.part" "$url" && [ "nn-$(sha12 "$target.part").nnue" = "$net" ]; then
      ok=1
      break
    fi
    echo "$net: download from $url failed or hash did not match" >&2
  done
  if [ "$ok" != 1 ]; then
    rm -f "$target.part"
    echo "$net: could not be fetched with a matching hash" >&2
    exit 1
  fi
  mv "$target.part" "$target"
  echo "$net: downloaded and verified"
done
