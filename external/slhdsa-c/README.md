# slhdsa-c (vendored)

SLH-DSA (FIPS 205) in portable C, used by the in-game updater to check the SLH-DSA-SHA2-256s signature of a
release's `manifest.json` (`src/cl_dll/updater/updater_crypto.cpp`).

- Source: https://github.com/pq-code-package/slhdsa-c
- Commit: `4d41884ab277ad7511fdc54123744a565b79b9a1` (2026-12-06, "Zeroize sensitive intermediate values")
- License: Apache-2.0 OR ISC OR MIT (`LICENSE`)

Only the files the SHA-2 verify path needs are here, unchanged: `slh_dsa.c` / `slh_dsa.h` (the algorithms),
`slh_sha2.c` (the SHA-2 parameter sets and hash functions), `sha2_256.c`, `sha2_512.c`, `sha2_api.h` and the
internal headers `slh_adrs.h`, `slh_var.h`, `slh_param.h`, `slh_sys.h`, `plat_local.h`, `cbmc.h`. The SHAKE / SHA-3
and pre-hash files are left out. The game calls only `slh_verify` with `slh_dsa_sha2_256s`; the signing functions
in `slh_dsa.c` are compiled but never called.

The verify path was reviewed line by line against FIPS 205 for this commit. To move to another commit: copy the
same files from it, update the commit above, run `tests/updater/run_test.sh` (NIST ACVP vectors, OpenSSL
signatures, fuzz) and review the changes to the verify path.
