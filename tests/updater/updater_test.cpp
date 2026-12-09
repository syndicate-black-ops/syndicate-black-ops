// Offline tests of the updater (src/cl_dll/updater, docs/UPDATER.md), built by run_test.sh with ASan/UBSan and
// SBO_UPDATER_TESTING: JSON (also random / truncated input), versions, the release list and the install-by-hand
// marker, paths, manifests (hostile input), the install plan, markdown, SHA-256, SLH-DSA (NIST ACVP vectors, an
// OpenSSL 3.5 signature, every region of it changed, time and stack), inflate, the installer (rollback, crash recovery
// both ways, files in use, backups) and whole updates through a fake HTTP server (release_fixture.h).
// argv[1]: scratch folder, argv[2]: raw deflate file, argv[3]: its plain text, argv[4]: tests/updater/data,
// argv[5]: release notes from CHANGELOG.md (scripts/updater_release.py notes <version>), rendered as the update dialog
// renders a GitHub release body, argv[6]: the same notes as a release without the Ed25519 signature carries them
// (SBO_UPDATE_LEGACY_ED25519 OFF: with the hidden "[no auto-update]" comment)

#include "updater_client.h"
#include "updater_core.h"
#include "updater_crypto.h"
#include "updater_install.h"
#include "updater_json.h"
#include "updater_sha256.h"
#include "release_fixture.h"
#include "slh_dsa.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <chrono>
#include <thread>
#include <sstream>

namespace fs = std::filesystem;
using namespace sbo_update;
using fixture::ReadFile;
using fixture::WriteFile;
using fixture::MakeGame;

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


static void TestJson()
{
	json::Value v;
	std::string err;
	const std::string doc = "{\"a\": [1, -2, 3.5, true, false, null, \"x\\u00e9\\ud83d\\ude00\\n\"], \"b\": {}}";
	CHECK(json::Parse(doc.data(), doc.size(), v, err));
	CHECK(v.Get("a") && v.Get("a")->a.size() == 7);
	CHECK(v.Get("a")->a[1].isInt && v.Get("a")->a[1].i == -2);
	CHECK(v.Get("a")->a[6].s == "x\xC3\xA9\xF0\x9F\x98\x80\n");
	const char *bad[] = {"", "{", "[1,]", "{\"a\" 1}", "\"\\ud800\"", "\"\x01\"", "01", "1.", "[1] x", "{\"a\":}",
	                     "tru", "\"\\x\""};
	for (const char *b : bad)
		CHECK(!json::Parse(b, strlen(b), v, err));
	std::string deep(100, '[');
	deep += std::string(100, ']');
	CHECK(!json::Parse(deep.data(), deep.size(), v, err));
	CHECK(json::Quote("a\"b\\\n") == "\"a\\\"b\\\\\\u000a\"");
	// every prefix of a valid document, and random bytes
	for (size_t n = 0; n < doc.size(); n++)
		json::Parse(doc.data(), n, v, err);
	std::mt19937 rng(1);
	for (int i = 0; i < 20000; i++)
	{
		std::string s(rng() % 64, ' ');
		for (char &c : s)
			{
			static const char alpha[] = "{}[]\",:01-.eE\\u tfnalrs";
			c = alpha[rng() % (sizeof(alpha) - 1)];
		}
		json::Parse(s.data(), s.size(), v, err);
	}
}

static void TestVersions()
{
	Version v;
	CHECK(ParseVersion("v2.0.1", v) && v.major == 2 && v.patch == 1 && v.pre.empty());
	CHECK(ParseVersion("2.0.1-rc.1+abc", v) && v.pre == "rc.1");
	CHECK(!ParseVersion("2.0", v));
	CHECK(!ParseVersion("2.0.01", v));
	CHECK(!ParseVersion("2.0.1-", v));
	CHECK(!ParseVersion("2.0.1 x", v));
	CHECK(!ParseVersion("unknown", v));
	CHECK(CompareVersions("2.0.1", "2.0.0") > 0);
	CHECK(CompareVersions("2.0.1-rc1", "2.0.1") < 0);
	CHECK(CompareVersions("2.0.1-test2", "2.0.1-test10") > 0); // alphanumeric identifiers compare as text
	CHECK(CompareVersions("2.0.1-test.2", "2.0.1-test.10") < 0);
	CHECK(CompareVersions("2.0.1-alpha", "2.0.1-alpha.1") < 0);
	CHECK(CompareVersions("2.0.1-1", "2.0.1-alpha") < 0);
	CHECK(CompareVersions("2.0.0+abc", "2.0.0+def") == 0);
	CHECK(CompareVersions("10.0.0", "9.9.9") > 0);
	CHECK(CompareVersions("bad", "0.0.0") < 0);
}

static std::string ReleaseJson(const char *tag, const char *name, bool pre, const char *body, bool draft = false)
{
	return std::string("{\"tag_name\":\"") + tag + "\",\"name\":\"" + name + "\",\"prerelease\":" + (pre ? "true" : "false") +
	       ",\"draft\":" + (draft ? "true" : "false") + ",\"body\":\"" + body +
	       "\",\"html_url\":\"https://github.com/o/r/releases/tag/" + tag +
	       "\",\"assets\":[{\"name\":\"manifest.json\",\"browser_download_url\":\"https://x/" + tag + "/manifest.json\"},"
	       "{\"name\":\"manifest.json.slhdsa\",\"browser_download_url\":\"https://x/" + tag + "/manifest.json.slhdsa\"}]}";
}

static void TestReleases()
{
	const std::string list = "[" + ReleaseJson("v2.0.3", "SBO 2.0.3", true, "beta") + "," +
	                         ReleaseJson("v2.0.2", "SBO 2.0.2", false, "two") + "," +
	                         ReleaseJson("v2.0.9", "draft", false, "", true) + "," +
	                         ReleaseJson("v2.0.1", "SBO 2.0.1 [Install By Hand]", false, "one") + "," +
	                         ReleaseJson("nightly", "x", false, "") + "]";
	CheckResult r = EvaluateReleases(list, "2.0.0", false);
	CHECK(r.ok && r.updateAvailable && r.hasLatest);
	CHECK(r.latest.tag == "v2.0.2" && !r.latest.installByHand);
	CHECK(r.newer.size() == 2 && r.newer[1].installByHand);
	CHECK(r.latest.AssetUrl("manifest.json") == "https://x/v2.0.2/manifest.json");
	r = EvaluateReleases(list, "2.0.0", true);
	CHECK(r.latest.tag == "v2.0.3" && r.newer.size() == 3);
	r = EvaluateReleases(list, "2.0.2", false);
	CHECK(r.ok && !r.updateAvailable);
	r = EvaluateReleases("[]", "2.0.0", false);
	CHECK(r.ok && !r.updateAvailable && !r.hasLatest);
	r = EvaluateReleases("{\"message\":\"API rate limit exceeded\"}", "2.0.0", false);
	CHECK(!r.ok && r.error.find("rate limit") != std::string::npos);
	r = EvaluateReleases("<html>", "2.0.0", false);
	CHECK(!r.ok);
	CHECK(ReleaseDateText("2026-11-02T22:25:43Z") == "November 2, 2026");
	CHECK(ReleaseDateText("2026-13-02T00:00:00Z").empty());
	CHECK(ReleaseDateText("x").empty());
	CHECK(ReleasesPageUrl("https://github.com/o/r/releases/tag/v2.0.1") == "https://github.com/o/r/releases");
	CHECK(ReleasesPageUrl("http://x/releases/tag/v1").empty());
	// notes past the budget: cut, flagged
	{
		std::string big(MAX_NOTES_BYTES + 100, 'x');
		CheckResult c = EvaluateReleases("[" + ReleaseJson("v3.0.0", "3", false, big.c_str()) + "]", "2.0.0", false);
		CHECK(c.ok && c.newer.size() == 1 && c.newer[0].bodyCut && c.newer[0].body.size() == MAX_NOTES_BYTES);
		std::string lines;
		while (lines.size() < 2 * MAX_NOTES_BYTES)
			lines += "- a line of notes\\n";
		c = EvaluateReleases("[" + ReleaseJson("v3.0.0", "3", false, lines.c_str()) + "]", "2.0.0", false);
		CHECK(c.ok && c.newer[0].bodyCut && c.newer[0].body.size() <= MAX_NOTES_BYTES && c.newer[0].body.back() != '\n' && c.newer[0].body.substr(c.newer[0].body.size() - 4) == "otes");
	}
	// the marker in the notes; "[no auto-update]" (for games before 2.3.0) is not this game's marker
	r = EvaluateReleases("[" + ReleaseJson("v3.0.0", "SBO 3", false, "bad build [install by hand]") + "]", "2.0.0", false);
	CHECK(r.latest.installByHand);
	r = EvaluateReleases("[" + ReleaseJson("v3.0.0", "SBO 3 [no auto-update]", false, "<!-- [no auto-update] -->") + "]",
	                     "2.0.0", false);
	CHECK(!r.latest.installByHand);
	// a release without its signature: to install by hand
	{
		std::string one = ReleaseJson("v3.0.0", "SBO 3", false, "x");
		one.replace(one.find("manifest.json.slhdsa\""), 21, "manifest.json.sig\"");
		r = EvaluateReleases("[" + one + "]", "2.0.0", false);
		CHECK(r.latest.installByHand);
	}
}

