#!/usr/bin/env bash
# env_static: how fast a joining player gets the props of the map (docs/ENV_STATIC.md "Sending"). The real send queue and
# sender (src/dlls/client_sendqueue.cpp, src/dlls/env_static.cpp) on a small stand-in for the engine
# (static_props_pace_test.cpp), with AddressSanitizer and UndefinedBehaviorSanitizer, 32-bit like the game. Needs
# g++-multilib.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
D=$ROOT/src/dlls
# the two files are taken as they are: only what the test calls is linked
g++ -m32 -std=c++17 -w -fpermissive -g -O1 -fno-strict-aliasing -fsanitize=address,undefined -fno-sanitize=vptr \
  -fno-sanitize-recover=all -DVALVE_DLL -DCLIENT_WEAPONS -Dstricmp=strcasecmp -D_strnicmp=strncasecmp \
  -Dstrnicmp=strncasecmp -I"$D" -I"$ROOT/src/engine" -I"$ROOT/src/common" -I"$ROOT/src/pm_shared" \
  -I"$ROOT/src/game_shared" -no-pie -Wl,--unresolved-symbols=ignore-all -o "$T/static_props_pace_test" \
  "$ROOT/tests/static_props_pace/static_props_pace_test.cpp" "$D/client_sendqueue.cpp"
timeout 300 "$T/static_props_pace_test"
