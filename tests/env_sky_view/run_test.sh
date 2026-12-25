#!/usr/bin/env bash
# Offline test of the 3D sky's passes (src/cl_dll/view.cpp, docs/ENV_SKY.md "How it works") with ASan/UBSan: cuts the
# env_sky part (the sky entities, the play area moved out of the sky, V_SkyViewStart / V_SkyViewDone; tri.cpp: the end of
# a view's entities) out of the client's source and runs it on a stub engine (tests/env_sky_view/env_sky_view_test.cpp)
# that calls it in the engine's order: the packet entities, HUD_CreateEntities, the temp entities, then the views of the
# frame, each with its beams at the end. Needs g++.
#   tests/env_sky_view/run_test.sh [path/to/view.cpp [path/to/tri.cpp]]
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
SRC=${1:-$ROOT/src/cl_dll/view.cpp}
TRI=${2:-$ROOT/src/cl_dll/tri.cpp}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT

# the source is Latin-1 with CRLF
iconv -f latin1 -t utf8 "$SRC" | tr -d '\r' \
  | awk '/^#define ENVSKY_MAX_ENTITIES/{p=1} p{print} /^static bool V_SkyViewDone/{e=1} e&&/^}/{p=e=0}' > "$T/env_sky_view.inc"
[ "$(grep -c '^static \(void V_SkyViewStart\|bool V_SkyViewDone\)' "$T/env_sky_view.inc")" = 2 ] \
  || { echo "could not cut the env_sky part out of view.cpp" >&2; exit 1; }

# from the sky pass's branch to the call that puts the sky room's entities back
iconv -f latin1 -t utf8 "$TRI" | tr -d '\r' \
  | awk '/^void DLLEXPORT HUD_DrawTransparentTriangles/{f=1} f&&/^\tif \( gHUD.m_bSkyDrawPass \)/{p=1} p{print} p&&/EnvSky_ShowEntities/{exit}' > "$T/env_sky_tri.inc"
grep -q 'EnvSky_ShowEntities' "$T/env_sky_tri.inc" || { echo "could not cut the env_sky part out of tri.cpp" >&2; exit 1; }

g++ -std=c++17 -Wall -Wextra -Wno-unused-parameter -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all \
  -I"$T" -I"$ROOT/src/common" -I"$ROOT/src/pm_shared" -I"$ROOT/src/engine" \
  -o "$T/env_sky_view_test" "$ROOT/tests/env_sky_view/env_sky_view_test.cpp"
timeout 60 "$T/env_sky_view_test"
