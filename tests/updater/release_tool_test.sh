#!/usr/bin/env bash
# scripts/updater_release.py's signing commands and release checks, and tests/updater/slhdsa_verify (the game's check
# as a command, used by the release workflow). With OpenSSL 3.5 or newer (the GitHub runner): SLH-DSA keys made here
# (throwaway, deleted at the end), sign / pubkey / verify, refused keys and signatures, the key never in the output.
# With an older OpenSSL: sign is refused. Always: the release text with its hidden marker, and publish's checks before
# it creates anything.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
D=$ROOT/tests/updater/data
REL=$ROOT/scripts/updater_release.py
fail() { echo "FAIL release tool: $*" >&2; exit 1; }

# the game's check as a command
bash "$ROOT/tests/updater/build_slhdsa_verify.sh" "$T/slhdsa_verify"
PUB=$(cat "$D/test-slhdsa.pub.hex")
"$T/slhdsa_verify" "$PUB" "$D/test-manifest.json" "$D/test-manifest.json.slhdsa" > /dev/null || fail "slhdsa_verify rejects the fixture"
cp "$D/test-manifest.json" "$T/m.json"; printf ' ' >> "$T/m.json"
! "$T/slhdsa_verify" "$PUB" "$T/m.json" "$D/test-manifest.json.slhdsa" 2> /dev/null || fail "slhdsa_verify accepts a changed manifest"
! "$T/slhdsa_verify" "$(cat "$D/test-slhdsa-other.pub.hex")" "$D/test-manifest.json" "$D/test-manifest.json.slhdsa" 2> /dev/null \
  || fail "slhdsa_verify accepts another key"
echo "slhdsa_verify: accepts the fixture, rejects a changed manifest and another key"

# release text: the hidden marker for games before 2.3.0 at the end
python3 "$REL" notes 2.3.0 > "$T/notes.md"
[ "$(tail -n 1 "$T/notes.md")" = "<!-- [no auto-update] -->" ] || fail "notes do not end with the marker"
[ "$(grep -c 'no auto-update' "$T/notes.md")" = 1 ] || fail "the marker is in the notes more than once"
grep -v 'no auto-update' "$T/notes.md" > "$T/unmarked.md"
python3 - "$T/big.md" <<'PY'
import sys
open(sys.argv[1], "w").write("# Changelog\n\n## [9.0.0]\n\n### New\n\n" + "".join("- line %d %s\n" % (i, "x" * 80) for i in range(800)))
PY
python3 - "$ROOT/scripts" "$T/big.md" > /dev/null 2> "$T/big.err" <<'PY' && fail "a release text over 64 KB with the marker was accepted"
import sys
sys.path.insert(0, sys.argv[1])
import updater_release
updater_release.changelog_notes("9.0.0", repo="o/r", path=sys.argv[2])
PY
grep -q 'over 65536 bytes' "$T/big.err" || fail "no size message: $(cat "$T/big.err")"
echo "notes: the hidden marker last, a text too long for it refused"

# publish: refused before anything is created (a gh that records any call)
mkdir -p "$T/bin" "$T/pub"
printf '#!/bin/sh\necho "gh $*" >> "%s/gh.calls"\nexit 1\n' "$T" > "$T/bin/gh"; chmod +x "$T/bin/gh"
cp "$D/test-manifest.json" "$T/pub/manifest.json"
python3 - "$T/pub/manifest.json" <<'PY'
import json, sys
m = json.load(open(sys.argv[1])); m["version"] = "2.3.0"; m["zip"] = "sbo-v2.3.0.zip"
json.dump(m, open(sys.argv[1], "w"))
PY
touch "$T/pub/sbo-v2.3.0.zip" "$T/pub/SHA256SUMS"
publish() { PATH="$T/bin:$PATH" python3 "$REL" publish v2.3.0 "$T/pub" --repo o/r --notes "$1" 2>&1 || true; }
out=$(publish "$T/notes.md")
grep -q 'has no manifest.json.slhdsa' <<< "$out" || fail "publish without manifest.json.slhdsa: $out"
head -c 100 "$D/test-manifest.json.slhdsa" > "$T/pub/manifest.json.slhdsa"
out=$(publish "$T/notes.md")
grep -q 'manifest.json.slhdsa is not 29792 bytes' <<< "$out" || fail "publish with a short manifest.json.slhdsa: $out"
cp "$D/test-manifest.json.slhdsa" "$T/pub/manifest.json.slhdsa"
printf 'x%.0s' $(seq 64) > "$T/pub/manifest.json.sig"
out=$(publish "$T/notes.md")
grep -q 'holds manifest.json.sig' <<< "$out" || fail "publish with a manifest.json.sig: $out"
rm "$T/pub/manifest.json.sig"
out=$(publish "$T/unmarked.md")
grep -q 'must carry <!-- \[no auto-update\] -->' <<< "$out" || fail "publish without the marker: $out"
[ ! -e "$T/gh.calls" ] || fail "publish called gh before its checks passed: $(cat "$T/gh.calls")"
# the checks passed: it gets to gh (which fails here)
out=$(publish "$T/notes.md")
grep -q '^gh release create v2.3.0' "$T/gh.calls" || fail "publish with every asset did not create the release: $out"
! grep -q 'manifest.json.sig' "$T/gh.calls" || fail "publish uploads a manifest.json.sig"
echo "publish: refuses a missing or short manifest.json.slhdsa, a manifest.json.sig and a text without the marker, before calling gh"

