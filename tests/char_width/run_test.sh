#!/usr/bin/env bash
# Offline test of the width of characters the font doesn't have (src/cl_dll/vgui2/sbo_char_width.h) with ASan/UBSan, with
# the widths both engines gave for the chat's font. Needs g++.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
g++ -std=c++17 -Wall -Wextra -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all \
  -I"$ROOT/src/cl_dll/vgui2" -o "$T/char_width_test" "$ROOT/tests/char_width/char_width_test.cpp"
LC_ALL=C.UTF-8 "$T/char_width_test"
