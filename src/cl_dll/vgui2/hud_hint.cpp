//========= SBO VGUI2: env_hudhint key hints =========//
//
// Purpose: see hud_hint.h.
//=================================================================//

#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include <tier1/strtools.h>
#include <tier2/tier2.h>
#include <FileSystem.h>
#include <KeyValues.h>
#include <vgui/ILocalize.h>
#include <vgui/IPanel.h>
#include <vgui/IScheme.h>
#include <vgui/ISurface.h>
#include <vgui/ISystem.h>
#include <vgui_controls/Controls.h>

#include "client_vgui.h"
#include "client_viewport.h"
#include "hud_hint.h"
#include "sbo_bridge.h"
#include "sbo_key_bindings.h"
#include "sbo_menus.h"
#include "vgui2_api.h"

#define GAMETIMER_RES VGUI2_ROOT_DIR "resource/gametimer.res"

namespace sbo
{
// sbo_hud_hint_bridge.cpp (SBO world): the local player is alive and not observing
bool IsLocalPlayerInPlay();
} // namespace sbo

namespace
{
// the game_timer's fades (hud_game_timer.cpp: Source's GenericGameTimerShow / Close)
constexpr float SHOWN_ALPHA = 220.0f;
constexpr float SHOW_TIME = 0.15f;
constexpr float CLOSE_TIME = 0.25f;

// 640x480 units: gap from the right edge of the screen, between two boxes, between key and description
constexpr float RIGHT_MARGIN = 8.0f;
constexpr float BOX_GAP = 4.0f;
constexpr float KEY_GAP = 6.0f;

struct MsgReader
{
	const unsigned char *data;
	int size;
	int pos;

	int ReadByte()
	{
		if (pos + 1 > size)
		{
			pos = size + 1;
			return 0;
		}
		return data[pos++];
	}

	int ReadShort()
	{
		if (pos + 2 > size)
		{
			pos = size + 1;
			return 0;
		}
		short value = (short)(data[pos] | (data[pos + 1] << 8));
		pos += 2;
		return value;
	}

	void ReadString(char *buf, int bufSize)
	{
		int n = 0;
		while (pos < size)
		{
			char c = (char)data[pos++];
			if (!c)
				break;
			if (n < bufSize - 1)
				buf[n++] = c;
		}
		buf[n] = '\0';
	}
};

int MsgFunc_HudHint(const char *pszName, int iSize, void *pbuf)
{
	if (CHudHint::Get())
		CHudHint::Get()->OnMessage(static_cast<const unsigned char *>(pbuf), iSize);
	return 1;
}

// One line: new lines (also a typed backslash-n) and tabs become spaces
void MakeOneLine(wchar_t *text)
{
	wchar_t *out = text;
	for (const wchar_t *in = text; *in; in++)
	{
		if (in[0] == L'\\' && (in[1] == L'n' || in[1] == L'N'))
		{
			*out++ = L' ';
			in++;
		}
		else if (*in == L'\n' || *in == L'\t')
			*out++ = L' ';
		else if (*in != L'\r')
			*out++ = *in;
	}
	*out = 0;
}

int TextWidth(vgui2::HFont font, const wchar_t *text)
{
	int wide = 0;
	for (const wchar_t *c = text; *c; c++)
		wide += vgui2::surface()->GetCharacterWidth(font, *c);
	return wide;
}
} // namespace

CHudHint *CHudHint::s_pInstance = nullptr;

CHudHint *CHudHint::Create(vgui2::Panel *pParent)
{
	if (!s_pInstance)
		s_pInstance = new CHudHint(pParent);
	return s_pInstance;
}

CHudHint::CHudHint(vgui2::Panel *pParent)
    : BaseClass(pParent, "HudHint")
{
	s_pInstance = this;

	SetKeyBoardInputEnabled(false);
	SetMouseInputEnabled(false);
	SetPaintBackgroundEnabled(true);
	SetProportional(false); // fonts and sizes from the screen height (CreateFonts), as the game_timer's

	if (sboui::GetScheme())
		SetScheme(sboui::GetScheme());

	LoadLayout();

	SetBounds(0, 0, 640, 480); // OnThink: the parent's (screen) size
	SetVisible(true);          // always: VGUI2 doesn't think invisible panels; nothing is painted without a hint
}

