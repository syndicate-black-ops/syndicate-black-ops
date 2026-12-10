#!/usr/bin/env bash
# Offline tests of the updater (src/cl_dll/updater, docs/UPDATER.md) with ASan/UBSan:
#   updater_test     JSON, versions, the release list, paths, manifests, the install plan, markdown, SHA-256, SLH-DSA
#                    (NIST ACVP vectors, an OpenSSL 3.5 signature with every region changed, time and stack), inflate,
#                    the installer (rollback, crash recovery, files in use) and whole updates through a fake HTTP
#                    server; and the newest CHANGELOG.md section rendered as the update dialog shows it
#   notes window     the 2.3.0 notes through the window's text conversion (Widen): shown whole and with every line
#                    break; the 511-character run limit of the 2.0.0-2.3.0 window measured and the release check's
#                    OLD_WINDOW_LINE_MAX checked against it (32-bit, needs g++-multilib)
#   slhdsa_fuzz      the SLH-DSA check fed changed signatures, messages and keys for UPDATER_FUZZ_SECONDS (default 60)
#   old clients      the updater of 2.0.0, 2.1.0 and 2.2.1 (tests/updater/old-clients, copies of the release tags'
#                    files) against the releases this tree makes: the bridge release installs, a release without the
#                    Ed25519 signature says "install by hand"; with the tags in the checkout, the copies are checked
#                    against them first
#   release tool     scripts/updater_release.py's SLH-DSA commands (tests/updater/release_tool_test.sh)
# Needs g++, gcc, python3, git, openssl.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
U="$ROOT/src/cl_dll/updater"
H="$ROOT/tests/updater"
S="$ROOT/external/slhdsa-c"
SAN="-g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all"
for f in slh_dsa slh_sha2 sha2_256 sha2_512; do gcc -std=c99 $SAN -c "$S/$f.c" -o "$T/$f.o"; done
SLH=("$T/slh_dsa.o" "$T/slh_sha2.o" "$T/sha2_256.o" "$T/sha2_512.o")
g++ -std=c++17 -Wall -Wextra $SAN -DSBO_UPDATER_TESTING -I"$U" -I"$S" -I"$H" \
  -I"$ROOT/src/cl_dll/vgui2" -o "$T/updater_test" "$H/updater_test.cpp" \
  "$U/updater_json.cpp" "$U/updater_core.cpp" "$U/updater_sha256.cpp" "$U/updater_crypto.cpp" \
  "$U/updater_install.cpp" "$U/updater_client.cpp" "${SLH[@]}" -lpthread
g++ -std=c++17 -Wall -Wextra $SAN -I"$U" -I"$S" -I"$ROOT/src/cl_dll/vgui2" -o "$T/slhdsa_fuzz" "$H/slhdsa_fuzz.cpp" \
  "$U/updater_crypto.cpp" "${SLH[@]}"
