#!/usr/bin/env bash
# Builds tests/updater/slhdsa_verify (the game's SLH-DSA check as a command) with the host's gcc / g++:
#   tests/updater/build_slhdsa_verify.sh <output file>
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=${1:?usage: build_slhdsa_verify.sh <output file>}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
S=$ROOT/external/slhdsa-c
for f in slh_dsa slh_sha2 sha2_256 sha2_512; do gcc -std=c99 -O2 -c "$S/$f.c" -o "$T/$f.o"; done
g++ -std=c++17 -O2 -I"$ROOT/src/cl_dll/updater" -I"$S" -I"$ROOT/src/cl_dll/vgui2" -o "$OUT" \
  "$ROOT/tests/updater/slhdsa_verify.cpp" "$ROOT/src/cl_dll/updater/updater_crypto.cpp" "$T"/*.o