// The game_timer's fonts and padding (its section of gametimer.res), so both boxes look alike
void CHudHint::LoadLayout()
{
	if (!g_pFullFileSystem || !g_pFullFileSystem->FileExists(GAMETIMER_RES))
		return;

	KeyValues *pFile = new KeyValues("gametimer.res");
	if (pFile->LoadFromFile(g_pFullFileSystem, GAMETIMER_RES))
	{
		KeyValues *pSettings = pFile->FindKey("HudGenericGameTimer");
		if (pSettings)
		{
			m_flBorder = pSettings->GetFloat("Border", m_flBorder);
			Q_strncpy(m_szKeyFontName, pSettings->GetString("NumberFontName", m_szKeyFontName), sizeof(m_szKeyFontName));
			m_flKeyFontTall = pSettings->GetFloat("NumberFontTall", m_flKeyFontTall);
			m_iKeyFontWeight = pSettings->GetInt("NumberFontWeight", m_iKeyFontWeight);
			Q_strncpy(m_szTextFontName, pSettings->GetString("TextFontName", m_szTextFontName), sizeof(m_szTextFontName));
			m_flTextFontTall = pSettings->GetFloat("TextFontTall", m_flTextFontTall);
			m_iTextFontWeight = pSettings->GetInt("TextFontWeight", m_iTextFontWeight);
			m_bFontAdditive = pSettings->GetInt("FontAdditive", m_bFontAdditive ? 1 : 0) != 0;
		}
	}
	pFile->deleteThis();
}

// 640x480 units to pixels: times screen height / 480 (the game_timer's Scaled)
int CHudHint::Scaled(float value) const
{
	int screenWide, screenTall;
	vgui2::surface()->GetScreenSize(screenWide, screenTall);
	return (int)(value * screenTall / 480.0f);
}

void CHudHint::CreateFonts()
{
	int screenWide, screenTall;
	vgui2::surface()->GetScreenSize(screenWide, screenTall);
	if (screenTall == m_iFontScreenTall && m_hKeyFont && m_hTextFont)
		return;

	m_iFontScreenTall = screenTall;

	int flags = vgui2::ISurface::FONTFLAG_ANTIALIAS;
	if (m_bFontAdditive)
		flags |= vgui2::ISurface::FONTFLAG_ADDITIVE;

	int keyTall = Scaled(m_flKeyFontTall);
	int textTall = Scaled(m_flTextFontTall);
	if (keyTall < 8)
		keyTall = 8;
	if (textTall < 8)
		textTall = 8;

	m_hKeyFont = vgui2::surface()->CreateFont();
	vgui2::surface()->AddGlyphSetToFont(m_hKeyFont, m_szKeyFontName, keyTall, m_iKeyFontWeight, 0, 0, flags, 0, 0);

	m_hTextFont = vgui2::surface()->CreateFont();
	vgui2::surface()->AddGlyphSetToFont(m_hTextFont, m_szTextFontName, textTall, m_iTextFontWeight, 0, 0, flags, 0, 0);
}

void CHudHint::ApplySchemeSettings(vgui2::IScheme *pScheme)
{
	BaseClass::ApplySchemeSettings(pScheme);
	SetBgColor(Color(0, 0, 0, 0)); // the boxes are drawn in PaintBackground

	CreateFonts();

	// the game_timer's colors (its text and its dark green box)
	m_FgColor = pScheme->GetColor("GameTimer.FgColor", Color(47, 145, 60, 255));
	m_BgColor = pScheme->GetColor("GameTimer.BgColor", Color(16, 48, 20, 110));
}

void CHudHint::Reset()
{
	for (HudHintState &hint : m_Hints)
		hint.id = 0;
}

