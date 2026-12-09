#!/usr/bin/env bash
# Makes the signed fixtures of tests/updater/data (run again when release_fixture.h's release changes). The private
# keys are new on every run, made in a temporary folder and deleted at the end; only public keys and signatures are
# kept:
#   test-slhdsa.pub.hex          the public key of the signing key, 128 hex digits
#   test-slhdsa-other.pub.hex    the public key of a second key (the "wrong key")
#   test-manifest.json           release_fixture.h's manifest.json (the bytes the flow tests serve)
#   test-manifest.json.slhdsa    its signature, by OpenSSL 3.5 through scripts/updater_release.py sign --slhdsa
# OpenSSL 3.5 runs in an ubuntu:26.04 container (the GitHub runner's OpenSSL), without network.
# IMAGE: an ubuntu:26.04 image with openssl and python3 (default: built from ubuntu:26.04 as sbo-runner-openssl35:26.04).
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
D=$ROOT/tests/updater/data
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
IMAGE=${IMAGE:-sbo-runner-openssl35:26.04}
if ! docker image inspect "$IMAGE" > /dev/null 2>&1; then
  printf 'FROM ubuntu:26.04\nRUN apt-get update && apt-get install -y --no-install-recommends openssl python3 && rm -rf /var/lib/apt/lists/*\n' \
    | docker build -q -t "$IMAGE" - > /dev/null
fi
cat > "$T/print_manifest.cpp" <<'CPP'
#include "release_fixture.h"
int main() { fputs(fixture::MakeTestRelease().manifest.c_str(), stdout); return 0; }
CPP
g++ -std=c++17 -I"$ROOT/src/cl_dll/updater" -I"$ROOT/tests/updater" -o "$T/print_manifest" "$T/print_manifest.cpp" \
  "$ROOT/src/cl_dll/updater/updater_sha256.cpp"
"$T/print_manifest" > "$D/test-manifest.json"
docker run --rm --network none --memory=1g --cpus=1 -u "$(id -u):$(id -g)" -v "$ROOT:/src:ro" -v "$D:/d" -v "$T:/t" \
  -w /d "$IMAGE" sh -ec '
    umask 077
    openssl version
    openssl genpkey -algorithm SLH-DSA-SHA2-256s -out /t/key.pem
    openssl genpkey -algorithm SLH-DSA-SHA2-256s -out /t/other.pem
    python3 /src/scripts/updater_release.py pubkey --slhdsa --key /t/key.pem > test-slhdsa.pub.hex
    python3 /src/scripts/updater_release.py pubkey --slhdsa --key /t/other.pem > test-slhdsa-other.pub.hex
    python3 /src/scripts/updater_release.py sign test-manifest.json --slhdsa --key /t/key.pem
    python3 /src/scripts/updater_release.py verify test-manifest.json test-manifest.json.slhdsa --slhdsa \
      --pubkey "$(cat test-slhdsa.pub.hex)"'
chmod 644 "$D"/test-*
ls -l "$D"
