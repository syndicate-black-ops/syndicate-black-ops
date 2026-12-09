//========= SBO: updater, signature check and inflate =========//
//
// Purpose: the two checks a release goes through before anything is installed (docs/UPDATER.md):
//            * manifest.json's SLH-DSA-SHA2-256s signature (FIPS 205, pure, empty context; manifest.json.slhdsa,
//              29,792 bytes) against the public key built into the client (CMake SBO_UPDATE_SLHDSA_PUBKEY), with
//              slhdsa-c (external/slhdsa-c, MIT / ISC / Apache-2.0; only its verify path and SHA-2 are used);
//            * a file cut out of the release zip: raw deflate (zip method 8) inflated with stb_image's zlib decoder
//              (src/cl_dll/vgui2/stb_image.h, public domain), the output size bounded by the manifest.
//          Plain C++, no SDK or SBO headers.
//=============================================================//

#ifndef SBO_UPDATER_CRYPTO_H
#define SBO_UPDATER_CRYPTO_H

#include <stddef.h>
#include <stdint.h>
#include <string>

namespace sbo_update
{
constexpr size_t SLHDSA_PUBLIC_KEY_BYTES = 64;   //!< PK.seed || PK.root
constexpr size_t SLHDSA_SIGNATURE_BYTES = 29792; //!< SLH-DSA-SHA2-256s

//! 128 hex digits -> 64 bytes; false if text is not exactly that
bool ParsePublicKey(const char *hex, uint8_t key[SLHDSA_PUBLIC_KEY_BYTES]);
//! True if sig (exactly SLHDSA_SIGNATURE_BYTES) is a pure SLH-DSA-SHA2-256s signature of msg, empty context, by key
bool VerifySlhDsa(const uint8_t key[SLHDSA_PUBLIC_KEY_BYTES], const void *msg, size_t len, const void *sig,
    size_t sigLen);
//! Raw deflate data -> exactly outLen bytes; false on bad data or another length
bool InflateRaw(const void *in, size_t inLen, size_t outLen, std::string &out);
} // namespace sbo_update

#endif // SBO_UPDATER_CRYPTO_H
