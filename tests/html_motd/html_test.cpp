// tests/html_motd/run_test.sh: src/cl_dll/vgui2/sbo_html.h (IsURL, IsHtml, CopyURL, AsksForKeyboard, MayOpen), sbo_menu_session.h
// (the menus, and with them a web page, close when their game is over) and sbo_page_keyboard.h (a map's page gives the
// keyboard back, and gets the right click and its release).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <initializer_list>

#include "sbo_html.h"
#include "sbo_menu_session.h"
#include "sbo_page_keyboard.h"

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

static CSboPageKeyboard::State InGame()
{
	CSboPageKeyboard::State s;
	s.shown = s.mapPage = s.gameFocused = s.connected = true;
	s.spawns = 3;
	return s;
}

static void TestPageKeyboard()
{
	typedef CSboPageKeyboard::State State;
	// every single thing that ends it, from a page that has had the keyboard for a while
	void (*const ends[])(State &) = {
	    [](State &s) { s.shown = false; },        // the window closed, the main menu, the console
	    [](State &s) { s.mapPage = false; },      // the browser went on to another page
	    [](State &s) { s.gameFocused = false; },  // Alt+Tab
	    [](State &s) { s.connected = false; },    // disconnect
	    [](State &s) { s.numberMenu = true; },    // a vote or another menu for the number keys
	    [](State &s) { s.pageFocused = false; },  // another window took the focus
	    [](State &s) { s.dead = true; },          // the player died
	    [](State &s) { s.intermission = true; },  // the end of the map
	    [](State &s) { s.spawns++; },             // a respawn, the start of a round
	};
	for (auto end : ends)
	{
		CSboPageKeyboard k;
		State s = InGame();
		CHECK(k.Take(s, 10.0) && k.IsHeld());
		CHECK(!k.MustGiveBack(s, 10.02)); // the focus comes a frame later
		s.pageFocused = true;
		for (double t = 10.05; t < 60.0; t += 0.5)
			CHECK(!k.MustGiveBack(s, t));
		CHECK(!k.Take(s, 61.0)); // a second click changes nothing
		State e = s;
		end(e);
		CHECK(k.MustGiveBack(e, 62.0));
		CHECK(k.MustGiveBack(e, 62.02)); // until it is done
		k.Release();
		CHECK(!k.IsHeld() && !k.MustGiveBack(e, 62.1) && !k.MustGiveBack(s, 63.0));
	}
	// never taken where it could not be kept
	for (int i = 0; i < 5; i++)
	{
		CSboPageKeyboard k;
		State s = InGame();
		ends[i](s);
		CHECK(!k.Take(s, 1.0) && !k.IsHeld() && !k.MustGiveBack(s, 2.0));
	}
	// the focus never came
	CSboPageKeyboard k;
	State s = InGame();
	CHECK(k.Take(s, 5.0) && !k.MustGiveBack(s, 5.2) && k.MustGiveBack(s, 5.3));
	// a dead player reads the briefing: the respawn ends it
	k.Release();
	s.dead = true;
	CHECK(k.Take(s, 7.0));
	s.pageFocused = true;
	CHECK(!k.MustGiveBack(s, 8.0));
	s.dead = false;
	CHECK(k.MustGiveBack(s, 9.0));
}

static void TestRightClick()
{
	typedef CSboPageKeyboard::State State;
	State s = InGame();
	CHECK(CSboPageKeyboard::IsRightClickForPage(s));
	s.mapPage = false; // a MOTD, a web address, a map's page without the line, a page the browser went on to
	CHECK(!CSboPageKeyboard::IsRightClickForPage(s));
	s = InGame();
	s.shown = false;
	CHECK(!CSboPageKeyboard::IsRightClickForPage(s));
	// with and without the keyboard, which stays where it is
	CSboPageKeyboard k;
	s = InGame();
	CHECK(k.Take(s, 1.0));
	s.pageFocused = true;
	CHECK(!k.MustGiveBack(s, 1.1) && CSboPageKeyboard::IsRightClickForPage(s) && k.IsHeld() && !k.MustGiveBack(s, 1.2));
	k.Release();
	s.numberMenu = s.dead = true;
	CHECK(CSboPageKeyboard::IsRightClickForPage(s) && !k.IsHeld());
}