python3 -I - "$T/data.deflate" "$T/data.txt" <<'PY'
import sys, zlib, random
random.seed(3)
plain = b"".join(b"line %d %s\n" % (i, bytes(random.choice(b"abcdef ") for _ in range(40))) for i in range(3000))
c = zlib.compressobj(9, zlib.DEFLATED, -15)
open(sys.argv[1], "wb").write(c.compress(plain) + c.flush())
open(sys.argv[2], "wb").write(plain)
PY
mkdir -p "$T/scratch"
VERSION=$(sed -n 's/^project([a-z]* VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")
python3 "$ROOT/scripts/updater_release.py" notes "$VERSION" > "$T/notes.md"
# the same section as a release after the bridge carries it (SBO_UPDATE_LEGACY_ED25519 OFF)
python3 - "$ROOT/scripts" "$VERSION" > "$T/notes-off.md" <<'PY'
import sys
sys.path.insert(0, sys.argv[1])
import updater_release
updater_release.legacy_ed25519 = lambda: False
sys.stdout.write(updater_release.changelog_notes(sys.argv[2]))
PY
"$T/updater_test" "$T/scratch" "$T/data.deflate" "$T/data.txt" "$H/data" "$T/notes.md" "$T/notes-off.md"
"$T/slhdsa_fuzz" "$H/data" "${UPDATER_FUZZ_SECONDS:-60}"

# the update window's text (notes_window_test.cpp): 32-bit like the game, the SDK's Q_UTF8ToUnicode, the client's
# Widen taken from sbo_ui_style.cpp; the 2.3.0 notes and the release check's OLD_WINDOW_LINE_MAX
SDK="$ROOT/external/hl1_source_sdk"
SDKDEF=(-DPOSIX -DLINUX -D_LINUX -DGNUC -I"$SDK/public" -I"$SDK/public/tier0" -I"$SDK/public/tier1" -I"$SDK/common")
{ echo '#include <tier1/strtools.h>'; echo '#include <string>'; echo '#include <vector>'
  echo 'namespace sbolook {'
  sed -n '/^std::wstring Widen(const char \*utf8)$/,/^}$/p' "$ROOT/src/cl_dll/vgui2/sbo_ui_style.cpp"
  echo '}'; } > "$T/widen.cpp"
grep -q Q_UTF8ToUnicode "$T/widen.cpp"
g++ -m32 -std=c++17 -w $SAN "${SDKDEF[@]}" -I"$U" -o "$T/notes_window_test" "$H/notes_window_test.cpp" "$T/widen.cpp" \
  "$SDK/tier1/strtools_unicode.cpp" "$U/updater_core.cpp" "$U/updater_json.cpp"
python3 "$ROOT/scripts/updater_release.py" notes 2.3.0 > "$T/notes-2.3.0.md"
"$T/notes_window_test" "$T/notes-2.3.0.md" \
  "$(python3 -c 'import sys; sys.path.insert(0, sys.argv[1]); import updater_release; print(updater_release.OLD_WINDOW_LINE_MAX)' "$ROOT/scripts")"

# the updater of earlier releases (tests/updater/old-clients: their own Monocypher and stb_image)
OC=$H/old-clients
python3 -I - "$ROOT" "$OC" <<'PY'
import hashlib, re, subprocess, sys
root, oc = sys.argv[1], sys.argv[2]
rows = re.findall(r"^\| `([^`]+)` \| (v[0-9.]+) \| `([^`]+)` \| `([0-9a-f]{64})` \|$", open(oc + "/README.md").read(), re.M)
bad, checked, notag = [], 0, set()
for path, tag, src, sha in rows:
    data = open(oc + "/" + path, "rb").read()
    if hashlib.sha256(data).hexdigest() != sha:
        bad.append(path + ": sha256 differs from README.md")
    r = subprocess.run(["git", "-C", root, "show", tag + ":" + src], capture_output=True)
    if r.returncode:
        notag.add(tag)
    elif r.stdout != data:
        bad.append(path + ": differs from " + tag + ":" + src)
    else:
        checked += 1
for b in bad:
    print("old-clients: " + b, file=sys.stderr)
if bad or len(rows) != 54:
    sys.exit("old-clients: %d problem(s), %d files listed" % (len(bad), len(rows)))
print("old-clients: %d files match README.md; %d checked against their tags%s" % (len(rows), checked,
      "; no tag " + ", ".join(sorted(notag)) + " in this checkout" if notag else ""))
PY
for v in 2.0.0 2.1.0 2.2.1; do
  S2=$OC/v$v; O=$T/old-$v; mkdir -p "$O/scratch"
  gcc -std=c99 $SAN -c "$S2/monocypher/monocypher.c" -o "$O/mc.o"
  gcc -std=c99 $SAN -I"$S2/monocypher" -c "$S2/monocypher/monocypher-ed25519.c" -o "$O/mced.o"
  g++ -std=c++17 $SAN -w -I"$S2/updater" -I"$S2/monocypher" -I"$S2/vgui2" -I"$H" -o "$O/old_client_test" \
    "$H/old_client_test.cpp" "$S2/updater/updater_json.cpp" "$S2/updater/updater_core.cpp" \
    "$S2/updater/updater_sha256.cpp" "$S2/updater/updater_crypto.cpp" "$S2/updater/updater_install.cpp" \
    "$S2/updater/updater_client.cpp" "$O/mc.o" "$O/mced.o" -lpthread
  "$O/old_client_test" "$O/scratch" "$H/data" "$v" "$T/notes-off.md"
done

bash "$H/release_tool_test.sh"
echo "updater: all passed"
