#!/usr/bin/env bash
# Offline test of the BSP leaf search (src/dlls/bsp_leafs.cpp, used by entity_leafs.cpp for entities that are in more
# leaves than the engine keeps), with ASan/UBSan: made up trees against a plain search over all leaves, a compiled map
# against the engine's rules written again, and truncated, damaged and looping files. Needs g++.
#   tests/bsp_leafs/run_test.sh [map.bsp ...]
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
g++ -std=c++17 -Wall -Wextra -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -I"$ROOT/src/dlls" \
  -o "$T/bsp_leafs_test" "$ROOT/tests/bsp_leafs/bsp_leafs_test.cpp" "$ROOT/src/dlls/bsp_leafs.cpp"
"$T/bsp_leafs_test" "$ROOT/tests/static_props_light/texlight/co_texlight_test.bsp" "$@"