static void TestRightButton()
{
	// one letter per tick: 'P' a press in the page, 'R' its release over the page, '1' the button is down, '0' up. Gives the
	// releases sent for a missing one
	const auto sent = [](const char *ticks) {
		CSboPageRightButton b;
		int n = 0;
		for (; *ticks; ticks++)
		{
			if (*ticks == 'P')
				b.Press();
			else if (*ticks == 'R')
				b.Release();
			else if (b.IsReleaseMissing(*ticks == '1'))
			{
				b.Release();
				n++;
			}
		}
		return b.IsDown() ? -1 : n;
	};
	CHECK(sent("000P1111R0000000") == 0);   // a click
	CHECK(sent("P1100R000000") == 0);       // its release comes to the panel two ticks after the button
	CHECK(sent("P111111110000000") == 1);   // released outside the page
	CHECK(sent("P1110000000001110000") == 1); // and pressed again there
	CHECK(sent("P110000000P11R000000") == 1); // then a click
	CHECK(sent("P110000000P110000000") == 2);
	CHECK(sent("P0R0P0R00P0R000") == 0);    // clicks that no tick saw down
	CHECK(sent("1111000000") == 0);         // a press that was not the page's
	CHECK(sent("P1111") == -1);             // held
}

static void TestAsksForKeyboard()
{
	using sbohtml::AsksForKeyboard;
	CHECK(AsksForKeyboard("<html><head><meta name=\"sbo-keyboard\" content=\"yes\"></head><body>"));
	CHECK(AsksForKeyboard("<!DOCTYPE html>\r\n<META CONTENT='Yes' NAME = SBO-Keyboard />"));
	CHECK(AsksForKeyboard("<meta charset=utf-8><title>a <b> c</title><meta\nname=sbo-keyboard\ncontent=yes>"));
	CHECK(AsksForKeyboard("<meta name=\"a>b\" content='<body'><meta name=\"sbo-keyboard\" content=\"yes\">"));
	CHECK(!AsksForKeyboard("<html><body><meta name=\"sbo-keyboard\" content=\"yes\">"));
	CHECK(!AsksForKeyboard("<!-- <meta name=\"sbo-keyboard\" content=\"yes\"> --><body>"));
	CHECK(!AsksForKeyboard("<script>x = '<meta name=\"sbo-keyboard\" content=\"yes\">'</script>"));
	CHECK(!AsksForKeyboard("<meta name=\"sbo-keyboard\" content=\"no\">"));
	CHECK(!AsksForKeyboard("<meta name=\"sbo-keyboard\">"));
	CHECK(!AsksForKeyboard("<meta name=\"sbo-keyboard-x-and-more\" content=\"yes\">"));
	CHECK(!AsksForKeyboard("<meta name=\"sbo-keyboard\" content=\"yes, but\">"));
	CHECK(!AsksForKeyboard("<metaname=\"sbo-keyboard\" content=\"yes\">"));
	CHECK(!AsksForKeyboard("sbo-keyboard yes"));
	CHECK(!AsksForKeyboard(""));
	CHECK(!AsksForKeyboard(nullptr));
}

static void TestMayOpen()
{
	using namespace sbohtml;
	const char *const folder = "file:///C:/Program%20Files/syndicate/maps/";
	// the web, the page's own folder, what the page makes itself
	const char *const open[] = {"http://example.com/", "HTTPS://example.com/a?b=steam://x", "about:blank", "about:blank#x",
	    "about:srcdoc", "data:text/html,hi", "blob:null/1-2", "file:///C:/Program%20Files/syndicate/maps/co_x.htm",
	    "file:///C:/Program%20Files/syndicate/maps/co_x_2.htm?a=../b#../c", "file:///C:/Program%20Files/syndicate/maps/co_x/a%20b.htm",
	    "file:///C:/Program%20Files/syndicate/maps/a..b/..c/d../...", "file:///C:/Program%20Files/syndicate/maps/"};
	for (const char *url : open)
		CHECK(MayOpen(url, folder));
	// other programs, other files
	const char *const refused[] = {"steam://open/games", "Steam://run/70", "mailto:a@example.com", "tel:1", "javascript:alert(1)",
	    "ftp://example.com/", "hl2://x", "ms-settings:", "view-source:http://example.com/", "about:config", "about:blankx", "chrome://version",
	    "file:///C:/Program%20Files/syndicate/config.cfg", "file:///C:/Program%20Files/syndicate/maps", "file:///etc/passwd",
	    "file://server/share/x.htm", "file:////server/share/x.htm", "file:///C:/Program%20Files/syndicate/maps2/x.htm",
	    "file:///C:/Program%20Files/syndicate/maps/../config.cfg", "file:///C:/Program%20Files/syndicate/maps/%2e%2E/config.cfg",
	    "file:///C:/Program%20Files/syndicate/maps/a/..%2f..%2Fconfig.cfg", "file:///C:/Program%20Files/syndicate/maps/..%5Cconfig.cfg",
	    "file:///C:/Program%20Files/syndicate/maps/..\\config.cfg", "file:///C:/Program%20Files/syndicate/maps/a/..", "http", "http:", "", nullptr};
	for (const char *url : refused)
		CHECK(!MayOpen(url, folder));
	// the game folder on a network path
	CHECK(MayOpen("file://server/syndicate/maps/co_x_2.htm", "file://server/syndicate/maps/"));
	CHECK(!MayOpen("file://server/syndicate/config.cfg", "file://server/syndicate/maps/"));
	CHECK(!MayOpen("file://other/syndicate/maps/co_x.htm", "file://server/syndicate/maps/"));
	// a page from the web has no folder
	CHECK(!MayOpen("file:///C:/Program%20Files/syndicate/maps/co_x.htm", ""));
	CHECK(MayOpen("https://example.com/", ""));

	// every prefix, in exactly-sized heap buffers
	for (const char *url : {open[7], open[10], refused[19], refused[20], "file:///C:/Program%20Files/syndicate/maps/%2", "about:srcdoc"})
	{
		for (size_t n = 0; n <= strlen(url); n++)
		{
			char *p = (char *)malloc(n + 1);
			memcpy(p, url, n);
			p[n] = 0;
			(void)MayOpen(p, folder);
			(void)IsFileURLOf(p, "maps/co_x.htm");
			free(p);
		}
	}
}

