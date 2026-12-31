//========= SBO VGUI2: when a map's web page has the keyboard =========//
//
// Purpose: a map's page (sbo_html_panel.h) gets the keyboard by a click in it, if it asks for it
//          (sbo_html.h AsksForKeyboard). This decides, each VGUI2 tick, whether it has to give it back: the page may
//          have it only as long as everything is as it was at the click. So nothing that closes, covers or replaces
//          the page's window has to think of the keyboard, and a closed window can't keep it.
//
//          Also here: the right mouse button in that page (CSboPageRightButton).
//
//          Plain C++ (no SDK or SBO headers): tests/html_motd/run_test.sh builds it alone.
//=================================================================//

#ifndef SBO_VGUI2_SBO_PAGE_KEYBOARD_H
#define SBO_VGUI2_SBO_PAGE_KEYBOARD_H

class CSboPageKeyboard
{
public:
	//! What is true now
	struct State
	{
		bool shown = false;       //!< the page and every window around it are visible (not under the main menu or the console)
		bool mapPage = false;     //!< the browser is on the map's own page, and that page asks for the keyboard
		bool gameFocused = false; //!< the game's window has the system's keyboard focus
		bool connected = false;   //!< in a game
		bool numberMenu = false;  //!< a text menu (a vote, the radio) waits for a number key
		bool pageFocused = false; //!< VGUI2's keyboard focus is in the page or in a box it opened
		// the player's life: any change ends it
		bool dead = false;
		bool intermission = false;
		int spawns = 0;
	};

	bool IsHeld() const { return m_bHeld; }

	//! A right click in the page is the page's (its own menu), not one for vgui2::HTML's menu (Back, Reload ...). It neither
	//! takes the keyboard nor gives it back.
	static bool IsRightClickForPage(const State &now) { return now.shown && now.mapPage; }

	//! A click in the page (time in seconds): true if the page gets the keyboard now
	bool Take(const State &now, double time)
	{
		if (m_bHeld || !MayHold(now))
			return false;
		m_AtClick = now;
		m_flTaken = time;
		m_bFocusSeen = false;
		m_bHeld = true;
		return true;
	}

	//! Each tick: true if the page has to give the keyboard back now (Release)
	bool MustGiveBack(const State &now, double time)
	{
		if (!m_bHeld)
			return false;
		if (!MayHold(now) || now.dead != m_AtClick.dead || now.intermission != m_AtClick.intermission
		    || now.spawns != m_AtClick.spawns)
			return true;
		// VGUI2 moves its focus on the frame after the click; from then on it has to stay in the page
		m_bFocusSeen = m_bFocusSeen || now.pageFocused;
		return !now.pageFocused && (m_bFocusSeen || time < m_flTaken || time - m_flTaken > FOCUS_TIME);
	}

	void Release() { m_bHeld = false; }

private:
	static constexpr double FOCUS_TIME = 0.25;

	static bool MayHold(const State &s) { return s.shown && s.mapPage && s.gameFocused && s.connected && !s.numberMenu; }

	bool m_bHeld = false;
	bool m_bFocusSeen = false;
	double m_flTaken = 0.0;
	State m_AtClick;
};

//! The right button as the browser knows it. VGUI2 gives the page a release only over the page: without it the browser goes
//! on with the button down, in the next page too, and that page gets no press of the left button.
class CSboPageRightButton
{
public:
	//! The browser got the press
	void Press()
	{
		m_bDown = true;
		m_iTicksUp = 0;
	}
	//! It gets the release, or has got it
	void Release() { m_bDown = false; }
	bool IsDown() const { return m_bDown; }

	//! Each tick (down: the button is down now): true if the release did not come to the page and has to be sent (Release).
	//! A release that does come is a frame or two later than the button.
	bool IsReleaseMissing(bool down)
	{
		m_iTicksUp = m_bDown && !down ? m_iTicksUp + 1 : 0;
		return m_iTicksUp > TICKS;
	}

private:
	static constexpr int TICKS = 3;

	bool m_bDown = false;
	int m_iTicksUp = 0;
};

#endif // SBO_VGUI2_SBO_PAGE_KEYBOARD_H
