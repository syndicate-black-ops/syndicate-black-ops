//========= SBO: HTML MOTD and map briefings, web page panel =========//
//
// Purpose: see sbo_html_panel.h.
//=================================================================//

#include <string.h>
#include <vector>

#include <tier1/strtools.h>
#include <tier2/tier2.h>
#include <FileSystem.h>
#include <vgui/IInput.h>
#include <vgui/IInputInternal.h>
#include <vgui/IPanel.h>
#include <vgui/ISurface.h>
#include <vgui/ISystem.h>
#include <vgui/IVGui.h>
#include <vgui_controls/MessageBox.h>
#include <vgui_controls/PHandle.h>

#include "client_steam_context.h"
#include "client_viewport.h"
#include "sbo_bridge.h"
#include "sbo_cvar.h"
#include "sbo_html.h"
#include "sbo_html_panel.h"

namespace
{
// Counter-Strike's client cvar: 1 = MOTDs (and SBO's map briefings) as plain text only
CSboCvar cl_disablehtmlmotd("cl_disablehtmlmotd", "0");
bool s_bCvarRegistered = false;

// the client's one panel (sbo_html_panel.h); deleted with the window that holds it at shutdown
vgui2::DHANDLE<CSboHtmlPanel> s_hPanel;

// BHL CClientMOTD's file name: written in the mod folder for an HTML MOTD (the briefings are opened where they are)
const char TEMP_FILE[] = "motd_temp.html";

// vgui2::HTML answers a page's request for a new window (HTML_NewWindow_t: target="_blank", window.open) with a browser
// window over the game, and one for a file (HTML_FileOpenDialog_t: <input type="file">, a download) with a file dialog. A
// page gets neither: the panel takes those answers off and gives its own (OnNewWindow, OnFileDialog). They are private in
// vgui2::HTML; an explicit instantiation of a template may name them.
template <typename Tag, typename Tag::type MEMBER>
struct PrivateMember
{
	friend typename Tag::type Get(Tag) { return MEMBER; }
};
struct NewWindowCallback
{
	typedef CCallback<vgui2::HTML, HTML_NewWindow_t> vgui2::HTML::*type;
	friend type Get(NewWindowCallback);
};
template struct PrivateMember<NewWindowCallback, &vgui2::HTML::m_NewWindow>;
struct FileDialogCallback
{
	typedef CCallback<vgui2::HTML, HTML_FileOpenDialog_t> vgui2::HTML::*type;
	friend type Get(FileDialogCallback);
};
template struct PrivateMember<FileDialogCallback, &vgui2::HTML::m_FileLoadDialog>;

// how long Esc goes on to be kept from the game menu after the page's keyboard ended: the engine opens the menu and
// VGUI2 gets the key in no fixed order
constexpr double ESCAPE_GUARD_TIME = 0.3;

// What the browser takes for a key: the system's own number, a virtual key code on Windows and an X11 keysym on Linux
// (vgui2::HTML's own conversion gives numbers that are neither)
constexpr unsigned SystemKey(unsigned windows, unsigned x11)
{
#ifdef _WIN32
	return windows;
#else
	return x11;
#endif
}

// 0: a key the page does not get
unsigned BrowserKey(vgui2::KeyCode code)
{
	using namespace vgui2;
	if (code >= KEY_0 && code <= KEY_9)
		return '0' + (code - KEY_0);
	if (code >= KEY_A && code <= KEY_Z)
		return SystemKey('A', 'a') + (code - KEY_A);
	if (code >= KEY_PAD_0 && code <= KEY_PAD_9)
		return SystemKey(0x60, 0xFFB0) + (code - KEY_PAD_0);
	if (code >= KEY_F1 && code <= KEY_F12)
		return code == KEY_F5 ? 0 : SystemKey(0x70, 0xFFBE) + (code - KEY_F1);
	switch (code)
	{
	case KEY_BACKSPACE: return SystemKey(0x08, 0xFF08);
	case KEY_TAB: return SystemKey(0x09, 0xFF09);
	case KEY_ENTER: case KEY_PAD_ENTER: return SystemKey(0x0D, 0xFF0D);
	case KEY_LSHIFT: case KEY_RSHIFT: return SystemKey(0x10, 0xFFE1);
	case KEY_LCONTROL: case KEY_RCONTROL: return SystemKey(0x11, 0xFFE3);
	case KEY_LALT: case KEY_RALT: return SystemKey(0x12, 0xFFE9);
	case KEY_BREAK: return SystemKey(0x13, 0xFF13);
	case KEY_CAPSLOCK: return SystemKey(0x14, 0xFFE5);
	case KEY_SPACE: return ' ';
	case KEY_PAGEUP: return SystemKey(0x21, 0xFF55);
	case KEY_PAGEDOWN: return SystemKey(0x22, 0xFF56);
	case KEY_END: return SystemKey(0x23, 0xFF57);
	case KEY_HOME: return SystemKey(0x24, 0xFF50);
	case KEY_LEFT: return SystemKey(0x25, 0xFF51);
	case KEY_UP: return SystemKey(0x26, 0xFF52);
	case KEY_RIGHT: return SystemKey(0x27, 0xFF53);
	case KEY_DOWN: return SystemKey(0x28, 0xFF54);
	case KEY_INSERT: return SystemKey(0x2D, 0xFF63);
	case KEY_DELETE: return SystemKey(0x2E, 0xFFFF);
	case KEY_APP: return SystemKey(0x5D, 0xFF67);
	case KEY_PAD_MULTIPLY: return SystemKey(0x6A, 0xFFAA);
	case KEY_PAD_PLUS: return SystemKey(0x6B, 0xFFAB);
	case KEY_PAD_MINUS: return SystemKey(0x6D, 0xFFAD);
	case KEY_PAD_DECIMAL: return SystemKey(0x6E, 0xFFAE);
	case KEY_PAD_DIVIDE: return SystemKey(0x6F, 0xFFAF);
	case KEY_NUMLOCK: return SystemKey(0x90, 0xFF7F);
	case KEY_SCROLLLOCK: return SystemKey(0x91, 0xFF14);
	case KEY_SEMICOLON: return SystemKey(0xBA, ';');
	case KEY_EQUAL: return SystemKey(0xBB, '=');
	case KEY_COMMA: return SystemKey(0xBC, ',');
	case KEY_MINUS: return SystemKey(0xBD, '-');
	case KEY_PERIOD: return SystemKey(0xBE, '.');
	case KEY_SLASH: return SystemKey(0xBF, '/');
	case KEY_LBRACKET: return SystemKey(0xDB, '[');
	case KEY_BACKSLASH: return SystemKey(0xDC, '\\');
	case KEY_RBRACKET: return SystemKey(0xDD, ']');
	case KEY_APOSTROPHE: return SystemKey(0xDE, '\'');
	default: return 0; // Esc and the console's key (KEY_BACKQUOTE) too
	}
}

ISteamHTMLSurface::EHTMLKeyModifiers KeyModifiers()
{
	vgui2::IInput *input = vgui2::input();
	int mods = ISteamHTMLSurface::k_eHTMLKeyModifier_None;
	if (input->IsKeyDown(vgui2::KEY_LCONTROL) || input->IsKeyDown(vgui2::KEY_RCONTROL))
		mods |= ISteamHTMLSurface::k_eHTMLKeyModifier_CtrlDown;
	if (input->IsKeyDown(vgui2::KEY_LALT) || input->IsKeyDown(vgui2::KEY_RALT))
		mods |= ISteamHTMLSurface::k_eHTMLKeyModifier_AltDown;
	if (input->IsKeyDown(vgui2::KEY_LSHIFT) || input->IsKeyDown(vgui2::KEY_RSHIFT))
		mods |= ISteamHTMLSurface::k_eHTMLKeyModifier_ShiftDown;
	return (ISteamHTMLSurface::EHTMLKeyModifiers)mods;
}

// "file:///" + the local path (BHL); a path that starts with '/' (Linux) without its own first '/'
void MakeFileURL(const char *localPath, char *out, size_t outSize)
{
	if (localPath[0] == '/')
		localPath++;
	V_snprintf(out, (int)outSize, "file:///%s", localPath);
}
} // namespace

