#!/usr/bin/env bash
# Offline test of the shared clicks on world screens (src/cl_dll/worldscreen/worldscreen_clicks.h, the limits in
# src/game_shared/vgui_screen_shared.h) with ASan/UBSan: 2 to 16 players with different delays click on one screen while
# the map changes it, clicks are refused, players join and rounds start; at the end everybody must have the same picture.
# The same runs with a part of the reconciliation switched off must fail, else the test shows nothing.
# Needs g++.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
g++ -std=c++17 -Wall -Wextra -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all \
  -I"$ROOT/src/game_shared" -I"$ROOT/src/cl_dll/worldscreen" -o "$T/clicks_test" "$ROOT/tests/worldscreen_clicks/clicks_test.cpp"
"$T/clicks_test"
for off in --without-replay --without-numbers --without-reset; do
  rc=0; "$T/clicks_test" "$off" > "$T/off.log" 2>&1 || rc=$?
  if [ "$rc" != 1 ]; then
    echo "FAIL: the test does not notice $off (exit code $rc)"; cat "$T/off.log"; exit 1
  fi
  echo "OK: $off is noticed: $(tail -1 "$T/off.log")"
done