static void TestPaths()
{
	CHECK(IsSafeRelPath("cl_dlls/client.dll"));
	CHECK(IsSafeRelPath("maps/co_x.bsp"));
	const char *bad[] = {"", "/etc/passwd", "../x", "a/../b", "a//b", "a/./b", "C:/x", "a\\b", "updater/installed.json",
	                     "Updater/x", "con.txt", "maps/NUL", "a/b.", "a/b ", "x\x01", "\xC3\xA9"};
	for (const char *b : bad)
		CHECK(!IsSafeRelPath(b));
	CHECK(IsSafeRelPath("updaterx/a"));
	CHECK(IsSafeRelPath(std::string(150, 'a')));
	CHECK(!IsSafeRelPath(std::string(250, 'a')));
}

static const char SHA_A[] = "ca978112ca1bbdcafac231b39a23dc4da786eff8147c4e72b9807785afee48bb"; // "a"
static const char SHA_B[] = "3e23e8160039594a33894f6564e1b1348bbd7a0088d42c4acb73eeaed59c009d"; // "b"

static void TestManifest()
{
	Manifest m;
	std::string err;
	const std::string ok = std::string("{\"format\":1,\"version\":\"2.0.1\",\"zip\":\"sbo.zip\",\"zip_size\":100,"
	                                   "\"files\":[{\"path\":\"a.txt\",\"size\":1,\"sha256\":\"") + SHA_A +
	                       "\",\"zip_offset\":10,\"zip_size\":1,\"method\":\"store\"}],"
	                       "\"remove\":[{\"path\":\"old.txt\"}]}";
	CHECK(ParseManifest(ok, true, m, err));
	CHECK(m.files.size() == 1 && m.remove.size() == 1 && m.zipSize == 100);
	auto bad = [&](const std::string &from, const std::string &to) {
		std::string s = ok;
		const size_t p = s.find(from);
		CHECK(p != std::string::npos);
		s.replace(p, from.size(), to);
		Manifest x;
		std::string e;
		if (ParseManifest(s, true, x, e))
			fprintf(stderr, "accepted: %s -> %s\n", from.c_str(), to.c_str());
		CHECK(!ParseManifest(s, true, x, e));
	};
	bad("\"a.txt\"", "\"../a.txt\"");
	bad("\"zip_offset\":10", "\"zip_offset\":100");                 // past the zip
	bad("\"zip_size\":1,\"method\"", "\"zip_size\":2,\"method\""); // stored but sizes differ
	bad("\"method\":\"store\"", "\"method\":\"lzma\"");
	bad(SHA_A, "XYZ");
	bad("\"format\":1", "\"format\":2");
	bad("\"version\":\"2.0.1\"", "\"version\":\"two\"");
	bad("\"sbo.zip\"", "\"../sbo.zip\"");
	bad("\"old.txt\"", "\"a.txt\""); // removing a file the release has
	{
		// the old name of a file renamed in case only: allowed (MakePlan decides per file system)
		std::string s = ok;
		s.replace(s.find("\"old.txt\""), 9, "\"A.TXT\"");
		Manifest x;
		std::string e;
		CHECK(ParseManifest(s, true, x, e) && x.remove.size() == 1 && x.remove[0].path == "A.TXT");
	}
	bad("\"size\":1,", "\"size\":-1,");
	bad("\"method\":\"store\"}", "\"method\":\"store\",\"shipped_sha256\":[\"xyz\"]}");
	{
		std::string s = ok;
		s.replace(s.find("\"method\":\"store\"}"), 17, std::string("\"method\":\"store\",\"shipped_sha256\":[\"") + SHA_B + "\"]}");
		Manifest x;
		std::string e;
		CHECK(ParseManifest(s, true, x, e) && x.files[0].shippedSha256.size() == 1);
	}
	// duplicate path (case-insensitive)
	std::string dup = ok;
	dup.insert(dup.find("]"), std::string(",{\"path\":\"A.txt\",\"size\":1,\"sha256\":\"") + SHA_A +
	                              "\",\"zip_offset\":10,\"zip_size\":1,\"method\":\"store\"}");
	CHECK(!ParseManifest(dup, true, m, err));
	// installed.json round trip
	CHECK(ParseManifest(ok, true, m, err));
	m.files[0].keepUserChanges = true;
	Manifest back;
	CHECK(ParseManifest(InstalledJson(m), false, back, err));
	CHECK(back.files.size() == 1 && back.files[0].keepUserChanges && back.files[0].sha256 == SHA_A);
	// truncated input never crashes
	for (size_t n = 0; n < ok.size(); n++)
		ParseManifest(ok.substr(0, n), true, m, err);
}

static FileEntry Entry(const char *path, const char *sha, bool keep = false)
{
	FileEntry e;
	e.path = path;
	e.size = 1;
	e.sha256 = sha;
	e.keepUserChanges = keep;
	return e;
}