void SboHtml_Init()
{
	if (s_bCvarRegistered)
		return;
	s_bCvarRegistered = true;
	cl_disablehtmlmotd.Register();
}

bool SboHtml_Enabled()
{
	if (s_bCvarRegistered && cl_disablehtmlmotd.GetBool())
		return false;
	return SteamAPI_IsAvailable();
}

CSboHtmlPanel *CSboHtmlPanel::Acquire(vgui2::Panel *pParent)
{
	if (!SboHtml_Enabled())
		return nullptr;

	CSboHtmlPanel *pPanel = s_hPanel.Get();
	if (!pPanel)
	{
		// vgui2::HTML gets the HTML surface through its own CSteamAPIContext, which needs SteamAPI_InitSafe
		// (idempotent)
		ClientSteamContext().Activate();
		pPanel = new CSboHtmlPanel(pParent, "Html");
		s_hPanel = pPanel;
	}
	else if (pPanel->GetParent() != pParent)
	{
		// the previous window's page goes; the new window loads its own (nothing of it carries over)
		pPanel->Clear();
		pPanel->SetParent(pParent);
	}
	return pPanel;
}

CSboHtmlPanel *CSboHtmlPanel::GetIfOwnedBy(vgui2::Panel *pParent)
{
	CSboHtmlPanel *pPanel = s_hPanel.Get();
	return (pPanel && pPanel->GetParent() == pParent) ? pPanel : nullptr;
}

