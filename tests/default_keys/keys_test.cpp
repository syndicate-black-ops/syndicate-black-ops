// Offline test of the default keys an existing config.cfg gets once (src/cl_dll/vgui2/sbo_default_keys.h,
// docs/DEFAULT_BINDS.md): keys and commands that are free, keys and commands in use, a folder that had its turn, and
// the binds of default.cfg itself (nothing is missing there).
#include "sbo_default_keys.h"

#include <cstdio>
#include <fstream>
#include <map>
#include <string>
#include <vector>

static int s_fails = 0;

static const std::string H = "bind \"h\" \"objectives\"\n";
static const std::string B = "bind \"b\" \"showbriefing\"\n";

using Binds = std::map<int, std::string>;

static std::vector<std::string> Keys(const Binds &binds)
{
	std::vector<std::string> keys(sboui::NUM_ENGINE_KEYS);
	for (const auto &b : binds)
		keys[b.first] = b.second;
	return keys;
}

static void Expect(const char *what, const Binds &binds, const std::string &want, bool given = false)
{
	const std::string got = sboui::MissingDefaultKeys(Keys(binds), given);
	if (got != want)
	{
		fprintf(stderr, "FAIL %s: got '%s', want '%s'\n", what, got.c_str(), want.c_str());
		s_fails++;
	}
}

static void Runs(const char *binding, const char *command, bool whole, bool want)
{
	if (sboui::BindingRunsCommand(binding, command, whole) != want)
	{
		fprintf(stderr, "FAIL '%s' runs '%s' (whole %d): want %d\n", binding ? binding : "(null)", command, whole, want);
		s_fails++;
	}
}

// default.cfg's one-letter binds (bind "h" "objectives")
static Binds DefaultCfg(const char *path)
{
	Binds binds;
	std::ifstream in(path);
	std::string line;
	while (std::getline(in, line))
	{
		char key[32], command[64];
		if (sscanf(line.c_str(), "bind \"%31[^\"]\" \"%63[^\"]\"", key, command) == 2 && !key[1])
			binds[(unsigned char)key[0]] = command;
	}
	return binds;
}

int main(int argc, char **argv)
{
	// the objectives, H
	Expect("H free, briefing on B", { { 'b', "showbriefing" }, { 'x', "radio" } }, H);
	Expect("H used by something else", { { 'h', "impulse 201" }, { 'b', "showbriefing" } }, "");
	Expect("objectives on another key", { { 'o', "objectives" }, { 'b', "showbriefing" } }, "");
	Expect("objectives on a mouse button, upper case", { { 241, "OBJECTIVES" }, { 'b', "showbriefing" } }, "");
	Expect("objectives in a multi-command binding", { { 'j', "cybereye; objectives" }, { 'b', "showbriefing" } }, "");
	Expect("a longer command is not objectives", { { 'j', "objectives_off" }, { 'b', "showbriefing" } }, H);

	// the map briefing, B
	Expect("B free, objectives on H", { { 'h', "objectives" }, { 'x', "radio" } }, B);
	Expect("B free, briefing on another key", { { 'h', "objectives" }, { 'n', "showbriefing" } }, "");
	Expect("B used by something else", { { 'h', "objectives" }, { 'b', "+duck" } }, "");
	Expect("B opens the radio menu", { { 'h', "objectives" }, { 'b', "radio" }, { 'x', "radio" } }, "");

	// both at once
	Expect("both free", {}, H + B);
	Expect("other keys only", { { 'x', "radio" }, { 'm', "changemodel" }, { 241, "+attack" } }, H + B);
	Expect("both keys used", { { 'h', "+use" }, { 'b', "+duck" } }, "");
	Expect("both commands on swapped keys", { { 'b', "objectives" }, { 'h', "showbriefing" } }, "");

	// once
	Expect("the folder had its turn, both free", {}, "", true);
	Expect("the folder had its turn, H free", { { 'b', "showbriefing" } }, "", true);

	// no list of keys: nothing
	if (!sboui::MissingDefaultKeys({}, false).empty())
	{
		fprintf(stderr, "FAIL no keys known: binds something\n");
		s_fails++;
	}

	// default.cfg has both keys
	const Binds cfg = argc > 1 ? DefaultCfg(argv[1]) : Binds();
	if (cfg.size() < 20 || !cfg.count('h') || !cfg.count('b'))
	{
		fprintf(stderr, "FAIL default.cfg: %zu one-letter binds read\n", cfg.size());
		s_fails++;
	}
	Expect("default.cfg", cfg, "");

	// what a binding runs
	Runs("+reload", "reload", true, true);
	Runs("+reload; say reloading", "reload", true, false);
	Runs("+reload; say reloading", "reload", false, true);
	Runs("say x;  +reload", "reload", false, true);
	Runs("+attack2", "attack", false, false);
	Runs("impulse 201", "impulse", false, true);
	Runs("obj", "objectives", false, false);
	Runs("", "radio", false, false);
	Runs(nullptr, "radio", false, false);
	Runs(";", "radio", false, false);

	if (s_fails)
	{
		fprintf(stderr, "%d failed\n", s_fails);
		return 1;
	}
	printf("default keys: ok\n");
	return 0;
}
