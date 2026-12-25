#!/usr/bin/env bash
# Offline test of the default keys an existing config.cfg gets once (src/cl_dll/vgui2/sbo_default_keys.h,
# docs/DEFAULT_BINDS.md) with ASan/UBSan: which keys are set for which binds. Needs g++.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
g++ -std=c++17 -Wall -Wextra -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all \
  -I"$ROOT/src/cl_dll/vgui2" -o "$T/keys_test" "$ROOT/tests/default_keys/keys_test.cpp"
"$T/keys_test" "$ROOT/gamedir/syndicate/default.cfg"