void CSboHtmlPanel::Release(vgui2::Panel *pParent)
{
	CSboHtmlPanel *pPanel = GetIfOwnedBy(pParent);
	if (!pPanel)
		return;
	pPanel->Clear();
	pPanel->SetVisible(false);
}

CSboHtmlPanel::CSboHtmlPanel(vgui2::Panel *pParent, const char *pName)
    : BaseClass(pParent, pName)
    , m_CallbackRequest(this, &CSboHtmlPanel::OnBrowserRequest)
    , m_CallbackNewWindow(this, &CSboHtmlPanel::OnNewWindow)
    , m_CallbackFileDialog(this, &CSboHtmlPanel::OnFileDialog)
    , m_CallbackURL(this, &CSboHtmlPanel::OnBrowserURL)
{
	(this->*Get(NewWindowCallback())).Unregister();
	(this->*Get(FileDialogCallback())).Unregister();
	vgui2::ivgui()->AddTickSignal(GetVPanel(), 0);
}

CSboHtmlPanel::~CSboHtmlPanel()
{
	RemoveTempFile();
}

bool CSboHtmlPanel::OpenMOTD(const char *text)
{
	GiveKeyboardBack();
	ReleaseRightButton();
	m_GamePage.clear();
	m_KeyboardPage.clear();
	m_PageFile.clear();
	m_PageFolder.clear();
	if (!text)
		return false;

	if (sbohtml::IsURL(text))
	{
		char url[1024];
		if (!sbohtml::CopyURL(text, url, sizeof(url)))
			return false;
		RemoveTempFile();
		OpenURL(url, nullptr);
		m_bPageOpen = true;
		return true;
	}

	if (!sbohtml::IsHtml(text))
		return false;

	RemoveTempFile();

	// BHL: written as it came, opened from the mod folder ("GAMECONFIG": where config.cfg is written)
	FileHandle_t hFile = g_pFullFileSystem->Open(TEMP_FILE, "w", "GAMECONFIG");
	if (hFile == FILESYSTEM_INVALID_HANDLE)
		return false;
	g_pFullFileSystem->Write(text, (int)strlen(text), hFile);
	g_pFullFileSystem->Close(hFile);
	m_bFileWritten = true;

	return OpenLocalFile(TEMP_FILE);
}

bool CSboHtmlPanel::OpenGameFile(const char *path)
{
	if (!path || !path[0] || !g_pFullFileSystem->FileExists(path))
		return false;
	GiveKeyboardBack();
	ReleaseRightButton();
	RemoveTempFile();
	m_GamePage = path;
	m_KeyboardPage = MayHaveKeyboard(path) ? path : "";
	return OpenLocalFile(path);
}

bool CSboHtmlPanel::OpenLocalFile(const char *path)
{
	char localPath[1024];
	if (!g_pFullFileSystem->GetLocalPath(path, localPath, sizeof(localPath)) || !localPath[0])
		return false;

	char url[1024 + 16];
	MakeFileURL(localPath, url, sizeof(url));
	m_PageFile = path;
	m_PageFolder.clear();
	OpenURL(url, nullptr);
	m_bPageOpen = true;
	return true;
}

