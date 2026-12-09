#!/usr/bin/env bash
# scripts/updater_release.py's signing commands and release checks, and tests/updater/slhdsa_verify (the game's check
# as a command, used by the release workflow). With OpenSSL 3.5 or newer (the GitHub runner): SLH-DSA keys made here
# (throwaway, deleted at the end), sign / pubkey / verify --slhdsa, refused keys and signatures, the key never in the
# output. With an older OpenSSL: sign --slhdsa is refused. Always: Ed25519 sign / verify, the release text with
# SBO_UPDATE_LEGACY_ED25519 ON and OFF, and publish's checks before it creates anything.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
D=$ROOT/tests/updater/data
REL=$ROOT/scripts/updater_release.py
fail() { echo "FAIL release tool: $*" >&2; exit 1; }
# updater_release.py with SBO_UPDATE_LEGACY_ED25519 OFF (the committed switch is read from updater.cmake)
rel_off() {
  python3 - "$ROOT/scripts" "$@" <<'PY'
import sys
sys.path.insert(0, sys.argv[1])
import updater_release
updater_release.legacy_ed25519 = lambda: False
sys.argv = ["updater_release.py"] + sys.argv[2:]
updater_release.main()
PY
}

# the game's check as a command
bash "$ROOT/tests/updater/build_slhdsa_verify.sh" "$T/slhdsa_verify"
PUB=$(cat "$D/test-slhdsa.pub.hex")
"$T/slhdsa_verify" "$PUB" "$D/test-manifest.json" "$D/test-manifest.json.slhdsa" > /dev/null || fail "slhdsa_verify rejects the fixture"
cp "$D/test-manifest.json" "$T/m.json"; printf ' ' >> "$T/m.json"
! "$T/slhdsa_verify" "$PUB" "$T/m.json" "$D/test-manifest.json.slhdsa" 2> /dev/null || fail "slhdsa_verify accepts a changed manifest"
! "$T/slhdsa_verify" "$(cat "$D/test-slhdsa-other.pub.hex")" "$D/test-manifest.json" "$D/test-manifest.json.slhdsa" 2> /dev/null \
  || fail "slhdsa_verify accepts another key"
echo "slhdsa_verify: accepts the fixture, rejects a changed manifest and another key"

