// tests/html_motd/run_test.sh: src/cl_dll/vgui2/sbo_html.h (IsURL, IsHtml, CopyURL) and sbo_menu_session.h (the menus,
// and with them a web page, close when their game is over).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sbo_html.h"
#include "sbo_menu_session.h"

static int s_fails = 0;

#define CHECK(cond)                                                       \
	do                                                                    \
	{                                                                     \
		if (!(cond))                                                      \
		{                                                                 \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
			s_fails++;                                                    \
		}                                                                 \
	} while (0)

// one tick per letter: '-' no menu, 'm' menu open in the game, 'L' menu open, loading window up, 'd' menu open, not
// connected, 'l' no menu, loading window up. Gives the ticks (from 0) that closed the menus; they stay closed until a '-'
static int ClosedAt(const char *ticks)
{
	CSboMenuSession session;
	int closed = -1, count = 0;
	for (int i = 0; ticks[i]; i++)
	{
		const char c = ticks[i];
		if (session.Update(c == 'm' || c == 'L' || c == 'd', c != 'd', c == 'L' || c == 'l'))
		{
			closed = i;
			count++;
		}
	}
	return count > 1 ? -count : closed;
}

static void TestMenuSession()
{
	CHECK(ClosedAt("---mmmm---") == -1);  // closed by hand
	CHECK(ClosedAt("--mmmd") == 5);       // disconnect, kick, server gone
	CHECK(ClosedAt("--mmmL") == 5);       // map, changelevel, another server
	CHECK(ClosedAt("llLLLmmm") == -1);    // the MOTD comes while its own map's loading window is still up
	CHECK(ClosedAt("--LLmmm") == -1);     // the same, loading window and MOTD first seen in one tick
	CHECK(ClosedAt("llLLmmmd") == 7);     // and the game ends later
	CHECK(ClosedAt("llLLLd") == 5);       // connection lost while the loading window is still up
	CHECK(ClosedAt("--mmL-l-mmm") == 4);  // the next map's menu stays
	CHECK(ClosedAt("--m-d") == -1);       // opened without a server (nothing ended)
}

int main()
{
	using namespace sbohtml;

	TestMenuSession();

	// HTML
	CHECK(IsHtml("<html><body>hi</body></html>"));
	CHECK(IsHtml("<HTML>"));
	CHECK(IsHtml("  \r\n\t<html lang=\"en\">"));
	CHECK(IsHtml("\xEF\xBB\xBF<html>"));
	CHECK(IsHtml("<!DOCTYPE html><html>"));
	CHECK(IsHtml("<!doctype HTML>"));
	CHECK(IsHtml("<html/>"));
	CHECK(!IsHtml("<htmlx>"));
	CHECK(!IsHtml("<html"));
	CHECK(!IsHtml("Welcome to <html> land"));
	CHECK(!IsHtml("Welcome"));
	CHECK(!IsHtml(""));
	CHECK(!IsHtml(nullptr));
	CHECK(!IsHtml("<!doctype htm"));
	CHECK(!IsHtml("\xEF\xBB"));

	// URL
	CHECK(IsURL("http://example.com/motd.html"));
	CHECK(IsURL("HTTPS://example.com"));
	CHECK(IsURL("  https://example.com\n"));
	CHECK(IsURL("\xEF\xBB\xBFhttp://a"));
	CHECK(!IsURL("http://"));
	CHECK(!IsURL("http:///x"));
	CHECK(!IsURL("http:// x"));
	CHECK(!IsURL("ftp://example.com"));
	CHECK(!IsURL("Visit http://example.com"));
	CHECK(!IsURL("htt"));
	CHECK(!IsURL(""));
	CHECK(!IsURL(nullptr));

	// IsFileURLOf
	CHECK(IsFileURLOf("file:///C:/Half-Life/syndicate/maps/co_x.htm", "maps/co_x.htm"));
	CHECK(IsFileURLOf("file:///home/a%20b/syndicate_downloads/maps/co_x.htm", "maps/co_x.htm"));
	CHECK(IsFileURLOf("file:///co_x.htm", "co_x.htm"));
	CHECK(!IsFileURLOf("file:///C:/Half-Life/syndicate/motd_temp.html", "maps/co_x.htm"));
	CHECK(!IsFileURLOf("file:///C:/syndicate/maps/co_x.htm.htm", "maps/co_x.htm"));
	CHECK(!IsFileURLOf("https://example.com/maps/co_x.htm", "maps/co_x.htm"));
	CHECK(!IsFileURLOf("http://example.com/file:///co_x.htm", "maps/co_x.htm"));
	CHECK(!IsFileURLOf("about:blank", "maps/co_x.htm"));
	CHECK(!IsFileURLOf("file:///", ""));
	CHECK(!IsFileURLOf("", "maps/co_x.htm"));
	CHECK(!IsFileURLOf(nullptr, "maps/co_x.htm"));
	CHECK(!IsFileURLOf("file:///co_x.htm", nullptr));

	// CopyURL
	char buf[32];
	CHECK(CopyURL("  http://example.com/x \r\n", buf, sizeof(buf)) && !strcmp(buf, "http://example.com/x"));
	CHECK(!CopyURL("http://example.com/a-very-long-path-that-does-not-fit", buf, sizeof(buf)) && buf[0] == 0);
	CHECK(CopyURL("", buf, sizeof(buf)) && buf[0] == 0);
	CHECK(!CopyURL("x", buf, 0));
	CHECK(!CopyURL(nullptr, buf, sizeof(buf)) && buf[0] == 0);
	char one[1];
	CHECK(CopyURL("   ", one, sizeof(one)) && one[0] == 0);
	CHECK(!CopyURL("a", one, sizeof(one)));

	// random and truncated input: every prefix of every case, in exactly-sized heap buffers (ASan sees overreads)
	const char *cases[] = {"<!DOCTYPE html>", "<html>", "\xEF\xBB\xBF  <html>", "https://x.y/z", "http://", "<!doc"};
	for (const char *c : cases)
	{
		size_t len = strlen(c);
		for (size_t n = 0; n <= len; n++)
		{
			char *p = (char *)malloc(n + 1);
			memcpy(p, c, n);
			p[n] = 0;
			(void)IsHtml(p);
			(void)IsURL(p);
			char out[64];
			(void)CopyURL(p, out, sizeof(out));
			free(p);
		}
	}
	srand(1);
	for (int i = 0; i < 200000; i++)
	{
		size_t n = (size_t)(rand() % 24);
		char *p = (char *)malloc(n + 1);
		for (size_t k = 0; k < n; k++)
		{
			static const char alphabet[] = "<>!/ \t\r\nhtmlHTMLdoctypeDOCTYPEs:\xEF\xBB\xBF";
			p[k] = alphabet[rand() % (sizeof(alphabet) - 1)];
		}
		p[n] = 0;
		(void)IsHtml(p);
		(void)IsURL(p);
		char out[8];
		(void)CopyURL(p, out, sizeof(out));
		free(p);
	}

	if (s_fails)
	{
		fprintf(stderr, "%d check(s) failed\n", s_fails);
		return 1;
	}
	printf("PASS\n");
	return 0;
}