void CSboHtmlPanel::Clear()
{
	GiveKeyboardBack();
	ReleaseRightButton();
	if (g_pGameUIViewport)
		g_pGameUIViewport->GuardPageEscape(0.0);
	m_KeyboardPage.clear();
	ClosePageBoxes();
	// not "": Steam ignores it, and the old page went on behind the closed window with its sound and its animations
	OpenURL("about:blank", nullptr);
	m_bPageOpen = false;
	m_GamePage.clear();
	SetBackground(false);
	RemoveTempFile();
}

void CSboHtmlPanel::OnTick()
{
	BaseClass::OnTick();
	if (m_RightButton.IsDown() && m_RightButton.IsReleaseMissing(sbo::IsRightButtonDown()))
		ReleaseRightButton();
	if (m_Keyboard.IsHeld())
	{
		// this tick the game menu may be up for the Esc that ends it: not a reason to stop the page's sound
		if (g_pGameUIViewport)
			g_pGameUIViewport->GuardPageEscape(ESCAPE_GUARD_TIME);
		if ((g_pGameUIViewport && g_pGameUIViewport->TakePageEscape())
		    || m_Keyboard.MustGiveBack(GetKeyboardState(), vgui2::system()->GetCurrentTime()))
			GiveKeyboardBack();
	}
	else if (m_bPageOpen)
		SetBackground(!IsShown());
	else
		ClosePageBoxes();
}

bool CSboHtmlPanel::MayHaveKeyboard(const char *path)
{
	// only a page that asks for it: Enter, Space and the game's keys go on to work after a click in every other page
	FileHandle_t hFile = g_pFullFileSystem->Open(path, "rb");
	if (hFile == FILESYSTEM_INVALID_HANDLE)
		return false;
	std::string html(g_pFullFileSystem->Size(hFile), '\0');
	const int length = html.empty() ? 0 : g_pFullFileSystem->Read(&html[0], (int)html.size(), hFile);
	g_pFullFileSystem->Close(hFile);
	html.resize(length > 0 ? length : 0);
	return sbohtml::AsksForKeyboard(html.c_str());
}

CSboPageKeyboard::State CSboHtmlPanel::GetKeyboardState()
{
	CSboPageKeyboard::State state;
	state.shown = m_bPageOpen && IsShown();
	state.mapPage = m_bOnKeyboardPage && !m_KeyboardPage.empty();
	state.gameFocused = sbo::IsWindowFocused();
	state.connected = sbo::IsConnected();
	state.numberMenu = sbo::HudMenuWaitsForKey();
	for (vgui2::VPANEL panel = vgui2::input()->GetFocus(); panel && !state.pageFocused; panel = vgui2::ipanel()->GetParent(panel))
		state.pageFocused = panel == GetVPanel();
	sbo::GetPlayerLife(state.spawns, state.dead);
	state.intermission = sbo::IsIntermission();
	return state;
}

void CSboHtmlPanel::TakeKeyboard()
{
	if (!m_Keyboard.Take(GetKeyboardState(), vgui2::system()->GetCurrentTime()))
		return;
	if (g_pGameUIViewport)
	{
		g_pGameUIViewport->TakePageEscape(); // an old one
		g_pGameUIViewport->GuardPageEscape(ESCAPE_GUARD_TIME);
	}
	for (vgui2::VPANEL panel = GetVPanel(); panel; panel = vgui2::ipanel()->GetParent(panel))
	{
		vgui2::ipanel()->SetKeyBoardInputEnabled(panel, true);
		if (vgui2::ipanel()->IsPopup(panel))
		{
			m_KeyboardWindow = vgui2::ivgui()->PanelToHandle(panel);
			break;
		}
	}
	RequestFocus();
	vgui2::surface()->CalculateMouseVisible();
}

void CSboHtmlPanel::GiveKeyboardBack()
{
	if (!m_Keyboard.IsHeld())
		return;
	m_Keyboard.Release();
	// the engine sends the game no key as long as a visible pop-up has keyboard input (CBaseUI::Key_Event, NeedKBInput)
	if (const vgui2::VPANEL window = vgui2::ivgui()->HandleToPanel(m_KeyboardWindow))
		vgui2::ipanel()->SetKeyBoardInputEnabled(window, false);
	m_KeyboardWindow = 0;
	vgui2::surface()->CalculateMouseVisible();
}