# release text: no marker while the switch is ON (as committed), the hidden marker at the end when OFF
grep -q '^set(SBO_UPDATE_LEGACY_ED25519 ON)' "$ROOT/src/cl_dll/updater/updater.cmake" || fail "the switch is not ON in updater.cmake"
python3 "$REL" notes 2.3.0 > "$T/on.md"
! grep -q 'no auto-update' "$T/on.md" || fail "notes carry the marker with the switch ON"
rel_off notes 2.3.0 > "$T/off.md"
[ "$(tail -n 1 "$T/off.md")" = "<!-- [no auto-update] -->" ] || fail "notes do not end with the marker with the switch OFF"
python3 - "$T/big.md" <<'PY'
import sys
open(sys.argv[1], "w").write("# Changelog\n\n## [9.0.0]\n\n### New\n\n" + "".join("- line %d %s\n" % (i, "x" * 80) for i in range(800)))
PY
python3 - "$ROOT/scripts" "$T/big.md" > /dev/null 2> "$T/big.err" <<'PY' && fail "a release text over 64 KB with the marker was accepted"
import sys
sys.path.insert(0, sys.argv[1])
import updater_release
updater_release.legacy_ed25519 = lambda: False
updater_release.changelog_notes("9.0.0", repo="o/r", path=sys.argv[2])
PY
grep -q 'over 65536 bytes' "$T/big.err" || fail "no size message: $(cat "$T/big.err")"
echo "notes: no marker with the switch ON, the hidden marker last with it OFF, a text too long for it refused"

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
cp "$D/test-manifest.json.slhdsa" "$T/pub/manifest.json.slhdsa"
out=$(PATH="$T/bin:$PATH" python3 "$REL" publish v2.3.0 "$T/pub" --repo o/r --notes "$T/on.md" 2>&1 || true)
grep -q 'has no manifest.json.sig' <<< "$out" || fail "publish without manifest.json.sig (switch ON): $out"
printf 'x%.0s' $(seq 64) > "$T/pub/manifest.json.sig"
rm "$T/pub/manifest.json.slhdsa"
out=$(PATH="$T/bin:$PATH" python3 "$REL" publish v2.3.0 "$T/pub" --repo o/r --notes "$T/on.md" 2>&1 || true)
grep -q 'has no manifest.json.slhdsa' <<< "$out" || fail "publish without manifest.json.slhdsa: $out"
head -c 100 "$D/test-manifest.json.slhdsa" > "$T/pub/manifest.json.slhdsa"
out=$(PATH="$T/bin:$PATH" python3 "$REL" publish v2.3.0 "$T/pub" --repo o/r --notes "$T/on.md" 2>&1 || true)
grep -q 'manifest.json.slhdsa is not 29792 bytes' <<< "$out" || fail "publish with a short manifest.json.slhdsa: $out"
cp "$D/test-manifest.json.slhdsa" "$T/pub/manifest.json.slhdsa"
out=$(PATH="$T/bin:$PATH" rel_off publish v2.3.0 "$T/pub" --repo o/r --notes "$T/off.md" 2>&1 || true)
grep -q 'OFF, but .* holds manifest.json.sig' <<< "$out" || fail "publish with manifest.json.sig and the switch OFF: $out"
rm "$T/pub/manifest.json.sig"
out=$(PATH="$T/bin:$PATH" rel_off publish v2.3.0 "$T/pub" --repo o/r --notes "$T/on.md" 2>&1 || true)
grep -q 'must carry <!-- \[no auto-update\] -->' <<< "$out" || fail "publish without the marker and the switch OFF: $out"
[ ! -e "$T/gh.calls" ] || fail "publish called gh before its checks passed: $(cat "$T/gh.calls")"
# the checks passed: it gets to gh (which fails here)
out=$(PATH="$T/bin:$PATH" rel_off publish v2.3.0 "$T/pub" --repo o/r --notes "$T/off.md" 2>&1 || true)
grep -q '^gh release create v2.3.0' "$T/gh.calls" || fail "publish with every asset did not create the release: $out"
echo "publish: refuses a missing manifest.json.sig (switch ON) or manifest.json.slhdsa, a short signature, manifest.json.sig or no marker with the switch OFF, before calling gh"

# Ed25519 (any OpenSSL with Ed25519)
openssl genpkey -algorithm ed25519 -out "$T/ed.pem" 2> /dev/null
cp "$D/test-manifest.json" "$T/e.json"
python3 "$REL" sign "$T/e.json" --key "$T/ed.pem" > /dev/null
[ "$(stat -c %s "$T/e.json.sig")" = 64 ] || fail "Ed25519 signature size"
EDPUB=$(python3 "$REL" pubkey --key "$T/ed.pem")
python3 "$REL" verify "$T/e.json" "$T/e.json.sig" --pubkey "$EDPUB" > /dev/null || fail "Ed25519 verify"
! python3 "$REL" verify "$T/e.json" "$T/e.json.sig" > /dev/null 2>&1 || fail "a throwaway Ed25519 signature matched ED25519_LEGACY_PUBKEY"
echo "Ed25519: sign, pubkey, verify; verify defaults to ED25519_LEGACY_PUBKEY"

ver=$(openssl version | sed -n 's/^OpenSSL \([0-9]*\)\.\([0-9]*\)\..*/\1 \2/p')
read -r maj min <<< "$ver"
if [ "$maj" -lt 3 ] || { [ "$maj" -eq 3 ] && [ "$min" -lt 5 ]; }; then
  out=$(python3 "$REL" sign "$T/e.json" --slhdsa --key "$T/ed.pem" 2>&1 || true)
  grep -q 'SLH-DSA needs OpenSSL 3.5 or newer' <<< "$out" || fail "sign --slhdsa with OpenSSL $(openssl version): $out"
  [ ! -e "$T/e.json.slhdsa" ] || fail "a signature was written"
  echo "SLH-DSA: OpenSSL $maj.$min refused (the SLH-DSA signing checks run with OpenSSL 3.5 or newer)"
  exit 0
