//========= SBO: HTML MOTD and map briefings, web page panel =========//
//
// Purpose: the web page part of the MOTD window (sbo_text_window.cpp) and the map readme (sbo_team_menu.cpp),
//          docs/HTML_MOTD.md. BugfixedHL-Rebased's src/game/client/vgui/client_motd.cpp (GPLv3): a vgui2::HTML
//          (Steam's HTML surface, ISteamHTMLSurface: the Steam client's Chromium) next to the RichText; an HTML MOTD
//          is written to a file in the mod folder and opened as file:///<path>, a URL is opened as it is. The
//          vgui2::HTML defaults are kept (navigation, context menu), as in BHL, but a page opens no windows and no file
//          dialogs, its links reach only the web and its own folder (OnStartRequest), and a map's page that asks for the
//          keyboard gets the right click itself (OnMousePressed).
//
//          Shown only when HTML is on (SboHtml_Enabled: cl_disablehtmlmotd 0, Counter-Strike's client cvar, and
//          the Steam API is there); otherwise the windows show their text as before.
//
//          One panel (one browser) for the whole client, moved into the window that shows a page (Acquire), as BHL
//          has one vgui2::HTML (the MOTD's). The SDK's vgui2::HTML takes every browser's Steam callbacks (page
//          paints, cursor, requests, scroll bars) without checking their browser handle, so with two panels each
//          drew the other's page as well: the spectator "Map Briefing" showed the map readme's hidden page (its
//          ticked objectives) while its clicks went to its own browser, which nobody saw.
//
// SDK world (hl1_source_sdk headers).
//=================================================================//

#ifndef SBO_VGUI2_SBO_HTML_PANEL_H
#define SBO_VGUI2_SBO_HTML_PANEL_H

#include <string>

#include <vgui_controls/HTML.h>

#include "sbo_page_keyboard.h"

//! HUD_Init (VGui2_Menus_Init): registers cl_disablehtmlmotd.
void SboHtml_Init();

//! True if a web page can be shown: cl_disablehtmlmotd is 0 and the Steam API is available.
bool SboHtml_Enabled();

class CSboHtmlPanel : public vgui2::HTML
{
	DECLARE_CLASS_SIMPLE(CSboHtmlPanel, vgui2::HTML);

public:
	virtual ~CSboHtmlPanel();

	//! The client's one panel, moved into pParent (a window about to show a page; it lays the panel out). Created
	//! the first time if HTML is on (SboHtml_Enabled; starts the Steam context first). Null if HTML is off.
	static CSboHtmlPanel *Acquire(vgui2::Panel *pParent);
	//! The panel if pParent holds it now, else null (another window took it, or there is none).
	static CSboHtmlPanel *GetIfOwnedBy(vgui2::Panel *pParent);
	//! pParent closes: if it holds the panel, the page is emptied and the panel hidden.
	static void Release(vgui2::Panel *pParent);

	//! The MOTD text: an http(s) URL is loaded, HTML is written to the temp file and loaded from there. False if
	//! it is neither (or the file can't be written): show it as text.
	bool OpenMOTD(const char *text);
	//! A file of the game's file system (e.g. "maps/<map>.htm"), loaded from where it is. False if not found.
	bool OpenGameFile(const char *path);
	//! Empty page, temp file removed (BHL CClientMOTD::Reset), the boxes the page opened closed.
	void Clear();

	//! Each VGUI2 tick: while the open page's window is not drawn (the main menu or the console is over the game), the
	//! browser is in its background mode: Steam pauses the page's <audio> and <video> elements and plays them again
	//! when it is back. Sound made by a script (Web Audio) goes on; the page can follow an <audio> element's pause and
	//! play events (docs/HTML_MOTD.md). While no page is open: ClosePageBoxes, for a box the page opened just before
	//! it was closed.
	void OnTick() override;
	//! A map's own page has loaded: it may play its sound at once (AllowSound).
	void OnFinishRequest(const char *url, const char *pageTitle,
	    const CUtlMap<CUtlString, CUtlString> &headers) override;

	//! The page goes on to another one (a link, a form, a script, a redirect; the frames in it do not ask): only what
	//! sbohtml::MayOpen lets through, and nothing for a new window.
	bool OnStartRequest(const char *url, const char *target, const char *pchPostData, bool bIsRedirect) override;