void CSboHtmlPanel::OnMousePressed(vgui2::MouseCode code)
{
	if (code == vgui2::MOUSE_RIGHT && CSboPageKeyboard::IsRightClickForPage(GetKeyboardState()))
	{
		// vgui2::HTML opens its menu or, without one, drops the press; the release and a double click it does send
		RequestFocus();
		if (m_hBrowser != INVALID_HTMLBROWSER && SteamHTMLSurface())
		{
			SteamHTMLSurface()->MouseDown(m_hBrowser, ISteamHTMLSurface::eHTMLMouseButton_Right);
			m_RightButton.Press();
		}
		return;
	}
	BaseClass::OnMousePressed(code);
	if (code == vgui2::MOUSE_LEFT)
		TakeKeyboard();
}

void CSboHtmlPanel::OnMouseReleased(vgui2::MouseCode code)
{
	if (code == vgui2::MOUSE_RIGHT)
		m_RightButton.Release();
	BaseClass::OnMouseReleased(code);
}

void CSboHtmlPanel::ReleaseRightButton()
{
	if (!m_RightButton.IsDown())
		return;
	m_RightButton.Release();
	if (m_hBrowser != INVALID_HTMLBROWSER && SteamHTMLSurface())
		SteamHTMLSurface()->MouseUp(m_hBrowser, ISteamHTMLSurface::eHTMLMouseButton_Right);
}

void CSboHtmlPanel::OnMouseDoublePressed(vgui2::MouseCode code)
{
	BaseClass::OnMouseDoublePressed(code);
	if (code == vgui2::MOUSE_LEFT)
		TakeKeyboard(); // a second click soon after the one that Esc undid
}

void CSboHtmlPanel::SendKey(vgui2::KeyCode code, bool down)
{
	const unsigned key = BrowserKey(code);
	if (!key || !m_Keyboard.IsHeld() || m_hBrowser == INVALID_HTMLBROWSER || !SteamHTMLSurface())
		return;
	if (down)
		SteamHTMLSurface()->KeyDown(m_hBrowser, key, KeyModifiers());
	else
		SteamHTMLSurface()->KeyUp(m_hBrowser, key, KeyModifiers());
}

void CSboHtmlPanel::OnKeyCodeTyped(vgui2::KeyCode code)
{
	if (code == vgui2::KEY_ESCAPE)
		GiveKeyboardBack();
	else
		SendKey(code, true);
}

void CSboHtmlPanel::OnKeyCodeReleased(vgui2::KeyCode code)
{
	SendKey(code, false);
}

void CSboHtmlPanel::OnKeyTyped(wchar_t unichar)
{
	if (!m_Keyboard.IsHeld() || vgui2::input()->IsKeyDown(vgui2::KEY_BACKQUOTE) || m_hBrowser == INVALID_HTMLBROWSER
	    || !SteamHTMLSurface())
		return;
	SteamHTMLSurface()->KeyChar(m_hBrowser, unichar, KeyModifiers());
}

void CSboHtmlPanel::OnBrowserURL(HTML_URLChanged_t *pEvent)
{
	if (pEvent->unBrowserHandle == m_hBrowser)
		m_bOnKeyboardPage = !m_KeyboardPage.empty() && sbohtml::IsFileURLOf(pEvent->pchURL, m_KeyboardPage.c_str());
}

void CSboHtmlPanel::ClosePageBoxes()
{
	std::vector<vgui2::VPANEL> boxes;
	for (int i = 0; i < vgui2::surface()->GetPopupCount(); i++)
	{
		const vgui2::VPANEL popup = vgui2::surface()->GetPopup(i);
		for (vgui2::VPANEL panel = popup; panel; panel = vgui2::ipanel()->GetParent(panel))
		{
			if (panel == GetVPanel())
			{
				boxes.push_back(popup);
				break;
			}
		}
	}

	bool closed = false;
	for (vgui2::VPANEL box : boxes)
	{
		vgui2::Panel *pBox = vgui2::ipanel()->GetPanel(box, vgui2::GetControlsModuleName());
		if (!pBox || !pBox->IsVisible())
			continue; // closed already (deleted on VGUI2's next message round), or the right-click menu, not open
		if (vgui2::input()->GetAppModalSurface() == box)
			vgui2::input()->ReleaseAppModalSurface();
		if (pBox->GetVParent() == GetVPanel() && SteamHTMLSurface() && dynamic_cast<vgui2::MessageBox *>(pBox))
			SteamHTMLSurface()->JSDialogResponse(m_hBrowser, false);
		pBox->SetVisible(false);
		if (dynamic_cast<vgui2::Frame *>(pBox))
			pBox->MarkForDeletion(); // the menu is hidden only, it exists as long as this panel
		closed = true;
	}
	if (closed)
		vgui2::surface()->CalculateMouseVisible(); // the mouse and the keyboard are the game's again
}