# a key of another type (Ed25519, the type of the key that signed releases up to 2.3.1): never signs
openssl genpkey -algorithm ed25519 -out "$T/ed.pem" 2> /dev/null
cp "$D/test-manifest.json" "$T/s.json"

ver=$(openssl version | sed -n 's/^OpenSSL \([0-9]*\)\.\([0-9]*\)\..*/\1 \2/p')
read -r maj min <<< "$ver"
if [ "$maj" -lt 3 ] || { [ "$maj" -eq 3 ] && [ "$min" -lt 5 ]; }; then
  out=$(python3 "$REL" sign "$T/s.json" --key "$T/ed.pem" 2>&1 || true)
  grep -q 'SLH-DSA needs OpenSSL 3.5 or newer' <<< "$out" || fail "sign with OpenSSL $(openssl version): $out"
  [ ! -e "$T/s.json.slhdsa" ] && [ ! -e "$T/s.json.sig" ] || fail "a signature was written"
  echo "SLH-DSA: OpenSSL $maj.$min refused (the SLH-DSA signing checks run with OpenSSL 3.5 or newer)"
  exit 0
fi

# SLH-DSA with throwaway keys (never printed; deleted with $T)
(umask 077; openssl genpkey -algorithm SLH-DSA-SHA2-256s -out "$T/k.pem" 2> /dev/null; \
  openssl genpkey -algorithm SLH-DSA-SHA2-256s -out "$T/k2.pem" 2> /dev/null; \
  openssl genpkey -algorithm SLH-DSA-SHA2-128s -out "$T/k128.pem" 2> /dev/null)
SBO_TEST_KEY=$(cat "$T/k.pem") python3 "$REL" sign "$T/s.json" --key-env SBO_TEST_KEY > "$T/sign.out" 2>&1 \
  || fail "sign: $(cat "$T/sign.out")"
[ "$(stat -c %s "$T/s.json.slhdsa")" = 29792 ] || fail "SLH-DSA signature size"
body=$(grep -v -- '-----' "$T/k.pem" | tr -d '\n')
! grep -qF "${body:0:40}" "$T/sign.out" || fail "the key reached the output"
K=$(python3 "$REL" pubkey --key "$T/k.pem")
[ ${#K} = 128 ] || fail "pubkey gives ${#K} digits"
[ "$K" = "$(openssl pkey -in "$T/k.pem" -pubout -outform DER | tail -c 64 | od -An -tx1 | tr -d ' \n')" ] || fail "pubkey differs from the DER key"
python3 "$REL" verify "$T/s.json" "$T/s.json.slhdsa" --pubkey "$K" > /dev/null || fail "verify"
"$T/slhdsa_verify" "$K" "$T/s.json" "$T/s.json.slhdsa" > /dev/null || fail "the game's check rejects OpenSSL's signature"
K2=$(python3 "$REL" pubkey --key "$T/k2.pem")
! python3 "$REL" verify "$T/s.json" "$T/s.json.slhdsa" --pubkey "$K2" > /dev/null 2>&1 || fail "verify with another key"
! python3 "$REL" verify "$T/m.json" "$T/s.json.slhdsa" --pubkey "$K" > /dev/null 2>&1 || fail "verify of a changed manifest"
head -c 29791 "$T/s.json.slhdsa" > "$T/short.sig"
out=$(python3 "$REL" verify "$T/s.json" "$T/short.sig" --pubkey "$K" 2>&1 || true)
grep -q 'is not 29792 bytes' <<< "$out" || fail "verify of a short signature: $out"
out=$(python3 "$REL" verify "$T/s.json" "$T/s.json.slhdsa" --pubkey "${K:0:64}" 2>&1 || true)
grep -q '128 hex digits' <<< "$out" || fail "verify with a 64-digit key: $out"
for k in ed k128; do
  rm -f "$T/x.slhdsa"
  out=$(python3 "$REL" sign "$T/s.json" --key "$T/$k.pem" -o "$T/x.slhdsa" 2>&1 || true)
  grep -q 'not an SLH-DSA-SHA2-256s key' <<< "$out" || fail "sign with a $k key: $out"
  [ ! -e "$T/x.slhdsa" ] || fail "a signature was written with a $k key"
done
out=$(SBO_TEST_KEY= python3 "$REL" sign "$T/s.json" --key-env SBO_TEST_KEY 2>&1 || true)
grep -q 'no key' <<< "$out" || fail "sign without the key: $out"
echo "SLH-DSA ($(openssl version | cut -d' ' -f1-2)): sign, pubkey, verify; another key, a changed manifest, a short signature, Ed25519 and SHA2-128s keys and a missing key refused; the key not in the output; the game's check accepts the signature"