	//! A left click in a page that may have the keyboard gives it the keyboard; a right click there goes to the page, the
	//! menu of vgui2::HTML does not open.
	void OnMousePressed(vgui2::MouseCode code) override;
	void OnMouseReleased(vgui2::MouseCode code) override;
	void OnMouseDoublePressed(vgui2::MouseCode code) override;
	//! The keys go to the page while it has the keyboard, except Esc (it gives the keyboard back), the console's key and
	//! F5 (vgui2::HTML loads the page again); vgui2::HTML's find bar (Ctrl+F) does not open.
	void OnKeyCodeTyped(vgui2::KeyCode code) override;
	void OnKeyCodeReleased(vgui2::KeyCode code) override;
	void OnKeyTyped(wchar_t unichar) override;

private:
	CSboHtmlPanel(vgui2::Panel *pParent, const char *pName);

	//! The panel and all its parents are visible (the engine hides the client's root panel under the main menu).
	bool IsShown();
	void SetBackground(bool background);
	//! Closes what the page opened: the alert and confirm boxes and the right-click menu. An open box is answered
	//! (canceled): without an answer the browser stands still and shows no other page.
	void ClosePageBoxes();
	//! The browser plays a page's sound only after the player used the page (Chromium's autoplay rule; Steam's HTML
	//! surface has no switch for it). One press of F24, a key today's keyboards do not have, counts as that use: it presses
	//! no link or button of the page. Straight to the browser: the keyboard stays with the window.
	void AllowSound();
	//! vgui2::HTML keeps its browser's handle private: the first request comes from this panel's browser.
	STEAM_CALLBACK(CSboHtmlPanel, OnBrowserRequest, HTML_StartRequest_t, m_CallbackRequest);
	//! A page asks for a new window (target="_blank", window.open). Steam has made a browser for it, which has loaded
	//! nothing yet and waits for a window: it is closed again.
	STEAM_CALLBACK(CSboHtmlPanel, OnNewWindow, HTML_NewWindow_t, m_CallbackNewWindow);
	//! A page asks for a file: to send one (<input type="file">) or to save one (a download). It gets none.
	STEAM_CALLBACK(CSboHtmlPanel, OnFileDialog, HTML_FileOpenDialog_t, m_CallbackFileDialog);

	//! Does this page (a file of the game's file system) get the keyboard after a click in it: the one place with the
	//! rule. Asked only for a map's own page, never for a MOTD.
	static bool MayHaveKeyboard(const char *path);
	//! The page's window takes the keyboard from the game (it is a VGUI2 pop-up without keyboard input otherwise).
	void TakeKeyboard();
	//! The one place where that ends. OnTick asks CSboPageKeyboard each tick whether it has to.
	void GiveKeyboardBack();
	CSboPageKeyboard::State GetKeyboardState();
	void SendKey(vgui2::KeyCode code, bool down);
	//! The browser gets the release of a right press that OnMousePressed gave it and that is still open
	void ReleaseRightButton();
	//! Which page this panel's browser is on (vgui2::HTML::OnURLChanged comes for every browser).
	STEAM_CALLBACK(CSboHtmlPanel, OnBrowserURL, HTML_URLChanged_t, m_CallbackURL);

	void RemoveTempFile();
	//! file:///<local path of path>; false if the file system has no local path for it.
	bool OpenLocalFile(const char *path);

	bool m_bFileWritten = false;
	bool m_bPageOpen = false;
	std::string m_GamePage; //!< the map's page that is loading ("maps/<map>.htm"); empty: none, or it has loaded
	std::string m_PageFile;   //!< the local page OpenLocalFile asked for, until the browser asks for it
	std::string m_PageFolder; //!< its folder ("file:///.../maps/"), empty for a web address
	bool m_bBackground = false;
	HHTMLBrowser m_hBrowser = INVALID_HTMLBROWSER;
	CSboPageKeyboard m_Keyboard;
	CSboPageRightButton m_RightButton;
	std::string m_KeyboardPage;     //!< the open page's file if it may have the keyboard, else empty
	bool m_bOnKeyboardPage = false; //!< the browser is on that page, not on one it went on to
	vgui2::HPanel m_KeyboardWindow = 0;
};

#endif // SBO_VGUI2_SBO_HTML_PANEL_H