// HudHint (server: src/dlls/env_hudhint.cpp): byte show, short id; show 1: short hold time in tenths of a second
// (0 = until hidden), string command, string message
void CHudHint::OnMessage(const unsigned char *data, int size)
{
	MsgReader msg = { data, size, 0 };

	const int show = msg.ReadByte();
	const int id = msg.ReadShort();
	if (msg.pos > msg.size || id <= 0)
		return;

	HudHintState *pHint = nullptr;
	for (HudHintState &hint : m_Hints)
	{
		if (hint.id == id)
			pHint = &hint;
	}

	if (!show)
	{
		if (pHint && !pHint->closing)
			Close(*pHint);
		return;
	}

	int hold = msg.ReadShort();
	char command[64];
	char message[256];
	msg.ReadString(command, sizeof(command));
	msg.ReadString(message, sizeof(message));
	if (msg.pos > msg.size)
		return;
	if (hold < 0)
		hold = 0;

	wchar_t key[HUD_HINT_KEY_CHARS] = L"";
	wchar_t text[HUD_HINT_TEXT_CHARS] = L"";

	if (command[0])
		sboui::KeyForCommand(command, key, HUD_HINT_KEY_CHARS);

	if (message[0])
	{
		// "#token": localized (the text itself if no language file has it)
		const wchar_t *localized = nullptr;
		if (message[0] == '#' && g_pVGuiLocalize)
		{
			localized = g_pVGuiLocalize->Find(message + 1);
			if (!localized)
				localized = g_pVGuiLocalize->Find(message);
		}
		if (localized)
		{
			wcsncpy(text, localized, HUD_HINT_TEXT_CHARS - 1);
			text[HUD_HINT_TEXT_CHARS - 1] = 0;
		}
		else
			sboui::TextToWide(message, text, sizeof(text));
		sboui::ReplaceKeyPlaceholders(text, HUD_HINT_TEXT_CHARS);
	}
	else if (command[0])
	{
		// the command's description in Options > Keyboard (kb_act.lst), else the command
		const wchar_t *description = sboui::KeyActionDescription(command);
		if (description)
		{
			wcsncpy(text, description, HUD_HINT_TEXT_CHARS - 1);
			text[HUD_HINT_TEXT_CHARS - 1] = 0;
		}
		else
			sboui::TextToWide(command, text, sizeof(text));
	}
	MakeOneLine(text);

	if (!key[0] && !text[0])
		return;

	const bool fresh = !pHint || pHint->closing;
	if (!pHint)
	{
		// a free slot, else the oldest hint goes
		for (HudHintState &hint : m_Hints)
		{
			if (!hint.id)
			{
				pHint = &hint;
				break;
			}
			if (!pHint || hint.order < pHint->order)
				pHint = &hint;
		}
		pHint->order = m_iNextOrder++;
	}

	pHint->id = id;
	wcsncpy(pHint->key, key, HUD_HINT_KEY_CHARS - 1);
	pHint->key[HUD_HINT_KEY_CHARS - 1] = 0;
	wcsncpy(pHint->text, text, HUD_HINT_TEXT_CHARS - 1);
	pHint->text[HUD_HINT_TEXT_CHARS - 1] = 0;

	// shown again while shown: it stays, for another hold time
	if (fresh)
	{
		// a closing hint fades in again from where it is
		const float alpha = pHint->closing ? HintAlpha(*pHint) : 0.0f;
		pHint->shownAt = m_flNow - SHOW_TIME * (alpha / SHOWN_ALPHA);
		pHint->closing = false;
	}
	pHint->hideAt = hold > 0 ? m_flNow + hold / 10.0f : 0.0f;
}

void CHudHint::Close(HudHintState &hint)
{
	hint.alphaAtHide = HintAlpha(hint);
	hint.hideAt = m_flNow;
	hint.closing = true;
}

