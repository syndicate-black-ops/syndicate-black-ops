//========= SBO VGUI2: env_hudhint key hints =========//
//
// Purpose: The HUD side of the map entity env_hudhint (server: src/dlls/env_hudhint.cpp, the HudHint message):
//          "<key>  <description>" in a box at the right of the screen, one box per hint, stacked down from the
//          middle of the screen (halflife-featureful's cl_dll/hud_hint.cpp; Half-Life 2's key hints).
//            * key: the key bound to the entity's command (sbo_key_bindings.cpp, as env_tutor's "%+command%"; "UNBOUND"
//              with no key); none without a command
//            * description: the entity's message ("#Token" localized, "%+command%" and "%n" replaced), else the
//              command's description in gfx/shell/kb_act.lst, else the command itself
//          Looks like the game_timer box (hud_game_timer.cpp): its colors (ui/resource/sboscheme.res GameTimer.FgColor
//          and GameTimer.BgColor), its rounded box, its fonts and sizes (ui/resource/gametimer.res, 640x480 units
//          times screen height / 480), its fade in (0.15 s to alpha 220) and out (0.25 s).
//          Dying or starting to observe takes every hint away.
//
// SDK world (hl1_source_sdk headers); SBO data through sbo_bridge.h.
//=================================================================//

#ifndef SBO_VGUI2_HUD_HINT_H
#define SBO_VGUI2_HUD_HINT_H

#include <wchar.h>
#include <Color.h>
#include <vgui_controls/Panel.h>

constexpr int HUD_HINT_MAX_HINTS = 4;
constexpr int HUD_HINT_KEY_CHARS = 64;
constexpr int HUD_HINT_TEXT_CHARS = 256;

struct HudHintState
{
	int id = 0; //!< the entity's index; 0 = free slot
	wchar_t key[HUD_HINT_KEY_CHARS] = L"";
	wchar_t text[HUD_HINT_TEXT_CHARS] = L"";
	float shownAt = 0.0f;   //!< panel time it appeared (fade in from there)
	float hideAt = 0.0f;    //!< panel time its fade out starts; 0 = until the server hides it
	float alphaAtHide = 0.0f;
	bool closing = false;
	int order = 0; //!< arrival order: older hints above newer ones
};

class CHudHint : public vgui2::Panel
{
	DECLARE_CLASS_SIMPLE(CHudHint, vgui2::Panel);

public:
	static CHudHint *Create(vgui2::Panel *pParent);
	static CHudHint *Get() { return s_pInstance; }

	//! InitHUD (new map / connection): no hints.
	void Reset();
	//! The HudHint message.
	void OnMessage(const unsigned char *data, int size);

	virtual void OnThink() override;
	virtual void PaintBackground() override;
	virtual void Paint() override;
	virtual void ApplySchemeSettings(vgui2::IScheme *pScheme) override;

private:
	CHudHint(vgui2::Panel *pParent);

	void LoadLayout();
	void CreateFonts();
	int Scaled(float value) const;
	float HintAlpha(const HudHintState &hint) const;
	void Close(HudHintState &hint);
	//! The shown hints, oldest first.
	int SortedHints(const HudHintState *out[HUD_HINT_MAX_HINTS]) const;
	//! A hint's box (x, size) and the width of its key; false when the fonts are missing.
	bool GetHintLayout(const HudHintState &hint, int &x, int &wide, int &tall, int &keyWide) const;
	bool ShouldPaint() const;

	static CHudHint *s_pInstance;

	HudHintState m_Hints[HUD_HINT_MAX_HINTS];
	int m_iNextOrder = 1;
	float m_flNow = 0.0f;
	double m_flTimeBase = 0;
	bool m_bWasInPlay = false;

	// gametimer.res (the timer's look), 640x480 units
	float m_flBorder = 24;
	char m_szKeyFontName[64] = "Arial";
	float m_flKeyFontTall = 15;
	int m_iKeyFontWeight = 700;
	char m_szTextFontName[64] = "Arial";
	float m_flTextFontTall = 13;
	int m_iTextFontWeight = 0;
	bool m_bFontAdditive = true;

	vgui2::HFont m_hKeyFont = 0;
	vgui2::HFont m_hTextFont = 0;
	int m_iFontScreenTall = 0;
	Color m_FgColor;
	Color m_BgColor;
};

#endif // SBO_VGUI2_HUD_HINT_H
