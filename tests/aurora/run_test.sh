#!/usr/bin/env bash
# Offline test of the Aurora runtime (src/cl_dll/aurora/particlesys.cpp, particlemgr.cpp) with ASan/UBSan, built
# with the particle editor's engine shim (tools/aurora-editor/core): the top-level "attachment" and "lifetime" of
# XashXT / PrimeXT scripts as defaults (docs/AURORA.md "XashXT and PrimeXT scripts"), and the systems in the sky room of
# a 3D sky (docs/ENV_SKY.md), func_particlevolume, and "facepitch" / "faceyaw". Needs g++.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
CORE="$ROOT/tools/aurora-editor/core"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
sh "$CORE/build.sh" stage "$ROOT" "$T/stage"
for t in script_keys_test sky_pass_test volume_test face_test; do
  g++ -std=c++14 -g -O1 -Wall -Wno-unused-function -Wno-class-memaccess -Wno-sign-compare \
    -fsanitize=address,undefined -fno-sanitize-recover=all -I"$CORE/include" -I"$T/stage" \
    "$T"/stage/particlesys.cpp "$T"/stage/particlevolume.cpp "$T"/stage/particlemgr.cpp "$T"/stage/parsemsg.cpp "$CORE/shim.cpp" \
    "$ROOT/tests/aurora/$t.cpp" -o "$T/$t" -lm
  "$T/$t"
done
