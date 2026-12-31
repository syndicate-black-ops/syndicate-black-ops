// tests/chat_typing/run_test.sh: src/cl_dll/vgui2/chat_typing_text.h, which part of "... is typing..." is drawn when.
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>

#include "chat_typing_text.h"

static int s_fails = 0;

#define CHECK(cond, what)                                                                  \
	do                                                                                     \
	{                                                                                      \
		if (!(cond))                                                                       \
		{                                                                                  \
			fprintf(stderr, "FAIL %s:%d: %s: %ls\n", __FILE__, __LINE__, #cond, (what).c_str()); \
			s_fails++;                                                                     \
		}                                                                                  \
	} while (0)

static std::wstring Shown(const std::wstring &text, double time)
{
	return text.substr(0, sbo::GetTypingTextLength(text.c_str(), time));
}

static std::wstring Replace(std::wstring text, const wchar_t *from, const std::wstring &to)
{
	const size_t at = text.find(from);
	return at == std::wstring::npos ? text : text.replace(at, wcslen(from), to);
}

// the text before the dots at its end never changes: one, two, three dots, 0.4 s each, then one again
static void CheckDots(const std::wstring &text)
{
	CHECK(text.size() > 3 && text.compare(text.size() - 3, 3, L"...") == 0, text);
	const std::wstring still = text.substr(0, text.size() - 3);
	for (int round = 0; round < 120000; round += 9999) // also after a day and a half
	{
		CHECK(Shown(text, round * 1.2 + 0.01) == still + L".", text);
		CHECK(Shown(text, round * 1.2 + 0.39) == still + L".", text);
		CHECK(Shown(text, round * 1.2 + 0.41) == still + L"..", text);
		CHECK(Shown(text, round * 1.2 + 0.79) == still + L"..", text);
		CHECK(Shown(text, round * 1.2 + 0.81) == text, text);
		CHECK(Shown(text, round * 1.2 + 1.19) == text, text);
	}
}

static void CheckStill(const std::wstring &text)
{
	for (double time = 0; time < 3; time += 0.05)
		CHECK(Shown(text, time) == text, text);
}

int main(int argc, char **argv)
{
	setlocale(LC_ALL, "");
	FILE *f = argc > 1 ? fopen(argv[1], "r") : nullptr;
	if (!f)
		return 2;

	int lines = 0, still = 0;
	char line[512];
	while (fgets(line, sizeof(line), f))
	{
		wchar_t wide[512];
		if (mbstowcs(wide, line, 512) == (size_t)-1)
			return 2;
		std::wstring text(wide);
		text.erase(text.find_last_not_of(L"\r\n") + 1);
		const std::wstring token = text.substr(text.find(L'\t') + 1, text.rfind(L'\t') - text.find(L'\t') - 1);
		text.erase(0, text.rfind(L'\t') + 1);
		lines++;

		// two names, a shortened one, names with dots of their own
		for (const wchar_t *name : { L"Max Power", L"Averyveryverylongna...", L"...", L"dot." })
		{
			std::wstring full = Replace(text, L"%s1", token == L"count" ? L"12" : name);
			full = Replace(Replace(full, L"%s2", name), L"%s3", L"3");
			if (full.back() == L'.')
				CheckDots(full);
			else
			{
				CHECK(token == L"count", full);
				CheckStill(full);
				still++;
			}
		}
	}
	fclose(f);
	CHECK(lines == 9 * 4, std::to_wstring(lines));
	CHECK(still == 4, std::to_wstring(still)); // the number is last in Russian

	// U+2026 counts as three dots, at the end only
	wchar_t dots[16] = L"a\u2026b\u2026";
	sbo::ExpandTypingDots(dots);
	CHECK(std::wstring(dots) == L"a\u2026b...", std::wstring(dots));
	CheckDots(dots);
	for (const wchar_t *text : { L"", L".", L"..", L"a..", L"Max... types", L"a\u2026b" })
	{
		wchar_t copy[32];
		wcscpy(copy, text);
		sbo::ExpandTypingDots(copy);
		CHECK(std::wstring(copy) == text, std::wstring(text));
		CheckStill(text);
	}

	printf("%s: %d texts, %d failed checks\n", s_fails ? "FAIL" : "PASS", lines, s_fails);
	return s_fails ? 1 : 0;
}