bool CSboHtmlPanel::IsShown()
{
	for (vgui2::VPANEL panel = GetVPanel(); panel; panel = vgui2::ipanel()->GetParent(panel))
	{
		if (!vgui2::ipanel()->IsVisible(panel))
			return false;
	}
	return true;
}

void CSboHtmlPanel::SetBackground(bool background)
{
	if (background == m_bBackground || m_hBrowser == INVALID_HTMLBROWSER || !SteamHTMLSurface())
		return;
	m_bBackground = background;
	SteamHTMLSurface()->SetBackgroundMode(m_hBrowser, background);
}

void CSboHtmlPanel::OnFinishRequest(const char *url, const char *pageTitle,
    const CUtlMap<CUtlString, CUtlString> &headers)
{
	BaseClass::OnFinishRequest(url, pageTitle, headers);
	// the page that finished is the map's own file, not one before it or one it went on to
	if (!m_GamePage.empty() && sbohtml::IsFileURLOf(url, m_GamePage.c_str()))
	{
		m_GamePage.clear();
		AllowSound();
	}
}

void CSboHtmlPanel::AllowSound()
{
	sbo::CvarHandle volume = sbo::FindCvar("volume");
	if (m_hBrowser == INVALID_HTMLBROWSER || !SteamHTMLSurface() || (volume && sbo::CvarGetFloat(volume) <= 0.0f))
		return;
	constexpr uint32 F24 = 0x87; // Windows virtual key code, on every platform (KeyCode_VGUIToVirtualKey)
	SteamHTMLSurface()->KeyDown(m_hBrowser, F24, ISteamHTMLSurface::k_eHTMLKeyModifier_None);
	SteamHTMLSurface()->KeyUp(m_hBrowser, F24, ISteamHTMLSurface::k_eHTMLKeyModifier_None);
}

void CSboHtmlPanel::OnBrowserRequest(HTML_StartRequest_t *pRequest)
{
	if (m_hBrowser == INVALID_HTMLBROWSER)
		m_hBrowser = pRequest->unBrowserHandle;
}

void CSboHtmlPanel::OnNewWindow(HTML_NewWindow_t *pWindow)
{
	if (pWindow->unNewWindow_BrowserHandle != INVALID_HTMLBROWSER && SteamHTMLSurface())
		SteamHTMLSurface()->RemoveBrowser(pWindow->unNewWindow_BrowserHandle);
}

void CSboHtmlPanel::OnFileDialog(HTML_FileOpenDialog_t *pDialog)
{
	// canceled: without an answer the browser stands still
	if (SteamHTMLSurface())
		SteamHTMLSurface()->FileLoadDialogResponse(pDialog->unBrowserHandle, nullptr);
}

bool CSboHtmlPanel::OnStartRequest(const char *url, const char *target, const char *pchPostData, bool bIsRedirect)
{
	// the folder of the page this panel opened, as the browser writes it
	if (!m_PageFile.empty() && sbohtml::IsFileURLOf(url, m_PageFile.c_str()))
	{
		m_PageFile.clear();
		m_PageFolder.assign(url, strcspn(url, "?#"));
		m_PageFolder.erase(m_PageFolder.rfind('/') + 1);
	}
	if (target && (!stricmp(target, "_blank") || !stricmp(target, "_new")))
		return false;
	return sbohtml::MayOpen(url, m_PageFolder.c_str()) && BaseClass::OnStartRequest(url, target, pchPostData, bIsRedirect);
}

void CSboHtmlPanel::RemoveTempFile()
{
	if (!m_bFileWritten)
		return;
	m_bFileWritten = false;
	if (g_pFullFileSystem->FileExists(TEMP_FILE))
		g_pFullFileSystem->RemoveFile(TEMP_FILE, "GAMECONFIG");
}
