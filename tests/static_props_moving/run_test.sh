#!/usr/bin/env bash
# env_static animated props (docs/ENV_STATIC.md "How the props are drawn"): builds src/cl_dll/static_props_moving.cpp and
# static_props_studio.cpp alone, without the SDK, with AddressSanitizer and UndefinedBehaviorSanitizer, and compares what
# they draw with the triangle commands of the model: random models and the ones given (run_test.sh [model.mdl...]).
# Needs g++.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
g++ -std=c++17 -Wall -Wextra -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all \
  -I"$ROOT/src/cl_dll" -I"$ROOT/src/engine" -I"$ROOT/src/common" -o "$T/static_props_moving_test" \
  "$ROOT/tests/static_props_moving/static_props_moving_test.cpp" "$ROOT/src/cl_dll/static_props_moving.cpp" \
  "$ROOT/src/cl_dll/static_props_studio.cpp"
timeout 300 "$T/static_props_moving_test" "$ROOT"/tests/fullbright_map/model/models/sbotest/*.mdl "$@"
