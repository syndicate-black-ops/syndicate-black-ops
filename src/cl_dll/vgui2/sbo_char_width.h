//========= SBO: the width a character is drawn with =========//
//
// Purpose: ISurface::GetCharacterWidth is wrong for a character the font doesn't have, such as an emoji. On Windows it
//          gives 0 and the engine draws a box; on Linux it gives the width of the font's widest character and the engine
//          draws nothing. Text after it was drawn over it or far behind it. Any other character: as GetCharacterWidth.
//          Included by the copy of the SDK's RichText.cpp (sbo_vgui2.cmake). No SDK headers of its own:
//          tests/char_width/run_test.sh builds it alone.
//=================================================================//

#ifndef SBO_VGUI2_SBO_CHAR_WIDTH_H
#define SBO_VGUI2_SBO_CHAR_WIDTH_H

#include <wctype.h>

namespace sbo
{
#ifdef _WIN32
constexpr bool MISSING_CHARACTER_DRAWS_BOX = true;
#else
constexpr bool MISSING_CHARACTER_DRAWS_BOX = false;
#endif

template <class Surface, class Font>
int GetDrawnCharacterWidth(Surface *surface, Font font, wchar_t ch, bool missingDrawsBox = MISSING_CHARACTER_DRAWS_BOX)
{
	const int width = surface->GetCharacterWidth(font, ch);
	if (!missingDrawsBox)
		return width != 0 && surface->GetFontAscent(font, ch) == 0 ? 0 : width; // no ascent: the font doesn't have it
	if (width != 0 || iswcntrl(ch))
		return width;

	int a = 0, b = 0, c = 0;
	surface->GetCharABCwide(font, ch, a, b, c);
	return a + b + c;
}
}

#endif
