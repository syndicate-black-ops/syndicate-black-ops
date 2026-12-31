#!/usr/bin/env bash
# Offline test of the map's flame and smoke emitters (src/cl_dll/particules.cpp) with ASan/UBSan on a stub engine
# (tests/particle_emitters/stub/): an emitter with a life of 0 (map key iHauteur) draws nothing and does not divide by
# zero. The real source file is compiled from a copy so its "hud.h" / "cl_util.h" resolve to the stubs. Needs g++.
#   tests/particle_emitters/run_test.sh [path/to/particules.cpp]
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
SRC=${1:-$ROOT/src/cl_dll/particules.cpp}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cp "$SRC" "$T/particules.cpp"
cp "$ROOT/src/cl_dll/particules.h" "$ROOT/src/cl_dll/mirror.h" "$ROOT/src/cl_dll/util_vector.h" "$T/"
cp "$ROOT/tests/particle_emitters/stub/"*.h "$T/"
g++ -std=c++17 -Wall -Wextra -Wno-unused-parameter -Wno-unused-variable -Wno-deprecated-copy \
  -Wno-delete-non-virtual-dtor -g -O1 \
  -fsanitize=address,undefined -fno-sanitize-recover=all \
  -I"$T" -I"$ROOT/src/common" -I"$ROOT/src/pm_shared" -I"$ROOT/src/game_shared" -I"$ROOT/src/engine" \
  -o "$T/particle_emitters_test" "$ROOT/tests/particle_emitters/particle_emitters_test.cpp" "$T/particules.cpp"
timeout 60 "$T/particle_emitters_test"
