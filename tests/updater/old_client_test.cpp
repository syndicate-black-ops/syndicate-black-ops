// The updater of an earlier release (2.0.0, 2.1.0, 2.2.1: Ed25519 only), built by run_test.sh with ASan/UBSan from
// that release's files in tests/updater/old-clients, against release 3.0.0 (release_fixture.h):
//   bridge     as 2.3.0 and 2.3.1 were released, manifest.json + manifest.json.sig (Ed25519, here made with a test
//              key) + manifest.json.slhdsa: installs
//   SLH-only   as this tree makes a release, manifest.json + manifest.json.slhdsa and the notes with the hidden
//              "[no auto-update]" comment (scripts/updater_release.py notes): the game says to install it by hand,
//              downloads nothing, changes nothing, and does not show the comment
//   unmarked   the same without the comment (the safety net missing): refused, nothing changed
//   old_client_test <scratch> <tests/updater/data> <installed version> <notes.md>

#include "release_fixture.h"
#include "updater_core.h"

extern "C" {
#include "monocypher-ed25519.h"
}

#include <stdio.h>
#include <algorithm>

using namespace fixture;

static int g_iFailures = 0;
#define CHECK(x)                                                                     \
	do                                                                               \
	{                                                                                \
		if (!(x))                                                                    \
		{                                                                            \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);             \
			g_iFailures++;                                                           \
		}                                                                            \
	} while (0)

int main(int argc, char **argv)
{
	if (argc < 5)
	{
		fprintf(stderr, "usage: old_client_test <scratch> <data dir> <installed version> <notes.md>\n");
		return 2;
	}
	const fs::path root = argv[1], data = argv[2];
	const std::string version = argv[3], notes = ReadFile(argv[4]);
	const TestRelease rel = MakeTestRelease();
	const std::string slh = ReadFile(data / "test-manifest.json.slhdsa");
	CHECK(slh.size() == 29792 && notes.find("<!-- [no auto-update] -->") != std::string::npos);
	// a test-only Ed25519 key in place of the one release builds carry
	uint8_t seed[32], secret[64], pub[32], sig[64];
	for (int i = 0; i < 32; i++)
		seed[i] = (uint8_t)(i * 7 + 1);
	crypto_ed25519_key_pair(secret, pub, seed);
	crypto_ed25519_sign(sig, secret, (const uint8_t *)rel.manifest.data(), rel.manifest.size());
	const std::string ed25519((const char *)sig, 64), key = Hex(pub, 32);
	const std::string dl = DOWNLOAD;
	std::vector<std::string> log;
	auto logger = [&](const std::string &l) { log.push_back(l); };

	// a bridge release (2.3.0, 2.3.1): installed with the Ed25519 signature
	{
		const fs::path g = MakeGame(root, "old-bridge");
		FakeHttp http = MakeServer(rel, "3.0.0", "## New\n- thing",
		    {{"manifest.json.sig", ed25519}, {"manifest.json.slhdsa", slh}});
		Updater u(MakeConfig(g, key, version), &http, logger);
		u.Check(false);
		Pump(u);
		CHECK(u.GetState() == State::UpdateAvailable && u.CanInstall());
		u.StartUpdate();
		Pump(u);
		CHECK(u.GetState() == State::ReadyToInstall);
		u.Install();
		Pump(u);
		CHECK(u.GetState() == State::Installed);
		CHECK(IsUpdated(g));
		CHECK(std::find(http.urls.begin(), http.urls.end(), dl + "manifest.json.sig") != http.urls.end());
		printf("%s, bridge release: %s\n", version.c_str(), u.GetState() == State::Installed ? "installed" : "NOT installed");
	}
	// a release as it is made now: install by hand
	{
		const fs::path g = MakeGame(root, "old-slh");
		FakeHttp http = MakeServer(rel, "3.0.0", notes, {{"manifest.json.slhdsa", slh}});
		Updater u(MakeConfig(g, key, version), &http, logger);
		u.Check(false);
		Pump(u);
		CHECK(u.GetState() == State::UpdateAvailable);
		CHECK(u.GetResult().latest.noAutoUpdate && !u.CanInstall());
		CHECK(!log.empty() && log.back().find("[no auto-update: download it from the release page]") != std::string::npos);
		const std::string shown = RunsToPlain(u.ChangelogRuns());
		CHECK(shown.find("no auto-update") == std::string::npos && shown.find("<!--") == std::string::npos);
		const int before = http.requests;
		u.StartUpdate();
		Pump(u);
		CHECK(u.GetState() == State::InstallFailed && u.GetError() == "this release must be installed by hand");
		CHECK(http.requests == before); // nothing downloaded
		CHECK(IsUntouched(g));
		printf("%s, release without Ed25519: \"%s\"\n", version.c_str(), u.GetError().c_str());
	}
	// the same release without the comment: refused before any download, nothing changed
	{
		const fs::path g = MakeGame(root, "old-unmarked");
		FakeHttp http = MakeServer(rel, "3.0.0", "## New\n- thing", {{"manifest.json.slhdsa", slh}});
		Updater u(MakeConfig(g, key, version), &http, logger);
		u.Check(false);
		Pump(u);
		CHECK(u.GetState() == State::UpdateAvailable && u.CanInstall());
		u.StartUpdate();
		Pump(u);
		CHECK(u.GetState() == State::InstallFailed);
		CHECK(u.GetError().find("manifest.json.sig") != std::string::npos);
		CHECK(IsUntouched(g));
	}
	if (g_iFailures)
	{
		fprintf(stderr, "%s: %d check(s) failed\n", version.c_str(), g_iFailures);
		return 1;
	}
	printf("old client %s: all passed\n", version.c_str());
	return 0;
}
