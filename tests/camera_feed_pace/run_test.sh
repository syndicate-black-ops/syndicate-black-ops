#!/usr/bin/env bash
# point_camera: when the client draws a camera's next picture, and the way of a camera that the server moves
# (src/cl_dll/camera_feed_pace.h). Needs g++.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
g++ -std=c++17 -Wall -Wextra -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all \
  -I"$ROOT/src/cl_dll" -o "$T/camera_feed_pace_test" "$ROOT/tests/camera_feed_pace/camera_feed_pace_test.cpp"
"$T/camera_feed_pace_test"