static void TestPlan()
{
	Manifest oldM, newM;
	oldM.files = {Entry("same", SHA_A), Entry("changed", SHA_A), Entry("cfg_untouched", SHA_A, true),
	              Entry("cfg_edited", SHA_A, true), Entry("gone", SHA_A), Entry("gone_edited", SHA_A)};
	newM.files = {Entry("same", SHA_A), Entry("changed", SHA_B), Entry("cfg_untouched", SHA_B, true),
	              Entry("cfg_edited", SHA_B, true), Entry("added", SHA_B), Entry("repair", SHA_A)};
	newM.remove = {{"leftover", ""}, {"leftover_other", SHA_A}};
	std::map<std::string, std::string> disk = {{"same", SHA_A}, {"changed", SHA_A}, {"cfg_untouched", SHA_A},
	                                           {"cfg_edited", "edited"}, {"gone", SHA_A}, {"gone_edited", "edited"},
	                                           {"repair", "broken"}, {"leftover", "x"}, {"leftover_other", "y"}};
	auto lookup = [&](const std::string &p) {
		DiskFile d;
		auto it = disk.find(p);
		if (it != disk.end())
		{
			d.exists = true;
			d.size = 1;
			d.sha256 = it->second;
		}
		return d;
	};
	const std::vector<PlanItem> plan = MakePlan(&oldM, newM, lookup);
	std::map<std::string, Action> got;
	for (const PlanItem &p : plan)
		got[p.path] = p.action;
	CHECK(!got.count("same"));
	CHECK(got["changed"] == Action::Replace);
	CHECK(got["cfg_untouched"] == Action::Replace);
	CHECK(got["cfg_edited"] == Action::KeepUser);
	CHECK(got["added"] == Action::Add);
	CHECK(got["repair"] == Action::Replace);
	CHECK(got["gone"] == Action::Remove);
	CHECK(got["gone_edited"] == Action::KeptRemoved);
	CHECK(got["leftover"] == Action::Remove);
	CHECK(got["leftover_other"] == Action::KeptRemoved);
	// no installed.json: an edited config is kept, nothing removed; a config as an earlier release shipped it is replaced
	FileEntry shipped = Entry("cfg_shipped", SHA_B, true);
	shipped.shippedSha256 = {std::string(64, '0'), SHA_A};
	newM.files.push_back(shipped);
	disk["cfg_shipped"] = SHA_A;
	const std::vector<PlanItem> plan2 = MakePlan(nullptr, newM, lookup);
	std::map<std::string, Action> got2;
	for (const PlanItem &p : plan2)
		got2[p.path] = p.action;
	CHECK(got2["cfg_untouched"] == Action::KeepUser);
	CHECK(got2["cfg_shipped"] == Action::Replace);
	CHECK(!got2.count("gone"));
}

// A file and its folder renamed in case only (ui/resource/UI/TutorTextWindow.res -> ui/resource/ui/tutortextwindow.res):
// a case-sensitive file system (Linux) must not keep both names, a case-insensitive one (Windows) must not lose the
// new file (the old name IS the new file there)
static void TestGroupRanges()
{
	typedef std::vector<std::pair<uint64_t, uint64_t>> R;
	const uint64_t KB = 1024, MB = 1024 * KB;
	// one file
	std::vector<RangeGroup> g = GroupRanges(R{{100, 50}});
	CHECK(g.size() == 1 && g[0].first == 100 && g[0].bytes == 50 && g[0].files == std::vector<size_t>{0});
	CHECK(GroupRanges(R{}).empty());
	// back to back, and with the zip's local headers between them: one request
	g = GroupRanges(R{{0, 10}, {10, 20}, {30, 5}});
	CHECK(g.size() == 1 && g[0].first == 0 && g[0].bytes == 35 && g[0].files.size() == 3);
	g = GroupRanges(R{{0, 10}, {60, 20}});
	CHECK(g.size() == 1 && g[0].bytes == 80);
	// a gap of exactly 64 KB joins; one byte more does not
	g = GroupRanges(R{{0, 10}, {10 + 64 * KB, 10}});
	CHECK(g.size() == 1 && g[0].bytes == 20 + 64 * KB);
	g = GroupRanges(R{{0, 10}, {11 + 64 * KB, 10}});
	CHECK(g.size() == 2 && g[1].first == 11 + 64 * KB && g[1].bytes == 10 && g[1].files == std::vector<size_t>{1});
	// unsorted: sorted by offset, indexes kept
	g = GroupRanges(R{{1000 * KB, 4}, {20, 5}, {0, 10}, {2000 * KB, 1}, {1000 * KB + 4, 4}});
	CHECK(g.size() == 3);
	CHECK(g[0].first == 0 && g[0].bytes == 25 && (g[0].files == std::vector<size_t>{2, 1}));
	CHECK(g[1].first == 1000 * KB && g[1].bytes == 8 && (g[1].files == std::vector<size_t>{0, 4}));
	CHECK(g[2].first == 2000 * KB && g[2].files == std::vector<size_t>{3});
	// the 32 MB cap: a request ends before it would pass it; a larger file goes alone
	R big;
	for (uint64_t i = 0; i < 40; i++)
		big.push_back({i * MB, MB});
	g = GroupRanges(big);
	CHECK(g.size() == 2 && g[0].bytes == 32 * MB && g[0].files.size() == 32 && g[1].first == 32 * MB &&
	      g[1].bytes == 8 * MB && g[1].files.size() == 8);
	g = GroupRanges(R{{0, 10}, {10, 40 * MB}, {10 + 40 * MB, 10}});
	CHECK(g.size() == 3 && g[1].bytes == 40 * MB && g[1].files == std::vector<size_t>{1});
	size_t n = 0;
	for (const RangeGroup &x : GroupRanges(big, 0, 3 * MB))
		CHECK(x.bytes <= 3 * MB && (n += x.files.size()) > 0);
	CHECK(n == 40);
	// files of no data: one group each, after the others, nothing to download
	g = GroupRanges(R{{50, 0}, {0, 10}, {10, 10}});
	CHECK(g.size() == 2 && g[0].bytes == 20 && g[0].files.size() == 2 && g[1].bytes == 0 &&
	      g[1].files == std::vector<size_t>{0});
}

static void TestCaseRename(const fs::path &root)
{
	const char OLD[] = "ui/resource/UI/TutorTextWindow.res", NEW[] = "ui/resource/ui/tutortextwindow.res";
	Manifest oldM, newM;
	oldM.files = {Entry(OLD, SHA_A), Entry("keep.txt", SHA_A)};
	newM.files = {Entry(NEW, SHA_B), Entry("keep.txt", SHA_A)};
	auto run = [&](bool caseSensitive, const Manifest *installed, const Manifest &next, bool withSameFile) {
		auto key = [&](const std::string &p) { return caseSensitive ? p : LowerAscii(p); };
		std::map<std::string, std::string> disk = {{key(OLD), SHA_A}, {key("keep.txt"), SHA_A}};
		auto lookup = [&](const std::string &p) {
			DiskFile d;
			auto it = disk.find(key(p));
			if (it != disk.end())
			{
				d.exists = true;
				d.size = 1;
				d.sha256 = it->second;
			}
			return d;
		};
		auto same = [&](const std::string &a, const std::string &b) {
			return disk.count(key(a)) && disk.count(key(b)) && key(a) == key(b);
		};
		std::map<std::string, Action> got;
		for (const PlanItem &p : withSameFile ? MakePlan(installed, next, lookup, same) : MakePlan(installed, next, lookup))
			got[p.path] = p.action;
		return got;
	};
	// installed.json names the old spelling
	std::map<std::string, Action> lin = run(true, &oldM, newM, true);
	CHECK(lin.size() == 2 && lin[NEW] == Action::Add && lin[OLD] == Action::Remove);
	std::map<std::string, Action> win = run(false, &oldM, newM, true);
	CHECK(win.size() == 1 && win[NEW] == Action::Replace && !win.count(OLD));
	CHECK(!run(true, &oldM, newM, false).count(OLD)); // no way to tell: never removed
	// no installed.json: the release's remove list names the old spelling
	Manifest listed = newM;
	listed.remove = {{OLD, SHA_A}};
	lin = run(true, nullptr, listed, true);
	CHECK(lin.size() == 2 && lin[NEW] == Action::Add && lin[OLD] == Action::Remove);
	win = run(false, nullptr, listed, true);
	CHECK(win.size() == 1 && win[NEW] == Action::Replace && !win.count(OLD));

	// on this file system (the test runs on Linux: case-sensitive), through the installer: plan, stage, apply, clean up
	const fs::path g = root / "case";
	fs::remove_all(g);
	WriteFile(g / OLD, "a");
	WriteFile(g / "keep.txt", "a");
	Installer inst(g.u8string());
	const bool caseSensitive = !fs::exists(g / NEW);
	const std::vector<PlanItem> plan = MakePlan(&oldM, newM, [&](const std::string &r) { return inst.Disk(r); },
	    [&](const std::string &a, const std::string &b) { return inst.SameFile(a, b); });
	std::vector<InstallStep> steps;
	std::string err;
	for (const PlanItem &p : plan)
	{
		if (p.action == Action::Add || p.action == Action::Replace)
		{
			CHECK(inst.WriteStaged(p.path, "b", 1, err));
			steps.push_back({'F', p.path, 1, SHA_B});
		}
		else if (p.action == Action::Remove)
			steps.push_back({'D', p.path, 0, ""});
	}
	CHECK(steps.size() == (caseSensitive ? 2u : 1u));
	CHECK(inst.Apply(steps, "2.0.1", "{\"installed\":1}", err) == ApplyResult::Done);
	CHECK(ReadFile(g / NEW) == "b");
	inst.CleanupOld();
	if (caseSensitive)
	{
		CHECK(!fs::exists(g / OLD));
		CHECK(!fs::exists(g / "ui/resource/UI")); // the old folder, empty now, is gone
		CHECK(fs::exists(g / "ui/resource/ui"));
	}
	CHECK(ReadFile(g / "keep.txt") == "a");
	size_t names = 0;
	for (const auto &e : fs::recursive_directory_iterator(g / "ui"))
		names += e.is_regular_file() ? 1 : 0;
	CHECK(names == 1); // one file under ui/, under its new name
}