fi

# SLH-DSA with throwaway keys (never printed; deleted with $T)
(umask 077; openssl genpkey -algorithm SLH-DSA-SHA2-256s -out "$T/k.pem" 2> /dev/null; \
  openssl genpkey -algorithm SLH-DSA-SHA2-256s -out "$T/k2.pem" 2> /dev/null; \
  openssl genpkey -algorithm SLH-DSA-SHA2-128s -out "$T/k128.pem" 2> /dev/null)
cp "$D/test-manifest.json" "$T/s.json"
SBO_TEST_KEY=$(cat "$T/k.pem") python3 "$REL" sign "$T/s.json" --slhdsa --key-env SBO_TEST_KEY > "$T/sign.out" 2>&1 \
  || fail "sign --slhdsa: $(cat "$T/sign.out")"
[ "$(stat -c %s "$T/s.json.slhdsa")" = 29792 ] || fail "SLH-DSA signature size"
body=$(grep -v -- '-----' "$T/k.pem" | tr -d '\n')
! grep -qF "${body:0:40}" "$T/sign.out" || fail "the key reached the output"
K=$(python3 "$REL" pubkey --slhdsa --key "$T/k.pem")
[ ${#K} = 128 ] || fail "pubkey --slhdsa gives ${#K} digits"
[ "$K" = "$(openssl pkey -in "$T/k.pem" -pubout -outform DER | tail -c 64 | od -An -tx1 | tr -d ' \n')" ] || fail "pubkey --slhdsa differs from the DER key"
python3 "$REL" verify "$T/s.json" "$T/s.json.slhdsa" --slhdsa --pubkey "$K" > /dev/null || fail "verify --slhdsa"
"$T/slhdsa_verify" "$K" "$T/s.json" "$T/s.json.slhdsa" > /dev/null || fail "the game's check rejects OpenSSL's signature"
K2=$(python3 "$REL" pubkey --slhdsa --key "$T/k2.pem")
! python3 "$REL" verify "$T/s.json" "$T/s.json.slhdsa" --slhdsa --pubkey "$K2" > /dev/null 2>&1 || fail "verify --slhdsa with another key"
! python3 "$REL" verify "$T/m.json" "$T/s.json.slhdsa" --slhdsa --pubkey "$K" > /dev/null 2>&1 || fail "verify --slhdsa of a changed manifest"
head -c 29791 "$T/s.json.slhdsa" > "$T/short.sig"
out=$(python3 "$REL" verify "$T/s.json" "$T/short.sig" --slhdsa --pubkey "$K" 2>&1 || true)
grep -q 'is not 29792 bytes' <<< "$out" || fail "verify --slhdsa of a short signature: $out"
out=$(python3 "$REL" verify "$T/s.json" "$T/s.json.slhdsa" --slhdsa --pubkey "${K:0:64}" 2>&1 || true)
grep -q '128 hex digits' <<< "$out" || fail "verify --slhdsa with a 64-digit key: $out"
for k in ed k128; do
  rm -f "$T/x.slhdsa"
  out=$(python3 "$REL" sign "$T/s.json" --slhdsa --key "$T/$k.pem" -o "$T/x.slhdsa" 2>&1 || true)
  grep -q 'not an SLH-DSA-SHA2-256s key' <<< "$out" || fail "sign --slhdsa with a $k key: $out"
  [ ! -e "$T/x.slhdsa" ] || fail "a signature was written with a $k key"
done
out=$(SBO_TEST_KEY= python3 "$REL" sign "$T/s.json" --slhdsa --key-env SBO_TEST_KEY 2>&1 || true)
grep -q 'no key' <<< "$out" || fail "sign --slhdsa without the key: $out"
echo "SLH-DSA ($(openssl version | cut -d' ' -f1-2)): sign, pubkey, verify; another key, a changed manifest, a short signature, Ed25519 and SHA2-128s keys and a missing key refused; the key not in the output; the game's check accepts the signature"
