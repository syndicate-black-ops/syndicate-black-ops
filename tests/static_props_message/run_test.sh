#!/usr/bin/env bash
# env_static: the props of the "StaticProp" message (src/game_shared/static_props_shared.h) from the server to the client
# and back to the same values (static_props_message_test.cpp), with AddressSanitizer and UndefinedBehaviorSanitizer.
# Needs g++.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
# no ulimit -v: AddressSanitizer reserves terabytes of address space
g++ -std=c++17 -Wall -Wextra -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all \
  -I"$ROOT/src/game_shared" -o "$T/static_props_message_test" "$ROOT/tests/static_props_message/static_props_message_test.cpp"
timeout 300 "$T/static_props_message_test"
