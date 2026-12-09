// The game's own SLH-DSA check (src/cl_dll/updater/updater_crypto.cpp + external/slhdsa-c) as a command: the release
// workflow checks with it that the signature OpenSSL made passes the exact code players run.
//   slhdsa_verify <public key, 128 hex digits> <manifest.json> <manifest.json.slhdsa>
// Exit status 0 and "OK" when the signature matches, 1 otherwise. Built by tests/updater/build_slhdsa_verify.sh.

#include "updater_crypto.h"

#include <stdio.h>
#include <fstream>
#include <sstream>
#include <string>

static bool ReadFile(const char *path, std::string &out)
{
	std::ifstream f(path, std::ios::binary);
	if (!f)
		return false;
	std::ostringstream ss;
	ss << f.rdbuf();
	out = ss.str();
	return true;
}

int main(int argc, char **argv)
{
	if (argc != 4)
	{
		fprintf(stderr, "usage: slhdsa_verify <public key hex> <manifest.json> <manifest.json.slhdsa>\n");
		return 2;
	}
	uint8_t key[sbo_update::SLHDSA_PUBLIC_KEY_BYTES];
	if (!sbo_update::ParsePublicKey(argv[1], key))
	{
		fprintf(stderr, "slhdsa_verify: the public key is not 128 hex digits\n");
		return 1;
	}
	std::string msg, sig;
	if (!ReadFile(argv[2], msg) || !ReadFile(argv[3], sig))
	{
		fprintf(stderr, "slhdsa_verify: cannot read %s or %s\n", argv[2], argv[3]);
		return 1;
	}
	if (!sbo_update::VerifySlhDsa(key, msg.data(), msg.size(), sig.data(), sig.size()))
	{
		fprintf(stderr, "slhdsa_verify: the signature does NOT match (%zu bytes)\n", sig.size());
		return 1;
	}
	printf("OK\n");
	return 0;
}