// 0..220: fades in over 0.15 s, out over 0.25 s
float CHudHint::HintAlpha(const HudHintState &hint) const
{
	if (!hint.id)
		return 0.0f;

	if (hint.closing)
	{
		const float pos = (m_flNow - hint.hideAt) / CLOSE_TIME;
		return pos >= 1.0f ? 0.0f : hint.alphaAtHide * (1.0f - (pos < 0.0f ? 0.0f : pos));
	}

	const float pos = (m_flNow - hint.shownAt) / SHOW_TIME;
	return pos >= 1.0f ? SHOWN_ALPHA : SHOWN_ALPHA * (pos < 0.0f ? 0.0f : pos);
}

void CHudHint::OnThink()
{
	BaseClass::OnThink();

	// cover the parent (the full-screen client viewport)
	int wide, tall, parentWide, parentTall;
	GetSize(wide, tall);
	g_pVGuiPanel->GetSize(GetVParent(), parentWide, parentTall);
	if (wide != parentWide || tall != parentTall)
		SetBounds(0, 0, parentWide, parentTall);

	// the screen's height changed: fonts for the new size
	if (parentTall != m_iFontScreenTall && parentTall > 0)
		InvalidateLayout(false, true);

	// real time (the HUD time jumps when a map starts); seconds since the panel's first frame
	const double realTime = vgui2::system()->GetCurrentTime();
	if (m_flTimeBase <= 0)
		m_flTimeBase = realTime;
	m_flNow = (float)(realTime - m_flTimeBase);

	// dying or starting to observe: the hints go at once. Only on the change: a hint the server sends with a spawn
	// can arrive before the client's health and observer mode say the player is in play again
	const bool inPlay = sbo::IsLocalPlayerInPlay();
	const bool leftPlay = m_bWasInPlay && !inPlay;
	m_bWasInPlay = inPlay;
	for (HudHintState &hint : m_Hints)
	{
		if (!hint.id)
			continue;

		if (leftPlay)
		{
			hint.id = 0;
			continue;
		}

		if (!hint.closing && hint.hideAt > 0.0f && m_flNow >= hint.hideAt)
			Close(hint);
		else if (hint.closing && m_flNow >= hint.hideAt + CLOSE_TIME)
			hint.id = 0;
	}
}

// The shown hints, oldest first (drawn top to bottom)
int CHudHint::SortedHints(const HudHintState *out[HUD_HINT_MAX_HINTS]) const
{
	int count = 0;
	for (const HudHintState &hint : m_Hints)
	{
		if (!hint.id)
			continue;
		int i = count++;
		while (i > 0 && out[i - 1]->order > hint.order)
		{
			out[i] = out[i - 1];
			i--;
		}
		out[i] = &hint;
	}
	return count;
}

bool CHudHint::ShouldPaint() const
{
	// hud_draw, HIDEHUD_ALL, intermission, not connected, a full-screen menu
	return sbo::KillFeedShouldDraw();
}

bool CHudHint::GetHintLayout(const HudHintState &hint, int &x, int &wide, int &tall, int &keyWide) const
{
	if (!m_hKeyFont || !m_hTextFont)
		return false;

	const int padX = Scaled(m_flBorder) / 2;
	const int padY = Scaled(m_flBorder) / 4;

	keyWide = hint.key[0] ? TextWidth(m_hKeyFont, hint.key) : 0;
	const int textWide = hint.text[0] ? TextWidth(m_hTextFont, hint.text) : 0;
	const int gap = (keyWide && textWide) ? Scaled(KEY_GAP) : 0;

	const int keyTall = vgui2::surface()->GetFontTall(m_hKeyFont);
	const int textTall = vgui2::surface()->GetFontTall(m_hTextFont);
	const int lineTall = hint.key[0] ? (keyTall > textTall ? keyTall : textTall) : textTall;

	wide = padX * 2 + keyWide + gap + textWide;
	tall = padY * 2 + lineTall;

	int screenW, screenH;
	const_cast<CHudHint *>(this)->GetSize(screenW, screenH);
	x = screenW - Scaled(RIGHT_MARGIN) - wide;
	return true;
}

