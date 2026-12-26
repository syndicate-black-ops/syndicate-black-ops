//========= SBO VGUI2: the menus belong to the game they were opened in =========//
//
// Purpose: tells when an open menu (MOTD, map readme, loadout, ...) has to close because its game is over: the
//          connection is gone (disconnect, kick, connection lost, server shut down) or another map starts to load
//          (map, changelevel, connect to another server). Only the engine's VidInit of the next map closed the menus
//          before, so a web page (sbo_html_panel.h) went on in the main menu and on the loading screen, with its sound.
//
//          Plain C++ (no SDK or SBO headers): tests/html_motd/run_test.sh builds it alone.
//=================================================================//

#ifndef SBO_VGUI2_SBO_MENU_SESSION_H
#define SBO_VGUI2_SBO_MENU_SESSION_H

class CSboMenuSession
{
public:
	//! Once per VGUI2 tick. True: close the open menus now.
	//! menuOpen: a menu is on the viewport's stack; connected: the engine is connected or connecting to a server;
	//! loading: a loading window is up. Only the change counts, not the state: a MOTD that opens while the loading
	//! window of its own map is still up stays.
	bool Update(bool menuOpen, bool connected, bool loading)
	{
		const bool ended = m_bMenuOpen && menuOpen && ((m_bConnected && !connected) || (!m_bLoading && loading));
		m_bMenuOpen = menuOpen;
		m_bConnected = connected;
		m_bLoading = loading;
		return ended;
	}

private:
	bool m_bMenuOpen = false;
	bool m_bConnected = false;
	bool m_bLoading = false;
};

#endif // SBO_VGUI2_SBO_MENU_SESSION_H