int main()
{
	using namespace sbohtml;

	TestMenuSession();
	TestPageKeyboard();
	TestRightClick();
	TestRightButton();
	TestAsksForKeyboard();
	TestMayOpen();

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
	CHECK(IsFileURLOf("file:///C:/syndicate/maps/co_x.htm#part/2", "maps/co_x.htm"));
	CHECK(IsFileURLOf("file:///C:/syndicate/maps/co_x.htm?a=1/2#b", "maps/co_x.htm"));
	CHECK(!IsFileURLOf("file:///C:/other.htm?/co_x.htm", "maps/co_x.htm"));
	CHECK(!IsFileURLOf("file:///?co_x.htm", "co_x.htm"));
	CHECK(!IsFileURLOf("file:///C:/syndicate/maps/co_x.html", "maps/co_x.htm"));
	CHECK(!IsFileURLOf("file:///C:/syndicate/maps/co_x.ht", "maps/co_x.htm"));
	CHECK(IsFileURLOf("file:///C:/syndicate/maps/co_x%27s.htm", "maps/co_x's.htm"));
	CHECK(!IsFileURLOf("file:///C:/syndicate/maps/co_x%2", "maps/co_x's.htm"));
	CHECK(!IsFileURLOf("file:///C:/syndicate/maps/a%2Fco_x.htm", "maps/co_x.htm"));
	CHECK(IsFileURLOf("file:///c:/syndicate/maps/co_x.htm", "maps/CO_X.htm"));
	CHECK(IsFileURLOf("file://server/games/syndicate/maps/co_x.htm", "maps/co_x.htm"));
	CHECK(!IsFileURLOf("file://co_x.htm", "maps/co_x.htm"));
	CHECK(!IsFileURLOf("file://?/co_x.htm", "maps/co_x.htm"));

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
	const char *cases[] = {"<!DOCTYPE html>", "<html>", "\xEF\xBB\xBF  <html>", "https://x.y/z", "http://", "<!doc",
	    "<!-- a --><meta charset=x><title>t</title><meta name=\"sbo-keyboard\" content = 'yes' /><body>"};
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
			CHECK(AsksForKeyboard(p) == (len > 60 && n >= strlen("<!-- a --><meta charset=x><title>t</title><meta name=\"sbo-keyboard\" content = 'yes")));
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

	for (int i = 0; i < 200000; i++)
	{
		static const char *const words[] = {"<", ">", "<!--", "-->", "<meta", "<body", "<title>", "</title>", "<script", "</script", " ",
		    "/", "=", "\"", "'", "name", "content", "sbo-keyboard", "yes", "x", "\n"};
		char text[256] = "";
		for (int n = rand() % 14; n > 0; n--)
			strcat(text, words[rand() % (sizeof(words) / sizeof(words[0]))]);
		char *p = (char *)malloc(strlen(text) + 1);
		strcpy(p, text);
		if (AsksForKeyboard(p))
			CHECK(strstr(p, "<meta") && strstr(p, "sbo-keyboard") && strstr(p, "yes"));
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
