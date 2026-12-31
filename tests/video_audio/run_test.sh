#!/usr/bin/env bash
# Offline test of the videos' sound outputs (src/cl_dll/video/video_audio.cpp) and of the movie screens' sound that uses
# them (src/cl_dll/worldscreen/worldscreen_video.cpp): the real files on a stub engine and a fake SDL2
# (video_audio_test.cpp), with slow, failing, lost and stuck sound devices, map changes and quits while one is being
# opened. Once with ThreadSanitizer, once with AddressSanitizer / UndefinedBehaviorSanitizer. Needs gcc/g++.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
CL=$ROOT/src/cl_dll
INC="-I$ROOT/external/libogg/include -I$ROOT/external/libtheora/include -I$ROOT/external/stb_vorbis"
# a copy, so that its "hud.h" and "cl_util.h" are the stubs
mkdir -p "$T/src/worldscreen" "$T/src/video"
cp "$CL"/worldscreen/worldscreen_video.{cpp,h} "$CL"/worldscreen/worldscreen{,_gl}.h "$T/src/worldscreen/"
cp "$CL"/video/video_{audio,decoder}.{cpp,h} "$T/src/video/"
build() { # build <name> <flags...>
  local out=$T/$1; shift; mkdir -p "$out"
  local objs=() c o
  for c in "$ROOT"/external/libogg/src/{bitwise,framing}.c \
           "$ROOT"/external/libtheora/lib/{bitpack,decinfo,decode,dequant,fragment,huffdec,idct,info,internal,quant,state}.c \
           "$CL"/video/stb_vorbis_impl.c; do
    o="$out/$(basename "$c" .c).o"
    gcc -std=gnu99 -w -g -O1 "$@" $INC -c "$c" -o "$o"
    objs+=("$o")
  done
  # -rdynamic: video_audio.cpp looks the SDL functions up by name (dlsym) and finds the test's
  g++ -std=c++17 -Wall -Wextra -Wno-unused-parameter -g -O1 "$@" $INC -rdynamic \
    -I"$ROOT/tests/video_audio/stub" -I"$T/src" -I"$T/src/worldscreen" -I"$CL/video" -I"$ROOT/src/game_shared" \
    -o "$out/test" "$ROOT/tests/video_audio/video_audio_test.cpp" "$T"/src/worldscreen/worldscreen_video.cpp \
    "$T"/src/video/video_{audio,decoder}.cpp "${objs[@]}" -ldl -pthread
}
build tsan -fsanitize=thread -fno-sanitize-recover=all
build asan -fsanitize=address,undefined -fno-sanitize-recover=all
# ThreadSanitizer's fixed memory layout and a kernel with much address randomization don't go together
PLAIN=(setarch -R); "${PLAIN[@]}" true 2>/dev/null || PLAIN=()
for s in tsan asan; do
  echo "== $s"
  TSAN_OPTIONS=halt_on_error=1 timeout 300 ${PLAIN[@]+"${PLAIN[@]}"} "$T/$s/test" "$ROOT/sdk/examples/video/sbo_sample.ogv" "$ROOT/tests/video/data/sbo_test_silent.ogv"
done
