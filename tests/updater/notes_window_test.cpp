// The release notes as the update window shows them (src/cl_dll/vgui2/sbo_update_window.cpp, CSboUpdateNotes): each
// text run of MarkdownToRuns goes through Widen (src/cl_dll/vgui2/sbo_ui_style.cpp, compiled into this test by
// run_test.sh) into RichText::InsertString. Built 32-bit like the game, with the SDK's Q_UTF8ToUnicode, ASan/UBSan.
//   - this tree's Widen keeps every run whole: the full text and every line break of the notes
//   - OldWiden, the conversion of the windows of 2.0.0 to 2.3.0, keeps at most 511 characters of a run: measured here,
//     the 2.3.0 notes' first entry shown cut at "That update is planne" without its line break, and
//     OLD_WINDOW_LINE_MAX (scripts/updater_release.py) checked against the measured limit
// argv[1]: scripts/updater_release.py notes 2.3.0, argv[2]: OLD_WINDOW_LINE_MAX

#include "updater_core.h"

#include <tier1/strtools.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace sbolook
{
std::wstring Widen(const char *utf8);
}
using sbolook::Widen;
using namespace sbo_update;

static int g_iFailures = 0;
#define CHECK(x)                                                                    \
	do                                                                              \
	{                                                                               \
		if (!(x))                                                                   \
		{                                                                           \
			fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #x); \
			g_iFailures++;                                                          \
		}                                                                           \
	} while (0)

//! Widen as the windows of 2.0.0 to 2.3.0 have it
static std::wstring OldWiden(const char *utf8)
{
	wchar_t buf[512];
	Q_UTF8ToUnicode(utf8 ? utf8 : "", buf, sizeof(buf));
	return buf;
}

//! The code points of valid UTF-8 (what a whole conversion gives with a 32-bit wchar_t)
static std::wstring Decode(const std::string &s)
{
	std::wstring out;
	for (size_t i = 0; i < s.size();)
	{
		const unsigned char c = (unsigned char)s[i];
		const int n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
		unsigned int cp = n == 1 ? c : n == 2 ? c & 0x1F : n == 3 ? c & 0x0F : c & 0x07;
		for (int k = 1; k < n && i + k < s.size(); k++)
			cp = (cp << 6) | ((unsigned char)s[i + k] & 0x3F);
		out += (wchar_t)cp;
		i += n;
	}
	return out;
}

static std::wstring Window(const std::vector<TextRun> &runs, std::wstring (*widen)(const char *))
{
	std::wstring out;
	for (const TextRun &r : runs)
		out += widen(r.text.c_str());
	return out;
}

int main(int argc, char **argv)
{
	if (argc != 3)
	{
		fprintf(stderr, "usage: notes_window_test <notes 2.3.0> <OLD_WINDOW_LINE_MAX>\n");
		return 2;
	}
	std::ifstream f(argv[1], std::ios::binary);
	std::stringstream ss;
	ss << f.rdbuf();
	const std::string md = ss.str();
	const int lineMax = atoi(argv[2]);
	CHECK(!md.empty() && lineMax > 0);

	// the old limit: the longest run the old conversion keeps whole
	size_t oldLimit = 0;
	for (size_t n = 1; n < 2000; n++)
		if (OldWiden(std::string(n, 'a').c_str()).size() == n)
			oldLimit = n;
	CHECK(oldLimit == 511);
	CHECK(OldWiden(std::string(600, 'a').c_str()).size() == 511);

	// this tree's Widen: any length, multi-byte characters, invalid bytes stay in the buffer
	const std::string big = std::string(100000, 'a') + "\xE2\x80\xA2\xF0\x9F\x98\x80\n";
	CHECK(Widen(big.c_str()) == Decode(big));
	CHECK(Widen(std::string(5000, '\xE9').c_str()).size() <= 5000);
	CHECK(Widen(std::string(5000, '\xF0').c_str()).size() <= 5000);
	CHECK(Widen(nullptr).empty() && Widen("").empty());

	// the 2.3.0 notes: every run whole, so the window holds the full text and every line break
	const std::vector<TextRun> runs = MarkdownToRuns(md);
	std::wstring full;
	for (const TextRun &r : runs)
		full += Decode(r.text);
	const std::wstring shown = Window(runs, Widen);
	CHECK(shown == full);
	const std::wstring end = L"which leaves time to update\n\x2022 Spectators can turn off the bars";
	CHECK(shown.find(end) != std::wstring::npos);
	size_t lines = 0, mdLines = 0;
	for (wchar_t c : shown)
		lines += c == L'\n' ? 1 : 0;
	for (const TextRun &r : runs)
		for (char c : r.text)
			mdLines += c == '\n' ? 1 : 0;
	CHECK(lines == mdLines && lines > 10);

	// the old window: the 2.3.0 notes' first entry cut at character 511 of its run, the next bullet on the same line
	const std::wstring oldShown = Window(runs, OldWiden);
	size_t cutRuns = 0;
	for (const TextRun &r : runs)
		cutRuns += Decode(r.text).size() > oldLimit ? 1 : 0;
	CHECK(cutRuns == 1);
	CHECK(oldShown.find(L"That update is planne\x2022 Spectators can turn off the bars") != std::wstring::npos);
	CHECK(oldShown.find(end) == std::wstring::npos);

	// OLD_WINDOW_LINE_MAX against the measured limit: a changelog line of 509 characters (the last of its group, so its
	// run also takes the blank line's break) shows whole in the old window, one of 510 does not; the release check's
	// limit is below that
	auto oldWhole = [&](size_t lineChars) {
		const std::string section = "### New\n\n- " + std::string(lineChars - 2, 'x') + "\n\n### Fixed\n\n- y\n";
		const std::vector<TextRun> r = MarkdownToRuns(section);
		return Window(r, OldWiden) == Window(r, Widen);
	};
	CHECK(oldWhole(509));
	CHECK(!oldWhole(510));
	CHECK(oldWhole((size_t)lineMax) && lineMax < 509);

	printf("notes window: %zu runs, %zu lines shown whole; the 2.0.0-2.3.0 window keeps %zu characters of a run "
	       "(a changelog line of at most 509), OLD_WINDOW_LINE_MAX %d\n",
	       runs.size(), lines, oldLimit, lineMax);
	if (g_iFailures)
	{
		fprintf(stderr, "notes window: %d check(s) failed\n", g_iFailures);
		return 1;
	}
	return 0;
}
