//========= SBO: updater, signature check and inflate =========//
//
// Purpose: see updater_crypto.h.
//=============================================================//

#include "updater_crypto.h"

#include <string.h>

#include "slh_dsa.h"

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG       // the smallest decoder set that keeps the zlib decoder
#define STBI_SUPPORT_ZLIB
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_SIMD
#include "stb_image.h"

namespace sbo_update
{
bool ParsePublicKey(const char *hex, uint8_t key[SLHDSA_PUBLIC_KEY_BYTES])
{
	if (!hex || strlen(hex) != SLHDSA_PUBLIC_KEY_BYTES * 2)
		return false;
	for (size_t i = 0; i < SLHDSA_PUBLIC_KEY_BYTES; i++)
	{
		int v = 0;
		for (int j = 0; j < 2; j++)
		{
			const char c = hex[i * 2 + j];
			const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
			if (d < 0)
				return false;
			v = v * 16 + d;
		}
		key[i] = (uint8_t)v;
	}
	return true;
}

bool VerifySlhDsa(const uint8_t key[SLHDSA_PUBLIC_KEY_BYTES], const void *msg, size_t len, const void *sig,
    size_t sigLen)
{
	if (!key || !sig || sigLen != SLHDSA_SIGNATURE_BYTES || (!msg && len))
		return false;
	static const uint8_t none = 0; // empty message / context: a valid pointer for the hash updates
	return slh_verify(msg ? (const uint8_t *)msg : &none, len, (const uint8_t *)sig, sigLen, &none, 0, key,
	           &slh_dsa_sha2_256s) == 1;
}

bool InflateRaw(const void *in, size_t inLen, size_t outLen, std::string &out)
{
	if (inLen > 0x7FFFFFFF || outLen > 0x7FFFFFFE)
		return false;
	// one spare byte: output longer than the manifest says shows as a length mismatch, not a silent cut
	out.assign(outLen + 1, '\0');
	const int got = stbi_zlib_decode_noheader_buffer(&out[0], (int)outLen + 1, (const char *)in, (int)inLen);
	if (got < 0 || (size_t)got != outLen)
	{
		out.clear();
		return false;
	}
	out.resize(outLen);
	return true;
}
} // namespace sbo_update
