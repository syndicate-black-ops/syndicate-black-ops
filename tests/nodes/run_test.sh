#!/usr/bin/env bash
# Offline test of the node graph files, maps/graphs/<map>.nod (src/dlls/nodes.cpp), with ASan/UBSan: the 16 bytes that
# name the BSP, old files, files in the addon and downloads folders, files cut off at every length, hostile and randomly
# changed files, saving, the stored routes. 32-bit like the game, so real files can be given; they must load. Needs
# g++-multilib.
#   tests/nodes/run_test.sh [file.nod ...]
# NODES_MUTATIONS: number of changed files (default 5000). NODES_LARGE=1: also graphs of 942 and 1,024 nodes (minutes).
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
D=$ROOT/src/dlls
# nodes.cpp is taken as it is, with the monster classes whose code is not there: only what the test calls is linked
g++ -m32 -std=c++17 -w -fpermissive -g -O1 -fno-strict-aliasing -fsanitize=address,undefined -fno-sanitize=vptr \
  -fno-sanitize-recover=all -DVALVE_DLL -DCLIENT_WEAPONS -Dstricmp=strcasecmp -D_strnicmp=strncasecmp \
  -Dstrnicmp=strncasecmp -I"$D" -I"$ROOT/src/engine" -I"$ROOT/src/common" -I"$ROOT/src/pm_shared" \
  -I"$ROOT/src/game_shared" -no-pie -Wl,--unresolved-symbols=ignore-all -o "$T/nodes_test" \
  "$ROOT/tests/nodes/nodes_test.cpp" -x c++ -DMAP_COMPAT_FUZZ "$D/map_compat.cpp"
mkdir "$T/game"
# the many file sizes fill the 32-bit address space if ASan keeps the usual 256 MB of freed memory
ASAN_OPTIONS=quarantine_size_mb=16 timeout 1100 "$T/nodes_test" "$T/game" "${NODES_MUTATIONS:-5000}" "$@"
