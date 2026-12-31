// tests/char_width/run_test.sh: src/cl_dll/vgui2/sbo_char_width.h. The numbers are what the HL25 engine gave on Windows and
// Linux for the chat's font at hud_chat_fontsize 17 ("ascent": only whether it is 0), "drawn" is how far the engine moved
// on when it drew the character.
#include <locale.h>
#include <stdio.h>

#include "sbo_char_width.h"

struct Char
{
	wchar_t ch;
	int width, a, b, c, ascent, drawn;
};

static const Char WINDOWS[] = {
	{ L'a', 8, 0, 8, 0, 14, 8 }, { L' ', 4, 0, 2, 2, 14, 4 }, { L'W', 14, 0, 14, 0, 14, 14 }, { 0x4E2D, 15, 1, 12, 2, 14, 15 },
	{ 0xD83D, 0, 1, 11, 2, 14, 14 }, { 0xDE00, 0, 1, 11, 2, 14, 14 }, // both halves of an emoji
	{ 0x263A, 0, 3, 9, 2, 14, 14 }, { 0xFE0F, 0, 1, 11, 2, 14, 14 }, { 0xF600, 0, 1, 3, 4, 14, 8 }, { 0xE000, 0, 2, 8, 2, 14, 12 },
	{ L'\n', 0, 1, 11, 2, 14, 0 }, { L'\t', 0, 1, 11, 2, 14, 0 }, // control characters are never drawn
};

static const Char LINUX[] = {
	{ L'a', 8, 0, 8, 0, 14, 8 }, { L' ', 4, 0, 4, 0, 14, 4 }, { L'W', 13, 0, 13, 0, 14, 13 }, { 0x263A, 17, 0, 17, 0, 14, 17 },
	{ 0x1F600, 32, 0, 32, 0, 0, 0 }, { 0x4E2D, 32, 0, 32, 0, 0, 0 }, { 0xE000, 32, 0, 32, 0, 0, 0 }, // not in the fonts there
	{ 0xD83D, 0, 0, 32, 0, 0, 0 }, { 0xFE0F, 0, 0, 0, 0, 0, 0 }, { L'\n', 0, 0, 32, 0, 0, 0 },
	{ 0x1671, 32, 0, 32, 0, 14, 32 }, // the widest character of the font: as wide as a missing one, but drawn
};

struct Surface
{
	const Char *chars;
	int count;

	const Char &Find(int ch)
	{
		int i = 0;
		while (i < count - 1 && chars[i].ch != (wchar_t)ch)
			i++;
		return chars[i];
	}

	int GetCharacterWidth(int, int ch) { return Find(ch).width; }
	int GetFontAscent(int, wchar_t ch) { return Find(ch).ascent; }
	void GetCharABCwide(int, int ch, int &a, int &b, int &c) { a = Find(ch).a, b = Find(ch).b, c = Find(ch).c; }
};

template <int N>
static int Check(const char *system, const Char (&chars)[N], bool missingDrawsBox)
{
	int fails = 0;
	Surface surface = { chars, N };
	for (const Char &c : chars)
	{
		const int width = sbo::GetDrawnCharacterWidth(&surface, 1, c.ch, missingDrawsBox);
		if (width != c.drawn)
		{
			fprintf(stderr, "FAIL %s U+%04X: %d, drawn %d\n", system, (unsigned)c.ch, width, c.drawn);
			fails++;
		}
	}
	return fails;
}

int main()
{
	setlocale(LC_ALL, "");
	const int fails = Check("Windows", WINDOWS, true) + Check("Linux", LINUX, false);
	printf("%s: %d failed checks\n", fails ? "FAIL" : "PASS", fails);
	return fails ? 1 : 0;
}
