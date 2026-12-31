#!/usr/bin/env bash
# Offline test of the chat's "... is typing..." line (src/cl_dll/vgui2/chat_typing_text.h) with ASan/UBSan: its dots, with
# the texts of all languages. Needs g++ and iconv.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
g++ -std=c++17 -Wall -Wextra -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all \
  -I"$ROOT/src/cl_dll/vgui2" -o "$T/typing_test" "$ROOT/tests/chat_typing/typing_test.cpp"
# <language> TAB <token> TAB <text>, UTF-8
for f in "$ROOT"/gamedir/syndicate/ui/resource/language/chat_*.txt; do
  l=${f##*/chat_}
  iconv -f UTF-16 -t UTF-8 "$f" | sed -n "s/^\"chat_typing_\([a-z]*\)\"[[:space:]]*\"\(.*\)\"[[:space:]]*\$/${l%.txt}\t\1\t\2/p"
done > "$T/texts.txt"
LC_ALL=C.UTF-8 "$T/typing_test" "$T/texts.txt"