static void TestMarkdown()
{
	const std::string md = "## What's new\r\n\r\n- **Fixed** the `K444` crosshair ([#12](https://github.com/o/r/pull/12))\n"
	                       "  - nested *item*\n1. first\n\n> quoted\n\n| a | b |\n|---|---|\n| 1 | 2 |\n"
	                       "```\ncode <b>\n```\n![pic](https://x/y.png) <b>bold</b> [js](javascript:alert(1))\n---\n";
	const std::vector<TextRun> runs = MarkdownToRuns(md);
	const std::string plain = RunsToPlain(runs);
	CHECK(plain.find("What's new\n") == 0);
	CHECK(plain.find("\xE2\x80\xA2 Fixed the K444 crosshair (#12 (https://github.com/o/r/pull/12))") != std::string::npos);
	CHECK(plain.find("  \xE2\x80\xA2 nested item") != std::string::npos);
	CHECK(plain.find("1. first") != std::string::npos);
	CHECK(plain.find("a  b\n1  2") != std::string::npos);
	CHECK(plain.find("code <b>") != std::string::npos);
	CHECK(plain.find("pic bold js") != std::string::npos);
	bool heading = false, bold = false, code = false, link = false;
	for (const TextRun &r : runs)
	{
		heading = heading || r.style == RunStyle::Heading;
		bold = bold || (r.style == RunStyle::Bold && r.text == "Fixed");
		code = code || (r.style == RunStyle::Code && r.text == "K444");
		link = link || (r.style == RunStyle::Link && r.url == "https://github.com/o/r/pull/12");
		CHECK(r.style != RunStyle::Link || r.url.compare(0, 8, "https://") == 0);
	}
	CHECK(heading && bold && code && link);
	// hostile input
	std::mt19937 rng(2);
	for (int i = 0; i < 5000; i++)
	{
		std::string s(rng() % 200, ' ');
		for (char &c : s)
			{
			static const char alpha[] = "#*_`[]()!<>|-+> \n\\~1.ab";
			c = alpha[rng() % (sizeof(alpha) - 1)];
		}
		RunsToPlain(MarkdownToRuns(s));
	}
	std::string big(MAX_NOTES_BYTES * 3, '*');
	CHECK(RunsToPlain(MarkdownToRuns(big)).size() <= MAX_NOTES_BYTES + 16);
}

// the release text CHANGELOG.md gives (updater_release.py notes): every group heading, every entry as a bullet,
// inline code as code, the full-changelog link as a link, nothing cut, and the margin to MAX_NOTES_BYTES
static void TestChangelogNotes(const char *path)
{
	std::ifstream f(path, std::ios::binary);
	std::stringstream ss;
	ss << f.rdbuf();
	const std::string md = ss.str();
	CHECK(!md.empty());
	CHECK(md.size() < MAX_NOTES_BYTES);
	size_t headings = 0, bullets = 0, mdHeadings = 0, mdBullets = 0, codes = 0;
	std::istringstream lines(md);
	for (std::string line; std::getline(lines, line);)
	{
		mdHeadings += line.compare(0, 4, "### ") == 0 ? 1 : 0;
		const size_t indent = line.find_first_not_of(' ');
		mdBullets += indent != std::string::npos && line.compare(indent, 2, "- ") == 0 ? 1 : 0; // nested items too
	}
	const std::vector<TextRun> runs = MarkdownToRuns(md);
	bool link = false, startOfLine = true;
	for (const TextRun &r : runs)
	{
		if (startOfLine && r.style == RunStyle::Heading)
			headings++;
		if (startOfLine && r.text.compare(0, 4, "\xE2\x80\xA2 ") == 0) // "• ", merged with the text that follows
			bullets++;
		codes += r.style == RunStyle::Code ? 1 : 0;
		link = link || (r.style == RunStyle::Link && r.text == "Full changelog" &&
		                r.url.compare(0, 19, "https://github.com/") == 0 &&
		                r.url.size() > 13 && r.url.compare(r.url.size() - 13, 13, "/CHANGELOG.md") == 0);
		startOfLine = !r.text.empty() && r.text.back() == '\n';
	}
	const std::string plain = RunsToPlain(runs);
	CHECK(headings == mdHeadings && headings > 0);
	CHECK(bullets == mdBullets && bullets > 0);
	CHECK(codes > 0 || md.find('`') == std::string::npos); // a short section may have no code at all
	CHECK(link);
	CHECK(plain.find("###") == std::string::npos && plain.find("](") == std::string::npos && plain.find('`') == std::string::npos);
	printf("changelog notes: %zu bytes (%zu groups, %zu entries), %zu bytes under MAX_NOTES_BYTES (%zu)\n", md.size(),
	       headings, bullets, MAX_NOTES_BYTES - std::min(md.size(), MAX_NOTES_BYTES), MAX_NOTES_BYTES);
}

static std::vector<uint8_t> FromHex(const std::string &hex)
{
	std::vector<uint8_t> out;
	if (hex == "-")
		return out;
	for (size_t i = 0; i + 1 < hex.size(); i += 2)
		out.push_back((uint8_t)strtoul(hex.substr(i, 2).c_str(), nullptr, 16));
	return out;
}

static std::string Trim(std::string s)
{
	while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' '))
		s.pop_back();
	return s;
}

