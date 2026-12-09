// A test release for the updater tests (updater_test.cpp: this tree's updater; old_client_test.cpp: the updater of
// earlier releases, tests/updater/old-clients): a fake GitHub (release list, assets, a redirect to an asset host, byte
// ranges), a small game folder, and release 3.0.0: a "zip" of stored files and its manifest.json. The manifest's
// bytes are fixed: data/test-manifest.json holds them, and data/test-manifest.json.slhdsa is their SLH-DSA signature
// by a test-only key whose public half is data/test-slhdsa.pub.hex (make_fixtures.sh; the private half is not kept).
// Only the updater's public API is used, the one every release since 2.0.0 has.

#ifndef SBO_UPDATER_RELEASE_FIXTURE_H
#define SBO_UPDATER_RELEASE_FIXTURE_H

#include "updater_client.h"
#include "updater_sha256.h"

#include <stdio.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace fixture
{
namespace fs = std::filesystem;
using namespace sbo_update;

inline std::string ReadFile(const fs::path &p)
{
	std::ifstream f(p, std::ios::binary);
	std::ostringstream ss;
	ss << f.rdbuf();
	return ss.str();
}

inline void WriteFile(const fs::path &p, const std::string &s)
{
	fs::create_directories(p.parent_path());
	std::ofstream f(p, std::ios::binary | std::ios::trunc);
	f << s;
}

inline std::string Hex(const uint8_t *b, size_t n)
{
	std::string s;
	char buf[3];
	for (size_t i = 0; i < n; i++)
	{
		snprintf(buf, sizeof(buf), "%02x", b[i]);
		s += buf;
	}
	return s;
}

//! A JSON string literal (quotes included)
inline std::string JsonQuote(const std::string &s)
{
	std::string o = "\"";
	for (unsigned char c : s)
	{
		if (c == '"' || c == '\\')
			o += std::string("\\") + (char)c;
		else if (c == '\n')
			o += "\\n";
		else if (c < 0x20)
		{
			char buf[8];
			snprintf(buf, sizeof(buf), "\\u%04x", c);
			o += buf;
		}
		else
			o += (char)c;
	}
	return o + "\"";
}

// A fake GitHub: the release list, assets, a redirect to an "asset host", byte ranges
class FakeHttp : public IHttp
{
public:
	std::map<std::string, std::string> files;
	std::map<std::string, std::string> redirects;
	bool online = true;
	bool ignoreRange = false;
	uint64_t failRangeOver = 0; //!< ranges longer than this fail (500); 0: none
	int requests = 0;
	int ranges = 0;
	std::vector<std::string> urls; //!< every URL asked for, in order
	bool Available() override { return true; }
	bool Start(const HttpRequest &req, std::string &err) override
	{
		requests++;
		urls.push_back(req.url);
		m_Res = HttpResult();
		m_bBusy = true;
		if (!online)
		{
			m_Res.error = "timed out";
			return true;
		}
		m_Res.ok = true;
		auto r = redirects.find(req.url);
		if (r != redirects.end())
		{
			m_Res.status = 302;
			m_Res.location = r->second;
			return true;
		}
		auto f = files.find(req.url);
		if (f == files.end())
		{
			m_Res.status = 404;
			return true;
		}
		if (req.range)
			ranges++;
		if (req.range && failRangeOver && req.rangeLast - req.rangeFirst + 1 > failRangeOver)
		{
			m_Res.status = 500;
			return true;
		}
		if (req.range && !ignoreRange)
		{
			m_Res.status = 206;
			m_Res.body = f->second.substr((size_t)req.rangeFirst, (size_t)(req.rangeLast - req.rangeFirst + 1));
		}
		else
		{
			m_Res.status = 200;
			m_Res.body = f->second;
		}
		if (req.maxBytes && m_Res.body.size() > req.maxBytes)
		{
			// Steam's HTTP: a body over the limit is a failed request
			m_Res = HttpResult();
			m_Res.error = "response too large";
		}
		(void)err;
		return true;
	}
	bool Poll(HttpResult &out) override
	{
		if (!m_bBusy)
			return false;
		m_bBusy = false;
		out = m_Res;
		return true;
	}
	void Cancel() override { m_bBusy = false; }

private:
	HttpResult m_Res;
	bool m_bBusy = false;
};

inline void Pump(Updater &u, int frames = 4000)
{
	for (int i = 0; i < frames; i++)
	{
		u.Frame();
		const State s = u.GetState();
		if (s != State::Checking && s != State::Preparing && s != State::Downloading && s != State::Installing)
			return;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
}

//! A game folder before the update
inline fs::path MakeGame(const fs::path &root, const char *name)
{
	const fs::path g = root / name;
	fs::remove_all(g);
	WriteFile(g / "keep.txt", "keep");
	WriteFile(g / "cl_dlls/client.so", "old client");
	WriteFile(g / "maps/old.bsp", "old map");
	WriteFile(g / "server.cfg", "player's own");
	return g;
}

constexpr const char RELEASE_TAG[] = "v3.0.0";
constexpr const char API_BASE[] = "https://api.github.com/repos/o/r";
constexpr const char DOWNLOAD[] = "https://github.com/o/r/releases/download/v3.0.0/";
constexpr const char ASSET_HOST[] = "https://assets.example/zip?sig=1";

struct TestRelease
{
	std::string zip, manifest;
};

//! Release 3.0.0: keep.txt as before, a new client and map, server.cfg kept (the player's), maps/old.bsp removed
inline TestRelease MakeTestRelease()
{
	struct F
	{
		const char *path;
		std::string data;
		bool keep;
	};
	const std::vector<F> files = {{"keep.txt", "keep", false}, {"cl_dlls/client.so", "client 3.0.0", false},
	                              {"maps/new.bsp", "a new map", false}, {"server.cfg", "cfg 3.0.0", true}};
	TestRelease r;
	r.zip = "PKZIPHEADER";
	r.manifest = "{\"format\":1,\"version\":\"3.0.0\",\"commit\":\"abc\",\"zip\":\"sbo-v3.0.0.zip\",\"zip_size\":ZIPSIZE,\"files\":[";
	for (size_t i = 0; i < files.size(); i++)
	{
		char buf[512];
		snprintf(buf, sizeof(buf),
		    "%s{\"path\":\"%s\",\"size\":%zu,\"sha256\":\"%s\",\"zip_offset\":%zu,\"zip_size\":%zu,\"method\":\"store\"%s}",
		    i ? "," : "", files[i].path, files[i].data.size(),
		    Sha256Hex(files[i].data.data(), files[i].data.size()).c_str(), r.zip.size(), files[i].data.size(),
		    files[i].keep ? ",\"keep_user_changes\":true" : "");
		r.manifest += buf;
		r.zip += files[i].data + "xx";
	}
	r.manifest += "],\"remove\":[{\"path\":\"maps/old.bsp\"}]}\n";
	r.manifest.replace(r.manifest.find("ZIPSIZE"), 7, std::to_string(r.zip.size()));
	return r;
}

//! The fake GitHub with release 3.0.0: title, notes and the signature assets given (name -> bytes); manifest.json
//! and the zip are always there
inline FakeHttp MakeServer(const TestRelease &rel, const std::string &title, const std::string &notes,
    const std::map<std::string, std::string> &sigs)
{
	FakeHttp http;
	const std::string dl = DOWNLOAD;
	std::string assets = "{\"name\":\"manifest.json\",\"browser_download_url\":\"" + dl + "manifest.json\"}";
	for (const auto &s : sigs)
		assets += ",{\"name\":\"" + s.first + "\",\"browser_download_url\":\"" + dl + s.first + "\"}";
	assets += ",{\"name\":\"sbo-v3.0.0.zip\",\"browser_download_url\":\"" + dl + "sbo-v3.0.0.zip\"}";
	http.files[std::string(API_BASE) + "/releases?per_page=30"] =
	    "[{\"tag_name\":\"v3.0.0\",\"name\":" + JsonQuote(title) + ",\"prerelease\":false,\"draft\":false,\"body\":" +
	    JsonQuote(notes) + ",\"html_url\":\"https://github.com/o/r/releases/tag/v3.0.0\","
	    "\"published_at\":\"2026-12-20T12:00:00Z\",\"assets\":[" + assets + "]}]";
	http.files[dl + "manifest.json"] = rel.manifest;
	for (const auto &s : sigs)
		http.files[dl + s.first] = s.second;
	http.redirects[dl + "sbo-v3.0.0.zip"] = ASSET_HOST;
	http.files[ASSET_HOST] = rel.zip;
	return http;
}

inline Config MakeConfig(const fs::path &game, const std::string &key, const std::string &installed)
{
	Config cfg;
	cfg.gameDir = game.u8string();
	cfg.repo = "o/r";
	cfg.publicKeyHex = key;
	cfg.installedVersion = installed;
	return cfg;
}

//! The game folder after release 3.0.0 is installed
inline bool IsUpdated(const fs::path &g)
{
	return ReadFile(g / "cl_dlls/client.so") == "client 3.0.0" && ReadFile(g / "maps/new.bsp") == "a new map" &&
	       !fs::exists(g / "maps/old.bsp") && ReadFile(g / "server.cfg") == "player's own" &&
	       ReadFile(g / "server.cfg.new") == "cfg 3.0.0" && ReadFile(g / "keep.txt") == "keep";
}

//! The game folder as MakeGame left it (nothing installed, nothing staged)
inline bool IsUntouched(const fs::path &g)
{
	return ReadFile(g / "cl_dlls/client.so") == "old client" && ReadFile(g / "maps/old.bsp") == "old map" &&
	       !fs::exists(g / "maps/new.bsp") && ReadFile(g / "server.cfg") == "player's own" &&
	       !fs::exists(g / "server.cfg.new") && !fs::exists(g / "updater/staging");
}
} // namespace fixture

#endif // SBO_UPDATER_RELEASE_FIXTURE_H
