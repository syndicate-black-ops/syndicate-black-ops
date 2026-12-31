//========= SBO: the dots of "... is typing..." in the chat =========//
//
// Purpose: the "..." at the end of the line that says who is typing is drawn as one, two and three dots in turn. Plain
//          C++ (no SDK or SBO headers) so tests/chat_typing/run_test.sh can build it alone.
//=================================================================//

#ifndef SBO_VGUI2_CHAT_TYPING_TEXT_H
#define SBO_VGUI2_CHAT_TYPING_TEXT_H

#include <math.h>
#include <wchar.h>

namespace sbo
{
constexpr double CHAT_TYPING_DOT_TIME = 0.4; // seconds for each number of dots

//! U+2026 at the end of a text becomes "...". Needs room for two more characters.
inline void ExpandTypingDots(wchar_t *text)
{
	const size_t length = wcslen(text);
	if (length > 0 && text[length - 1] == 0x2026)
		wcscpy(text + length - 1, L"...");
}

//! How many characters of a text to draw at a time (seconds): all of them, or up to its first, second or third last dot
//! when it ends with "...". Dots further in front, as in a shortened name, always stay.
inline int GetTypingTextLength(const wchar_t *text, double time)
{
	const int length = (int)wcslen(text);
	if (length < 3 || wcscmp(text + length - 3, L"...") != 0)
		return length;
	return length - 2 + (int)fmod(time / CHAT_TYPING_DOT_TIME, 3.0);
}
}

#endif
