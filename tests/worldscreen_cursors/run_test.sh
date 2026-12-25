#!/usr/bin/env bash
# Offline test of the other players' arrows on world screens (src/cl_dll/worldscreen/worldscreen_cursors.h) with
# ASan/UBSan: how far an arrow is off with the rounded origin and angles the server sends, the height of the eyes in a
# duck, the arrow cut off at a screen's edges, and the arrow's picture as it is shipped.
# Needs g++.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
PICTURE="$ROOT/gamedir/syndicate/ui/gfx/vgui/worldscreen_cursor.tga"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
g++ -std=c++17 -Wall -Wextra -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all \
  -I"$ROOT/src/cl_dll/worldscreen" -o "$T/cursors_test" "$ROOT/tests/worldscreen_cursors/cursors_test.cpp"
"$T/cursors_test" "$PICTURE"
