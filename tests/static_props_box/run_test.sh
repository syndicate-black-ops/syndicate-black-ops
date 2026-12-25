#!/usr/bin/env bash
# Offline test of an env_static prop's box and of the draw distance measured to it (src/cl_dll/static_props.cpp
# StaticProps_UpdateBox, StaticProps_InDistance, StaticProps_PropInPVS, docs/ENV_STATIC.md "Draw distance") with ASan/UBSan: cuts the prop and model
# structures and these functions out of the client's source and runs them on models made in memory
# (tests/static_props_box/static_props_box_test.cpp). Needs g++.
#   tests/static_props_box/run_test.sh [path/to/static_props.cpp]
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
SRC=${1:-$ROOT/src/cl_dll/static_props.cpp}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT

iconv -f latin1 -t utf8 "$SRC" | tr -d '\r' \
  | awk '/^struct client_static_model_t/{p=1} p{print} /^static void StaticProps_UpdateBox/{e=1} e&&/^}/{p=e=0}' > "$T/static_props_box.inc"
iconv -f latin1 -t utf8 "$SRC" | tr -d '\r' \
  | awk '/^static (float StaticProps_BoxDistSq|void StaticProps_SkyEye|void StaticProps_EyeFor|bool StaticProps_InDistance)\(|^bool StaticProps_(Prop)?InPVS\(/{p=1} p{print} p&&/^}/{p=0}' \
  > "$T/static_props_distance.inc"
[ "$(grep -c '^static void StaticProps_UpdateBox\|^static model_t \*StaticProps_Model' "$T/static_props_box.inc")" = 2 ] \
  || { echo "could not cut the box code out of static_props.cpp" >&2; exit 1; }
[ "$(grep -cE '^(static|bool) ' "$T/static_props_distance.inc")" = 6 ] \
  || { echo "could not cut the draw distance and the PVS test out of static_props.cpp" >&2; exit 1; }

g++ -std=c++17 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-unused-variable -g -O1 \
  -fsanitize=address,undefined -fno-sanitize-recover=all \
  -I"$T" -I"$ROOT/src/common" -I"$ROOT/src/pm_shared" -I"$ROOT/src/engine" -I"$ROOT/src/game_shared" -I"$ROOT/src/cl_dll" \
  -o "$T/static_props_box_test" "$ROOT/tests/static_props_box/static_props_box_test.cpp"
timeout 60 "$T/static_props_box_test"
