//========= SBO world screens: the clicks of this player that the server has not answered yet =========//
//
// Everybody sees the same world screen: the server puts every change of a screen (players' clicks, the map's
// vgui_control_proxy) in one order and sends it to every player. A player's own click is on their screen at once, before
// the server knows it, so for a moment their screen can have the changes in another order than the others'. It ends the
// same, because a change sets fixed values and the last one of its kind counts:
//   * an own click waits here, with its number, until the server sends it back (accepted) or restarts the screen (refused);
//   * the own click coming back plays nothing: it is on the screen already;
//   * a change that arrives while own clicks wait came before them on the server: it is played, then the waiting ones
//     again on top of it, as far as they are by now ("age", seconds).
//
// Plain C++ without the game's headers: also built by tests/worldscreen_clicks.
//===============================================================//

#ifndef SBO_WORLDSCREEN_CLICKS_H
#define SBO_WORLDSCREEN_CLICKS_H

#include <string.h>

#include <vector>

#include "vgui_screen_shared.h"

namespace worldscreen
{
// A player's clicks on all screens have one count, 1 .. 255 and over again (0 in a message: no click)
inline int NextClickNumber(int number)
{
	return number >= 255 ? 1 : number + 1;
}

class WaitingClicks
{
public:
	enum { MAX_WAITING = 64 }; // under half the count: which of two numbers is older stays clear

	bool Full() const
	{
		return m_Clicks.size() >= MAX_WAITING;
	}

	size_t Count() const
	{
		return m_Clicks.size();
	}

	void Clear()
	{
		m_Clicks.clear();
	}

	// An own click, played and sent just now
	void Add(int number, const char *button, double now)
	{
		Click c;
		c.number = number;
		c.time = now;
		strncpy(c.button, button, sizeof(c.button) - 1);
		c.button[sizeof(c.button) - 1] = 0;
		m_Clicks.push_back(c);
	}

	// A click the server sent. play(button, age): plays it, false if the button plays nothing.
	template <class Play>
	void OnClick(bool own, int number, const char *button, double age, double now, Play play)
	{
		for (size_t i = 0; own && i < m_Clicks.size(); i++)
		{
			if (m_Clicks[i].number == number)
			{
				m_Clicks.erase(m_Clicks.begin() + i);
				return;
			}
		}
		if (play(button, age))
			PlayAgain(now, play);
	}

	// The map changed something on the screen
	template <class Play>
	void OnChange(double now, Play play)
	{
		PlayAgain(now, play);
	}

	// The screen starts over (the panel is new already) and the server has dealt with the clicks up to this number
	template <class Play>
	void OnReset(int number, double now, Play play)
	{
		for (size_t i = 0; number && i < m_Clicks.size();)
		{
			if ((number - m_Clicks[i].number + 255) % 255 < 128)
				m_Clicks.erase(m_Clicks.begin() + i);
			else
				i++;
		}
		PlayAgain(now, play);
	}

private:
	struct Click
	{
		int number;
		double time;
		char button[WSCREEN_MAX_CONTROLNAME];
	};

	template <class Play>
	void PlayAgain(double now, Play play) const
	{
		for (size_t i = 0; i < m_Clicks.size(); i++)
			play(m_Clicks[i].button, now > m_Clicks[i].time ? now - m_Clicks[i].time : 0.0);
	}

	std::vector<Click> m_Clicks; // oldest first
};
} // namespace worldscreen

#endif // SBO_WORLDSCREEN_CLICKS_H
