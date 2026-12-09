// Fuzz run of the client's SLH-DSA check (VerifySlhDsa, src/cl_dll/updater/updater_crypto.cpp), built by run_test.sh
// with ASan/UBSan: the OpenSSL 3.5 signature of data/test-manifest.json changed at random (bits, bytes, n-byte
// elements copied over others, cut, extended, random lengths), the message and the public key too, for a fixed time.
// Every changed input must be rejected, and no sanitizer report may come.
//   slhdsa_fuzz <tests/updater/data> <seconds> [seed]

#include "updater_crypto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <chrono>
#include <fstream>
#include <random>
#include <sstream>
#include <string>

using namespace sbo_update;

static std::string ReadFile(const std::string &p)
{
	std::ifstream f(p, std::ios::binary);
	std::ostringstream ss;
	ss << f.rdbuf();
	return ss.str();
}

int main(int argc, char **argv)
{
	if (argc < 3)
	{
		fprintf(stderr, "usage: slhdsa_fuzz <data dir> <seconds> [seed]\n");
		return 2;
	}
	const std::string dir = argv[1];
	const double seconds = atof(argv[2]);
	const unsigned seed = argc > 3 ? (unsigned)strtoul(argv[3], nullptr, 10) : 1;
	const std::string msg = ReadFile(dir + "/test-manifest.json"), sig = ReadFile(dir + "/test-manifest.json.slhdsa");
	std::string hex = ReadFile(dir + "/test-slhdsa.pub.hex");
	while (!hex.empty() && (hex.back() == '\n' || hex.back() == '\r'))
		hex.pop_back();
	uint8_t key[SLHDSA_PUBLIC_KEY_BYTES];
	if (!ParsePublicKey(hex.c_str(), key) || !VerifySlhDsa(key, msg.data(), msg.size(), sig.data(), sig.size()))
	{
		fprintf(stderr, "slhdsa_fuzz: the fixture does not verify\n");
		return 1;
	}
	std::mt19937 rng(seed);
	auto pick = [&](size_t n) { return n ? (size_t)(rng() % n) : 0; };
	const auto t0 = std::chrono::steady_clock::now();
	long runs = 0, accepted = 0, byKind[7] = {};
	while (std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < seconds)
	{
		std::string s = sig, m = msg;
		uint8_t k[SLHDSA_PUBLIC_KEY_BYTES];
		memcpy(k, key, sizeof(k));
		const int kind = (int)pick(7);
		byKind[kind]++;
		switch (kind)
		{
		case 0: // 1 to 8 bits of the signature
			for (size_t i = 0, n = 1 + pick(8); i < n; i++)
			{
				const size_t at = pick(s.size());
				s[at] = (char)(s[at] ^ (1 << pick(8)));
			}
			break;
		case 1: // a byte set to a random value (not its own)
		{
			const size_t at = pick(s.size());
			s[at] = (char)(s[at] ^ (1 + pick(255)));
			break;
		}
		case 2: // one n-byte element copied over another (a valid-looking value in the wrong place)
		{
			const size_t n = 32, a = pick(s.size() / n) * n, b = pick(s.size() / n) * n;
			if (a == b || !memcmp(&s[a], &s[b], n))
				s[a] = (char)(s[a] ^ 1);
			else
				memcpy(&s[a], &sig[b], n);
			break;
		}
		case 3: // cut or extended
			if (rng() & 1)
				s.resize(pick(s.size()));
			else
				s.append(1 + pick(64), (char)rng());
			break;
		case 4: // random bytes of a random length (at times exactly the signature's)
			s.assign((rng() & 1) ? SLHDSA_SIGNATURE_BYTES : pick(2 * SLHDSA_SIGNATURE_BYTES), '\0');
			for (char &c : s)
				c = (char)rng();
			break;
		case 5: // the message: a bit, cut or extended
		{
			const int how = (int)pick(3);
			if (how == 0)
			{
				const size_t at = pick(m.size());
				m[at] = (char)(m[at] ^ (1 << pick(8)));
			}
			else if (how == 1)
				m.resize(pick(m.size()));
			else
				m.append(1 + pick(16), (char)rng());
			break;
		}
		case 6: // the public key: a bit
		{
			const size_t at = pick(sizeof(k));
			k[at] ^= (uint8_t)(1 << pick(8));
			break;
		}
		}
		runs++;
		if (VerifySlhDsa(k, m.data(), m.size(), s.empty() ? nullptr : s.data(), s.size()))
		{
			accepted++;
			fprintf(stderr, "slhdsa_fuzz: a changed input was accepted (kind %d, run %ld)\n", kind, runs);
		}
	}
	printf("slhdsa_fuzz: %ld changed inputs in %.0f s (bits %ld, bytes %ld, elements %ld, length %ld, random %ld, "
	       "message %ld, key %ld), %ld accepted\n",
	       runs, seconds, byKind[0], byKind[1], byKind[2], byKind[3], byKind[4], byKind[5], byKind[6], accepted);
	return accepted ? 1 : 0;
}
