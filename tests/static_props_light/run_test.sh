#!/usr/bin/env bash
# env_static baked vertex light test (docs/ENV_STATIC.md "Baked light"): builds the client's maps/<map>.vlt reader
# (src/cl_dll/static_props_light_file.cpp) alone, without the SDK, with AddressSanitizer and
# UndefinedBehaviorSanitizer, and feeds it valid, truncated, mismatching and hostile files
# (tests/static_props_light/static_props_light_test.cpp). Builds the drawing rules of the props' meshes
# (src/cl_dll/static_props_studio.cpp) the same way and checks them (static_props_studio_test.cpp), and that the client
# draws a model's meshes in the order the bake lights them (test_mesh_walk.py). Checks the bake's texture lights
# (tests/static_props_light/texlight/test_texlight.py). With a compiled map that has env_static props (run_test.sh <map.bsp>
# <gamedir>...), also bakes it with scripts/bake_prop_lighting.py and reads the file back. Needs g++.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
# no ulimit -v: AddressSanitizer reserves terabytes of address space
g++ -std=c++17 -Wall -Wextra -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all \
  -I"$ROOT/src/cl_dll" -o "$T/static_props_light_test" \
  "$ROOT/tests/static_props_light/static_props_light_test.cpp" "$ROOT/src/cl_dll/static_props_light_file.cpp"
g++ -std=c++17 -Wall -Wextra -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all \
  -I"$ROOT/src/cl_dll" -I"$ROOT/src/engine" -I"$ROOT/src/common" -o "$T/static_props_studio_test" \
  "$ROOT/tests/static_props_light/static_props_studio_test.cpp" "$ROOT/src/cl_dll/static_props_studio.cpp"
timeout 300 "$T/static_props_studio_test"
timeout 300 python3 "$ROOT/tests/static_props_light/test_mesh_walk.py" "$T/static_props_studio_test" "$T" \
  "$ROOT"/tests/fullbright_map/model/models/sbotest/*.mdl
# texture lights (no compiler needed: tests/static_props_light/texlight/co_texlight_test.bsp is the compiled map);
# with a gamedir (the second argument), also the full bake of its two props
timeout 900 python3 "$ROOT/tests/static_props_light/texlight/test_texlight.py" ${2:+"$2"}
if [ $# -ge 2 ]; then
  bsp=$1; shift
  args=(); for g in "$@"; do args+=(--gamedir "$g"); done
  timeout 1200 python3 "$ROOT/scripts/bake_prop_lighting.py" "$bsp" "${args[@]}" -o "$T/out.vlt"
  timeout 300 "$T/static_props_light_test" "$T/out.vlt" "$bsp"
else
  timeout 300 "$T/static_props_light_test"
fi
