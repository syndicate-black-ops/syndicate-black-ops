#!/usr/bin/env bash
# Offline test of what an env_static gives to the engine's list of visible entities (src/cl_dll/static_props.cpp
# StaticProps_CreateEntities, docs/ENV_STATIC.md "Drawing") with ASan/UBSan: cuts the function and the structures it uses out
# of the client's source and runs them against a list with the engine's 512 places
# (tests/static_props_list/static_props_list_test.cpp). Needs g++.
#   tests/static_props_list/run_test.sh [path/to/static_props.cpp]
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
SRC=${1:-$ROOT/src/cl_dll/static_props.cpp}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT

iconv -f latin1 -t utf8 "$SRC" | tr -d '\r' > "$T/static_props.cpp"
awk '/^struct client_static_model_t/{p=1} /^#ifdef|^static void StaticProps_Clear/{p=0} p{print}' "$T/static_props.cpp" \
  > "$T/static_props_structs.inc"
awk '/^void StaticProps_CreateEntities/{p=1} p{print} p&&/^}/{p=0}' "$T/static_props.cpp" > "$T/static_props_list.inc"
grep -q '^static client_static_prop_t s_Props' "$T/static_props_structs.inc" && [ -s "$T/static_props_list.inc" ] \
  || { echo "could not cut StaticProps_CreateEntities out of static_props.cpp" >&2; exit 1; }

g++ -std=c++17 -Wall -Wextra -Wno-unused-variable -g -O1 \
  -fsanitize=address,undefined -fno-sanitize-recover=all \
  -I"$T" -I"$ROOT/src/common" -I"$ROOT/src/pm_shared" -I"$ROOT/src/engine" -I"$ROOT/src/game_shared" -I"$ROOT/src/cl_dll" \
  -o "$T/static_props_list_test" "$ROOT/tests/static_props_list/static_props_list_test.cpp"
timeout 60 "$T/static_props_list_test"