void CHudHint::PaintBackground()
{
	// boxes here, text in Paint(): text rendering disables alpha blending afterwards (as the game_timer)
	if (!ShouldPaint())
		return;

	int screenW, screenH;
	GetSize(screenW, screenH);
	int y = screenH / 2;

	int cornerWide = 0, cornerTall = 0;
	GetCornerTextureSize(cornerWide, cornerTall);

	const HudHintState *hints[HUD_HINT_MAX_HINTS];
	const int count = SortedHints(hints);
	for (int i = 0; i < count; i++)
	{
		const HudHintState *pNext = hints[i];
		int x, wide, tall, keyWide;
		if (!GetHintLayout(*pNext, x, wide, tall, keyWide))
			return;

		// the box is at its own alpha once shown (GameTimer.BgColor), faded with the hint
		float fade = HintAlpha(*pNext) / SHOWN_ALPHA;
		if (fade > 1.0f)
			fade = 1.0f;
		if (cornerWide > 0 && cornerTall > 0)
			DrawBox(x, y, wide, tall, m_BgColor, fade);
		else
		{
			Color box = m_BgColor;
			box[3] = (unsigned char)(box[3] * fade);
			vgui2::surface()->DrawSetColor(box);
			vgui2::surface()->DrawFilledRect(x, y, x + wide, y + tall);
		}

		y += tall + Scaled(BOX_GAP);
	}
}

void CHudHint::Paint()
{
	if (!ShouldPaint())
		return;

	int screenW, screenH;
	GetSize(screenW, screenH);
	int y = screenH / 2;

	const int padX = Scaled(m_flBorder) / 2;
	const int padY = Scaled(m_flBorder) / 4;
	const int keyTall = m_hKeyFont ? vgui2::surface()->GetFontTall(m_hKeyFont) : 0;
	const int textTall = m_hTextFont ? vgui2::surface()->GetFontTall(m_hTextFont) : 0;

	const HudHintState *hints[HUD_HINT_MAX_HINTS];
	const int count = SortedHints(hints);
	for (int i = 0; i < count; i++)
	{
		const HudHintState *pNext = hints[i];
		int x, wide, tall, keyWide;
		if (!GetHintLayout(*pNext, x, wide, tall, keyWide))
			return;

		// the text: the game_timer's color, scaled by the hint's alpha (0..220) as the timer's by its panel's
		Color fg = m_FgColor;
		fg[3] = (unsigned char)(fg[3] * (HintAlpha(*pNext) / 255.0f));

		const int lineTall = pNext->key[0] ? (keyTall > textTall ? keyTall : textTall) : textTall;
		int textX = x + padX;

		if (pNext->key[0])
		{
			vgui2::surface()->DrawSetTextFont(m_hKeyFont);
			vgui2::surface()->DrawSetTextColor(fg);
			vgui2::surface()->DrawSetTextPos(textX, y + padY + (lineTall - keyTall) / 2);
			vgui2::surface()->DrawPrintText(pNext->key, (int)wcslen(pNext->key));
			textX += keyWide + Scaled(KEY_GAP);
		}

		if (pNext->text[0])
		{
			vgui2::surface()->DrawSetTextFont(m_hTextFont);
			vgui2::surface()->DrawSetTextColor(fg);
			vgui2::surface()->DrawSetTextPos(textX, y + padY + (lineTall - textTall) / 2);
			vgui2::surface()->DrawPrintText(pNext->text, (int)wcslen(pNext->text));
		}

		y += tall + Scaled(BOX_GAP);
	}
}

//-----------------------------------------------------------------------------
// SBO -> VGUI2 API (vgui2_api.h)
//-----------------------------------------------------------------------------
bool VGui2_HudHint_Init()
{
	if (CHudHint::Get())
		return true;

	if (!VGui2_IsAvailable() || !g_pViewport)
		return false;

	CHudHint *pPanel = CHudHint::Create(g_pViewport);
	pPanel->MakeReadyForUse();
	pPanel->Reset();

	sbo::HookUserMsg("HudHint", &MsgFunc_HudHint);
	return true;
}

void VGui2_HudHint_Reset()
{
	if (CHudHint::Get())
		CHudHint::Get()->Reset();
}