static void TestHashesAndInflate(const char *deflatePath, const char *plainPath)
{
	CHECK(Sha256Hex("", 0) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
	CHECK(Sha256Hex("abc", 3) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
	std::string million(1000000, 'a');
	CHECK(Sha256Hex(million.data(), million.size()) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
	// inflate (data from python's zlib, raw deflate)
	const std::string comp = ReadFile(deflatePath), plain = ReadFile(plainPath);
	std::string out;
	CHECK(InflateRaw(comp.data(), comp.size(), plain.size(), out) && out == plain);
	CHECK(!InflateRaw(comp.data(), comp.size(), plain.size() - 1, out));
	CHECK(!InflateRaw(comp.data(), comp.size() / 2, plain.size(), out));
	std::string junk = comp;
	for (size_t i = 0; i < junk.size(); i += 7)
		junk[i] ^= 0x5A;
	InflateRaw(junk.data(), junk.size(), plain.size(), out); // no crash
}

// NIST ACVP SigVer (pass and must-fail) and SigGen (expected signatures) vectors, SLH-DSA-SHA2-256s pure
static void TestSlhDsaAcvp(const fs::path &file)
{
	std::ifstream f(file);
	std::string line;
	int pass = 0, fail = 0, gen = 0, emptyCtx = 0;
	while (std::getline(f, line))
	{
		if (line.empty() || line[0] == '#')
			continue;
		std::istringstream ss(line);
		std::string kind, pkHex, ctxHex, msgHex, sigHex;
		int tc = 0, expected = 0;
		ss >> kind >> tc >> expected >> pkHex >> ctxHex >> msgHex >> sigHex;
		const std::vector<uint8_t> pk = FromHex(pkHex), ctx = FromHex(ctxHex), msg = FromHex(msgHex),
		                           sig = FromHex(sigHex);
		CHECK(pk.size() == SLHDSA_PUBLIC_KEY_BYTES);
		if (pk.size() != SLHDSA_PUBLIC_KEY_BYTES)
			continue;
		const uint8_t none = 0;
		const int got = slh_verify(msg.empty() ? &none : msg.data(), msg.size(), sig.empty() ? &none : sig.data(),
		    sig.size(), ctx.empty() ? &none : ctx.data(), ctx.size(), pk.data(), &slh_dsa_sha2_256s);
		if (got != expected)
			fprintf(stderr, "ACVP %s tcId %d: verify gave %d, expected %d\n", kind.c_str(), tc, got, expected);
		CHECK(got == expected);
		if (ctx.empty())
		{
			// the client's own check (empty context): the same answer
			emptyCtx++;
			CHECK(VerifySlhDsa(pk.data(), msg.data(), msg.size(), sig.data(), sig.size()) == (expected == 1));
		}
		else if (expected)
			CHECK(!VerifySlhDsa(pk.data(), msg.data(), msg.size(), sig.data(), sig.size())); // another context
		(kind == "sigGen" ? gen : expected ? pass : fail)++;
	}
	CHECK(pass == 2 && fail == 12 && gen == 14);
	CHECK(emptyCtx > 0);
	printf("SLH-DSA ACVP: %d sigVer pass, %d sigVer must-fail, %d sigGen signatures, %d with the empty context\n", pass,
	       fail, gen, emptyCtx);
}

// Stack and time of one verification: on a thread whose stack is painted first; the bytes changed are its use
struct VerifyRun
{
	const uint8_t *key;
	const std::string *msg, *sig;
	int rounds;
	bool ok;
	double ms;
};

static void *VerifyThread(void *p)
{
	VerifyRun &r = *(VerifyRun *)p;
	const auto t0 = std::chrono::steady_clock::now();
	r.ok = true;
	for (int i = 0; i < r.rounds; i++)
		r.ok = r.ok && VerifySlhDsa(r.key, r.msg->data(), r.msg->size(), r.sig->data(), r.sig->size());
	r.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / r.rounds;
	return nullptr;
}

static void MeasureVerify(const uint8_t *key, const std::string &msg, const std::string &sig)
{
	const size_t size = 4 * 1024 * 1024;
	void *stack = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	CHECK(stack != MAP_FAILED);
	if (stack == MAP_FAILED)
		return;
	memset(stack, 0xA5, size);
	VerifyRun r = {key, &msg, &sig, 5, false, 0};
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstack(&attr, stack, size);
	pthread_t t;
	CHECK(pthread_create(&t, &attr, VerifyThread, &r) == 0);
	pthread_join(t, nullptr);
	pthread_attr_destroy(&attr);
	size_t untouched = 0; // the stack grows down: count from its low end
	while (untouched < size && ((const uint8_t *)stack)[untouched] == 0xA5)
		untouched++;
	munmap(stack, size);
	const size_t used = size - untouched; // includes the thread's own start-up frames
	CHECK(r.ok);
	printf("SLH-DSA verify (this build): %.2f ms, stack %zu KB\n", r.ms, (used + 1023) / 1024);
	CHECK(used < 256 * 1024);
}

// A manifest signed by OpenSSL 3.5 with the test-only key (data/, make_fixtures.sh): accepted; any change rejected
static void TestSlhDsaFixture(const fs::path &data)
{
	const std::string msg = ReadFile(data / "test-manifest.json"), sig = ReadFile(data / "test-manifest.json.slhdsa");
	uint8_t key[SLHDSA_PUBLIC_KEY_BYTES], other[SLHDSA_PUBLIC_KEY_BYTES];
	CHECK(ParsePublicKey(Trim(ReadFile(data / "test-slhdsa.pub.hex")).c_str(), key));
	CHECK(ParsePublicKey(Trim(ReadFile(data / "test-slhdsa-other.pub.hex")).c_str(), other));
	CHECK(sig.size() == SLHDSA_SIGNATURE_BYTES);
	CHECK(msg == fixture::MakeTestRelease().manifest); // the release the flow tests serve
	CHECK(VerifySlhDsa(key, msg.data(), msg.size(), sig.data(), sig.size()));
	// public key: 128 hex digits only
	uint8_t k2[SLHDSA_PUBLIC_KEY_BYTES];
	const std::string hex = Trim(ReadFile(data / "test-slhdsa.pub.hex"));
	CHECK(!ParsePublicKey(hex.substr(0, 127).c_str(), k2));
	CHECK(!ParsePublicKey((hex + "0").c_str(), k2));
	CHECK(!ParsePublicKey(("x" + hex.substr(1)).c_str(), k2));
	CHECK(!ParsePublicKey("", k2) && !ParsePublicKey(nullptr, k2));
	CHECK(!ParsePublicKey("a69945cca320a9dc327585284d9a423d93950dbbf049627311e6c999aaf964d8", k2)); // an Ed25519 key
	// wrong key, empty, truncated, over-long, none
	CHECK(!VerifySlhDsa(other, msg.data(), msg.size(), sig.data(), sig.size()));
	CHECK(!VerifySlhDsa(key, msg.data(), msg.size(), sig.data(), 0));
	CHECK(!VerifySlhDsa(key, msg.data(), msg.size(), nullptr, 0));
	CHECK(!VerifySlhDsa(key, msg.data(), msg.size(), sig.data(), sig.size() - 1));
	CHECK(!VerifySlhDsa(key, msg.data(), msg.size(), sig.data(), 64)); // an Ed25519 signature's size
	{
		std::string longer = sig + '\0';
		CHECK(!VerifySlhDsa(key, msg.data(), msg.size(), longer.data(), longer.size()));
	}
	CHECK(!VerifySlhDsa(key, nullptr, 0, sig.data(), sig.size()));
	CHECK(!VerifySlhDsa(key, "", 0, sig.data(), sig.size()));
	CHECK(!VerifySlhDsa(key, msg.data(), msg.size() - 1, sig.data(), sig.size()));
	{
		std::string longer = msg + "\n";
		CHECK(!VerifySlhDsa(key, longer.data(), longer.size(), sig.data(), sig.size()));
	}
	// one bit changed in every n-byte element of the signature: R, each FORS secret and authentication path node, each
	// WOTS+ chain value and XMSS authentication node of all 8 layers (931 elements of 32 bytes)
	const size_t n = 32;
	int rejected = 0, elements = 0;
	for (size_t at = 0; at < sig.size(); at += n)
	{
		std::string bad = sig;
		const size_t byte = at + (elements * 7) % n;
		bad[byte] = (char)(bad[byte] ^ (1 << (elements % 8)));
		elements++;
		rejected += !VerifySlhDsa(key, msg.data(), msg.size(), bad.data(), bad.size());
	}
	CHECK(elements == 931 && rejected == elements);
	// the first and last bit of the signature
	for (size_t byte : {(size_t)0, sig.size() - 1})
		for (int bit : {0, 7})
		{
			std::string bad = sig;
			bad[byte] = (char)(bad[byte] ^ (1 << bit));
			CHECK(!VerifySlhDsa(key, msg.data(), msg.size(), bad.data(), bad.size()));
		}
	// one bit of the message (every 13th byte, and the last), of the public key (every byte: PK.seed and PK.root)
	std::vector<size_t> msgAt;
	for (size_t at = 0; at < msg.size(); at += 13)
		msgAt.push_back(at);
	msgAt.push_back(msg.size() - 1);
	for (size_t at : msgAt)
	{
		std::string bad = msg;
		bad[at] = (char)(bad[at] ^ (1 << (at % 8)));
		CHECK(!VerifySlhDsa(key, bad.data(), bad.size(), sig.data(), sig.size()));
	}
	const size_t msgFlips = msgAt.size();
	for (size_t i = 0; i < SLHDSA_PUBLIC_KEY_BYTES; i++)
	{
		uint8_t bad[SLHDSA_PUBLIC_KEY_BYTES];
		memcpy(bad, key, sizeof(bad));
		bad[i] ^= (uint8_t)(1 << (i % 8));
		CHECK(!VerifySlhDsa(bad, msg.data(), msg.size(), sig.data(), sig.size()));
	}
	printf("SLH-DSA OpenSSL 3.5 signature: accepted; rejected with %d signature elements, %zu message bytes, %zu key "
	       "bytes changed, wrong key, cut, longer, empty\n",
	       rejected, msgFlips, SLHDSA_PUBLIC_KEY_BYTES);
	MeasureVerify(key, msg, sig);
}

static std::vector<InstallStep> StageUpdate(Installer &inst)
{
	std::vector<InstallStep> steps;
	auto stage = [&](const char *path, const std::string &data, char kind) {
		std::string err;
		CHECK(inst.WriteStaged(path, data.data(), data.size(), err));
		steps.push_back({kind, path, data.size(), Sha256Hex(data.data(), data.size())});
	};
	stage("cl_dlls/client.so", "new client", 'F');
	stage("maps/new/added.bsp", "new map", 'F');
	stage("server.cfg", "our new cfg", 'N');
	steps.push_back({'D', "maps/old.bsp", 0, ""});
	return steps;
}

static void ExpectOriginal(const fs::path &g)
{
	CHECK(ReadFile(g / "cl_dlls/client.so") == "old client");
	CHECK(ReadFile(g / "maps/old.bsp") == "old map");
	CHECK(!fs::exists(g / "maps/new/added.bsp"));
	CHECK(!fs::exists(g / "cl_dlls/client.so.sbo-old"));
	CHECK(!fs::exists(g / "updater/apply.journal"));
	CHECK(ReadFile(g / "server.cfg") == "player's own");
}

static void ExpectUpdated(const fs::path &g)
{
	CHECK(ReadFile(g / "cl_dlls/client.so") == "new client");
	CHECK(ReadFile(g / "maps/new/added.bsp") == "new map");
	CHECK(!fs::exists(g / "maps/old.bsp"));
	CHECK(ReadFile(g / "server.cfg") == "player's own");
	CHECK(ReadFile(g / "server.cfg.new") == "our new cfg");
	CHECK(ReadFile(g / "keep.txt") == "keep");
	CHECK(!fs::exists(g / "updater/apply.journal"));
	CHECK(ReadFile(g / "updater/installed.json") == "{\"installed\":1}");
}

static void TestInstaller(const fs::path &root)
{
	std::string err;
	// 1. normal install, backups, cleanup
	{
		const fs::path g = MakeGame(root, "g1");
		Installer inst(g.u8string());
		const std::vector<InstallStep> steps = StageUpdate(inst);
		CHECK(inst.Apply(steps, "2.0.1", "{\"installed\":1}", err) == ApplyResult::Done);
		ExpectUpdated(g);
		CHECK(ReadFile(g / "cl_dlls/client.so.sbo-old") == "old client");
		CHECK(!fs::exists(g / "updater/staging"));
		CHECK(!inst.CleanupOld().empty());
		CHECK(!fs::exists(g / "cl_dlls/client.so.sbo-old"));
		CHECK(!fs::exists(g / "maps/old.bsp.sbo-old"));
		CHECK(inst.CleanupOld().empty());
		Manifest m;
		CHECK(!inst.ReadInstalled(m)); // "{"installed":1}" is not a manifest
		inst.WriteSkippedVersion("2.0.2");
		CHECK(inst.ReadSkippedVersion() == "2.0.2");
	}
	// 2. a step fails: everything undone
	for (int failAt = 0; failAt < 4; failAt++)
	{
		const fs::path g = MakeGame(root, "g2");
		Installer inst(g.u8string());
		const std::vector<InstallStep> steps = StageUpdate(inst);
		Installer::s_iTestFailStep = failAt;
		CHECK(inst.Apply(steps, "2.0.1", "{\"installed\":1}", err) == ApplyResult::Failed);
		Installer::s_iTestFailStep = -1;
		ExpectOriginal(g);
		CHECK(!fs::exists(g / "updater/installed.json"));
	}
	// 3. crash half-way, staged files intact: the next start finishes it
	for (int crashAt = 0; crashAt < 4; crashAt++)
	{
		const fs::path g = MakeGame(root, "g3");
		{
			Installer inst(g.u8string());
			const std::vector<InstallStep> steps = StageUpdate(inst);
			Installer::s_iTestCrashAfter = crashAt;
			inst.Apply(steps, "2.0.1", "{\"installed\":1}", err);
			Installer::s_iTestCrashAfter = -1;
		}
		Installer next(g.u8string());
		CHECK(next.Recover().find("finished") != std::string::npos);
		ExpectUpdated(g);
	}
	// 4. crash half-way with a damaged staged file: undone
	{
		const fs::path g = MakeGame(root, "g4");
		{
			Installer inst(g.u8string());
			const std::vector<InstallStep> steps = StageUpdate(inst);
			Installer::s_iTestCrashAfter = 1;
			inst.Apply(steps, "2.0.1", "{\"installed\":1}", err);
			Installer::s_iTestCrashAfter = -1;
		}
		WriteFile(g / "updater/staging/maps/new/added.bsp", "damaged");
		Installer next(g.u8string());
		CHECK(next.Recover().find("undone") != std::string::npos);
		ExpectOriginal(g);
	}
	// 5. a file in use: installed at the next start
	{
		const fs::path g = MakeGame(root, "g5");
		Installer inst(g.u8string());
		const std::vector<InstallStep> steps = StageUpdate(inst);
		Installer::s_TestLockedPath = "maps/old.bsp";
		CHECK(inst.Apply(steps, "2.0.1", "{\"installed\":1}", err) == ApplyResult::Deferred);
		CHECK(inst.HasPendingInstall());
		CHECK(inst.Recover().find("still in use") != std::string::npos);
		CHECK(ReadFile(g / "maps/old.bsp") == "old map");
		CHECK(ReadFile(g / "cl_dlls/client.so") == "new client");
		Installer::s_TestLockedPath.clear();
		CHECK(inst.Recover().find("finished") != std::string::npos);
		ExpectUpdated(g);
	}
	// 6. a damaged staged file is refused before anything changes
	{
		const fs::path g = MakeGame(root, "g6");
		Installer inst(g.u8string());
		const std::vector<InstallStep> steps = StageUpdate(inst);
		WriteFile(g / "updater/staging/cl_dlls/client.so", "evil");
		CHECK(inst.Apply(steps, "2.0.1", "{\"installed\":1}", err) == ApplyResult::Failed);
		CHECK(err.find("damaged") != std::string::npos);
		ExpectOriginal(g);
	}
	// 7. garbage journal
	{
		const fs::path g = MakeGame(root, "g7");
		WriteFile(g / "updater/apply.journal", "SBOUPDATE 1\nstep R 5 - ../../etc/passwd\nbegin\n");
		Installer inst(g.u8string());
		CHECK(inst.Recover().find("unreadable") != std::string::npos);
		ExpectOriginal(g);
	}
}

// Whole updates of release 3.0.0 (release_fixture.h) through the fake GitHub
static void TestUpdaterFlow(const fs::path &root, const fs::path &data, const std::string &notesOff)
{
	using namespace fixture;
	const TestRelease rel = MakeTestRelease();
	const std::string slh = ReadFile(data / "test-manifest.json.slhdsa");
	const std::string key = Trim(ReadFile(data / "test-slhdsa.pub.hex"));
	const std::string other = Trim(ReadFile(data / "test-slhdsa-other.pub.hex"));
	const std::string ed25519(64, '\x5A'); // the bridge's Ed25519 signature: never fetched by this client
	const std::string dl = DOWNLOAD;
	const std::string notes = "## New\n- thing";
	// the bridge release: manifest.json.sig (Ed25519, for games before 2.3.0) and manifest.json.slhdsa
	FakeHttp bridge = MakeServer(rel, "3.0.0", notes, {{"manifest.json.sig", ed25519}, {"manifest.json.slhdsa", slh}});
	std::vector<std::string> log;
	auto logger = [&](const std::string &l) { log.push_back(l); };
	auto installedOk = [&](Updater &u, FakeHttp &http) {
		u.Check(false);
		Pump(u);
		CHECK(u.GetState() == State::UpdateAvailable && u.CanInstall());
		u.StartUpdate();
		Pump(u);
		CHECK(u.GetState() == State::ReadyToInstall);
		u.Install();
		Pump(u);
		CHECK(u.GetState() == State::Installed);
		CHECK(std::find(http.urls.begin(), http.urls.end(), dl + "manifest.json.sig") == http.urls.end());
		CHECK(std::find(http.urls.begin(), http.urls.end(), dl + "manifest.json.slhdsa") != http.urls.end());
	};
	auto refused = [&](const char *name, FakeHttp http, const std::string &k, const char *error, bool canInstall) {
		const fs::path g = MakeGame(root, name);
		Updater u(MakeConfig(g, k, "2.3.0"), &http, logger);
		u.Check(false);
		Pump(u);
		CHECK(u.GetState() == State::UpdateAvailable);
		CHECK(u.CanInstall() == canInstall);
		u.StartUpdate();
		Pump(u);
		CHECK(u.GetState() == State::InstallFailed);
		if (u.GetError().find(error) == std::string::npos)
			fprintf(stderr, "%s: error \"%s\", expected \"%s\"\n", name, u.GetError().c_str(), error);
		CHECK(u.GetError().find(error) != std::string::npos);
		CHECK(IsUntouched(g));
		return http;
	};

	// offline: one failure, nothing else
	{
		const fs::path g = MakeGame(root, "offline");
		FakeHttp http = bridge;
		http.online = false;
		Updater u(MakeConfig(g, key, "2.3.0"), &http, logger);
		u.Check(false);
		Pump(u);
		CHECK(u.GetState() == State::Failed);
		CHECK(!u.TakeShowRequest());
		CHECK(!log.empty() && log.back().find("Update check failed") == 0);
	}
	// the bridge release: the whole update, step by step
	{
		const fs::path g = MakeGame(root, "flow");
		FakeHttp http = bridge;
		Updater u(MakeConfig(g, key, "2.3.0"), &http, logger);
		u.Check(false);
		Pump(u);
		CHECK(u.GetState() == State::UpdateAvailable);
		CHECK(u.TakeShowRequest());
		CHECK(u.CanInstall() && !u.GetResult().latest.installByHand);
		CHECK(RunsToPlain(u.ChangelogRuns()).find("3.0.0 - December 20, 2026\nNew\n\xE2\x80\xA2 thing") == 0);
		CHECK(RunsToPlain(u.ChangelogRuns()).find("Older changes") == std::string::npos);
		const int before = http.requests;
		u.StartUpdate();
		// the window's progress: no count while the manifest and its signature are on their way, then "Checking files
		// N / 4" from the worker (Frame is not called while waiting, so the state stays Preparing)
		CHECK(u.GetState() == State::Preparing && u.GetProgress().checkTotal == 0);
		for (int i = 0; i < 100 && u.GetState() == State::Preparing && u.GetProgress().checkTotal == 0; i++)
			u.Frame();
		CHECK(u.GetState() == State::Preparing && u.GetProgress().checkTotal == 4);
		for (int i = 0; i < 2000 && u.GetProgress().checkDone < 4; i++)
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		CHECK(u.GetProgress().checkDone == 4);
		Pump(u);
		CHECK(u.GetState() == State::ReadyToInstall);
		// keep.txt is unchanged: 3 files fetched (client, map, cfg beside) in one request, the zip link resolved once;
		// manifest.json + manifest.json.slhdsa before
		CHECK(u.GetProgress().filesTotal == 3 && u.GetProgress().filesDone == 3);
		CHECK(u.GetProgress().bytesDone == u.GetProgress().bytesTotal);
		CHECK(http.requests - before == 2 + 1 + 1);
		CHECK(std::find(http.urls.begin(), http.urls.end(), dl + "manifest.json.sig") == http.urls.end());
		u.Install();
		Pump(u);
		CHECK(u.GetState() == State::Installed);
		CHECK(IsUpdated(g));
		Manifest inst;
		Installer in(g.u8string());
		CHECK(in.ReadInstalled(inst) && inst.version == "3.0.0" && inst.files.size() == 4);
	}
	// a release after the bridge: no manifest.json.sig, the hidden "[no auto-update]" comment in the notes (for games
	// before 2.3.0): this game ignores that marker and installs; the comment is not shown
	{
		CHECK(notesOff.find("<!-- [no auto-update] -->") != std::string::npos);
		const fs::path g = MakeGame(root, "flow-slh");
		FakeHttp http = MakeServer(rel, "3.0.0", notesOff, {{"manifest.json.slhdsa", slh}});
		Updater u(MakeConfig(g, key, "2.3.0"), &http, logger);
		CHECK(!u.GetResult().latest.installByHand);
		installedOk(u, http);
		CHECK(IsUpdated(g));
		CHECK(RunsToPlain(u.ChangelogRuns()).find("no auto-update") == std::string::npos);
		CHECK(RunsToPlain(u.ChangelogRuns()).find("<!--") == std::string::npos);
	}
	// no manifest.json.slhdsa (a release signed only for older games): to install by hand, nothing downloaded
	{
		FakeHttp http = refused("no-slhdsa", MakeServer(rel, "3.0.0", notes, {{"manifest.json.sig", ed25519}}), key,
		    "installed by hand", false);
		CHECK(std::find(http.urls.begin(), http.urls.end(), dl + "manifest.json") == http.urls.end());
		const fs::path g = root / "no-slhdsa";
		FakeHttp h2 = MakeServer(rel, "3.0.0", notes, {{"manifest.json.sig", ed25519}});
		Updater u(MakeConfig(g, key, "2.3.0"), &h2, logger);
		u.Check(false);
		Pump(u);
		CHECK(u.GetResult().latest.installByHand);
		CHECK(!log.empty() && log.back().find("[install by hand: download it from the release page]") != std::string::npos);
	}
	// no manifest.json at all
	{
		FakeHttp http = MakeServer(rel, "3.0.0", notes, {{"manifest.json.slhdsa", slh}});
		http.files[std::string(API_BASE) + "/releases?per_page=30"] = [&] {
			std::string list = http.files[std::string(API_BASE) + "/releases?per_page=30"];
			const std::string asset = "{\"name\":\"manifest.json\",\"browser_download_url\":\"" + dl + "manifest.json\"},";
			list.erase(list.find(asset), asset.size());
			return list;
		}();
		refused("no-manifest", http, key, "installed by hand", false);
	}
	// "[install by hand]" in the title or the notes: honored even with every file signed
	refused("by-hand-title", MakeServer(rel, "3.0.0 [Install By Hand]", notes,
	    {{"manifest.json.sig", ed25519}, {"manifest.json.slhdsa", slh}}), key, "installed by hand", false);
	refused("by-hand-notes", MakeServer(rel, "3.0.0", notes + "\n<!-- [install by hand] -->",
	    {{"manifest.json.slhdsa", slh}}), key, "installed by hand", false);
	// the signature: another key, one bit changed, cut, longer than SLH-DSA's, larger than the 64 KB fetch limit
	refused("other-key", bridge, other, "signature does not match", true);
	{
		std::string bad = slh;
		bad[slh.size() / 2] ^= 0x10;
		refused("bit", MakeServer(rel, "3.0.0", notes, {{"manifest.json.slhdsa", bad}}), key, "signature does not match", true);
		refused("cut", MakeServer(rel, "3.0.0", notes, {{"manifest.json.slhdsa", slh.substr(0, slh.size() - 1)}}), key,
		    "signature does not match", true);
		refused("longer", MakeServer(rel, "3.0.0", notes, {{"manifest.json.slhdsa", slh + "x"}}), key,
		    "signature does not match", true);
		refused("ed25519-only", MakeServer(rel, "3.0.0", notes, {{"manifest.json.slhdsa", ed25519}}), key,
		    "signature does not match", true);
		refused("huge", MakeServer(rel, "3.0.0", notes, {{"manifest.json.slhdsa", slh + std::string(64 * 1024, 'x')}}),
		    key, "manifest.json.slhdsa: response too large", true);
		// the manifest changed after signing
		FakeHttp http = bridge;
		http.files[dl + "manifest.json"] = rel.manifest + " ";
		refused("manifest-changed", http, key, "signature does not match", true);
	}
	// a build without a key: notice only
	{
		const fs::path g = MakeGame(root, "nokey");
		FakeHttp http = bridge;
		Updater u(MakeConfig(g, "", "2.3.0"), &http, logger);
		u.Check(false);
		Pump(u);
		CHECK(u.GetState() == State::UpdateAvailable && !u.CanInstall());
		u.StartUpdate();
		CHECK(u.GetState() == State::InstallFailed && u.GetError() == "this build cannot install updates");
		CHECK(IsUntouched(g));
		Updater e(MakeConfig(g, std::string(64, 'a'), "2.3.0"), &http, logger); // an Ed25519-sized key
		e.Check(false);
		Pump(e);
		CHECK(!e.CanInstall());
	}
	// skip
	{
		const fs::path g = MakeGame(root, "skip");
		FakeHttp http = bridge;
		const Config now = MakeConfig(g, key, "2.3.0");
		Updater s(now, &http, nullptr);
		s.Check(false);
		Pump(s);
		s.SkipVersion();
		Updater t(now, &http, nullptr);
		t.Check(false);
		Pump(t);
		CHECK(t.GetState() == State::UpdateAvailable && !t.TakeShowRequest());
		t.Check(true);
		CHECK(t.GetState() == State::Checking && t.TakeShowRequest()); // the window opens at once, while checking
		Pump(t);
		CHECK(t.TakeShowRequest());
		// the start's check under way, then asked for: the window opens, and the skipped version shows
		Updater w(now, &http, nullptr);
		w.Check(false);
		CHECK(!w.TakeShowRequest());
		w.Check(true);
		CHECK(w.GetState() == State::Checking && w.TakeShowRequest());
		Pump(w);
		CHECK(w.GetState() == State::UpdateAvailable && w.TakeShowRequest());
	}
	// the group's request fails: its files one request each, the update goes on
	{
		const fs::path g = MakeGame(root, "flow4");
		FakeHttp h4 = bridge;
		h4.failRangeOver = 16;
		h4.ranges = 0;
		Updater r(MakeConfig(g, key, "2.3.0"), &h4, nullptr);
		r.Check(false);
		Pump(r);
		r.StartUpdate();
		Pump(r);
		CHECK(r.GetState() == State::ReadyToInstall);
		CHECK(r.GetProgress().filesDone == 3);
		CHECK(h4.ranges == 1 + 3);
		r.Install();
		Pump(r);
		CHECK(r.GetState() == State::Installed);
		CHECK(IsUpdated(g));
	}
	// a server that ignores ranges: refused
	{
		const fs::path g = MakeGame(root, "flow2");
		FakeHttp h3 = bridge;
		h3.ignoreRange = true;
		Updater r(MakeConfig(g, key, "2.3.0"), &h3, nullptr);
		r.Check(false);
		Pump(r);
		r.StartUpdate();
		Pump(r);
		CHECK(r.GetState() == State::InstallFailed);
		CHECK(IsUntouched(g));
	}
	// disabled build
	{
		Config off = MakeConfig(root / "off", key, "2.3.0");
		off.repo.clear();
		FakeHttp http = bridge;
		Updater d(off, &http, nullptr);
		d.Check(true);
		CHECK(d.GetState() == State::Disabled);
	}
}

int main(int argc, char **argv)
{
	if (argc < 7)
	{
		fprintf(stderr, "usage: updater_test <scratch> <deflate file> <plain file> <data dir> <notes.md> <notes-off.md>\n");
		return 2;
	}
	const fs::path root = argv[1], data = argv[4];
	TestJson();
	TestVersions();
	TestReleases();
	TestPaths();
	TestManifest();
	TestPlan();
	TestGroupRanges();
	TestCaseRename(root);
	TestMarkdown();
	TestChangelogNotes(argv[5]);
	TestHashesAndInflate(argv[2], argv[3]);
	TestSlhDsaAcvp(data / "acvp-slh-dsa-sha2-256s.txt");
	TestSlhDsaFixture(data);
	TestInstaller(root);
	TestUpdaterFlow(root, data, ReadFile(argv[6]));
	if (g_iFailures)
	{
		fprintf(stderr, "%d check(s) failed\n", g_iFailures);
		return 1;
	}
	printf("updater tests: all passed\n");
	return 0;
}
