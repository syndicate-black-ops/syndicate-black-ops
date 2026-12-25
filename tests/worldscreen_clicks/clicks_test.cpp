// Offline test of the shared clicks on world screens (tests/worldscreen_clicks/run_test.sh).
//
// A small model of the server's part (vgui_screen.cpp: one order for all changes, the kept list, the list sent in rounds
// while clicks go on, a refused click, a new round) and of the players' connections (messages arrive in order, each
// player with another delay). The player's part is the game's own code: worldscreen::WaitingClicks.

#include <cstdio>
#include <cstdlib>
#include <deque>
#include <random>
#include <string>
#include <vector>

#include "worldscreen_clicks.h"

namespace
{
int s_iFailed = 0;
bool s_bReplay = true, s_bNumbers = true, s_bReset = true; // the counter-tests switch one off

#define CHECK(cond, ...) \
	do { if (!(cond)) { s_iFailed++; if (s_iFailed <= 5) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); \
	printf("\n"); } } } while (0)

const int PROPS = 12;    // things a change can set (a control's visibility, text, position ...)
const int CHANGES = 24;  // 0 .. 15: buttons; 16 .. 23: the map's changes

// What each change sets: fixed values, like an animation sequence or a vgui_control_proxy
struct Layout
{
	int set[CHANGES][PROPS]; // -1: not touched
	explicit Layout(std::mt19937 &rng)
	{
		for (int c = 0; c < CHANGES; c++)
		{
			for (int p = 0; p < PROPS; p++)
				set[c][p] = rng() % 3 == 0 ? (int)(rng() % 5) + 1 : -1;
			set[c][c % PROPS] = c + 10;
		}
	}
};

typedef std::vector<int> Picture;

void Apply(const Layout &layout, int change, Picture &picture)
{
	for (int p = 0; p < PROPS; p++)
	{
		if (layout.set[change][p] >= 0)
			picture[p] = layout.set[change][p];
	}
}

std::string Name(int change)
{
	return "b" + std::to_string(change);
}

int Change(const char *name)
{
	return atoi(name + 1);
}

struct Message
{
	enum Type { INIT, DEFINE, RESET, CLICK, CONTROL } type;
	int player, number, change;
	double due;
};

struct ClickCommand
{
	int number, change;
	double due;
};

struct Player
{
	int index = 0;
	double delay = 0;
	// the connection
	std::deque<ClickCommand> toServer;
	std::deque<Message> toClient;
	// the client
	bool defined = false;
	Picture picture = Picture(PROPS, 0);
	worldscreen::WaitingClicks waiting;
	int count = 0;
	int played = 0;
	// the server's side of this player
	bool sending = false, reset = false;
	size_t item = 0;
	int lastClick = 0;
};

struct Game
{
	std::mt19937 rng;
	Layout layout;
	double now = 0;
	std::vector<int> kept;
	std::vector<Player> players;

	Game(unsigned seed, int numPlayers) : rng(seed), layout(rng), players(numPlayers)
	{
		for (int i = 0; i < numPlayers; i++)
		{
			players[i].index = i + 1;
			players[i].delay = 0.005 + (rng() % 300) / 1000.0;
			Join(players[i]);
		}
	}

	// --- server ---
	void Send(Player &p, Message::Type type, int player, int number, int change)
	{
		// in order: not before the one sent before it
		double due = now + p.delay * (0.5 + (rng() % 100) / 100.0);
		if (!p.toClient.empty() && due < p.toClient.back().due)
			due = p.toClient.back().due;
		p.toClient.push_back({ type, player, number, change, due });
	}

	void Join(Player &p)
	{
		Send(p, Message::INIT, 0, 0, 0);
		p.sending = true;
		p.reset = false;
		p.item = 0;
	}

	void Restart(Player &p)
	{
		p.sending = true;
		p.reset = true;
		p.item = 0;
	}

	void Remove(size_t i)
	{
		kept.erase(kept.begin() + i);
		for (Player &p : players)
		{
			if (p.sending && p.item > 1 + i)
				p.item--;
		}
	}

	void Keep(int change)
	{
		for (size_t i = 0; i < kept.size(); i++)
		{
			if (kept[i] == change)
			{
				Remove(i);
				break;
			}
		}
		kept.push_back(change);
	}

	void MapChange(int change)
	{
		for (Player &p : players)
			Send(p, Message::CONTROL, 0, 0, change);
		Keep(change);
	}

	void ServerClick(Player &from, const ClickCommand &c, bool refuse)
	{
		from.lastClick = c.number;
		if (refuse)
		{
			Restart(from);
			return;
		}
		for (Player &p : players)
			Send(p, Message::CLICK, from.index, c.number, c.change);
		Keep(c.change);
	}

	void NewRound()
	{
		for (size_t i = kept.size(); i-- > 0;)
		{
			if (kept[i] < 16)
				Remove(i);
		}
		for (Player &p : players)
			Restart(p);
	}

	// one round of the send queue
	void SendQueue()
	{
		for (Player &p : players)
		{
			for (int n = 0; n < 3 && p.sending; n++)
			{
				if (p.item == 0)
				{
					Send(p, Message::DEFINE, 0, 0, 0);
					if (p.reset)
						Send(p, Message::RESET, 0, p.lastClick, 0);
				}
				else if (p.item <= kept.size())
				{
					const int change = kept[p.item - 1];
					Send(p, change < 16 ? Message::CLICK : Message::CONTROL, 0, 0, change);
				}
				if (++p.item > kept.size())
					p.sending = false;
			}
		}
	}

	// --- client: as worldscreen.cpp does it ---
	void Receive(Player &p, const Message &m)
	{
		auto play = [&](const char *name, double age) {
			CHECK(age >= 0, "age %f", age);
			Apply(layout, Change(name), p.picture);
			p.played++;
			return s_bReplay;
		};
		switch (m.type)
		{
		case Message::INIT:
			p.defined = false;
			p.waiting.Clear();
			break;
		case Message::DEFINE:
			if (!p.defined)
				p.picture.assign(PROPS, 0);
			p.defined = true;
			break;
		case Message::RESET:
			if (!p.defined || !s_bReset)
				break;
			p.picture.assign(PROPS, 0);
			p.waiting.OnReset(m.number, now, play);
			break;
		case Message::CLICK:
			if (p.defined)
				p.waiting.OnClick(s_bNumbers && m.player == p.index, m.number, Name(m.change).c_str(), 0, now, play);
			break;
		case Message::CONTROL:
			if (!p.defined)
				break;
			Apply(layout, m.change, p.picture);
			if (s_bReplay)
				p.waiting.OnChange(now, play);
			break;
		}
	}

	void ClickHere(Player &p, int button)
	{
		if (!p.defined || p.waiting.Full())
			return;
		p.count = worldscreen::NextClickNumber(p.count);
		double due = now + p.delay;
		if (!p.toServer.empty() && due < p.toServer.back().due)
			due = p.toServer.back().due;
		p.toServer.push_back({ p.count, button, due });
		p.waiting.Add(p.count, Name(button).c_str(), now);
		Apply(layout, button, p.picture);
		p.played++;
	}

	void Step(double seconds, int refusePercent)
	{
		now += seconds;
		// the server's frame: every player's commands that have arrived, then the send queue
		for (Player &p : players)
		{
			while (!p.toServer.empty() && p.toServer.front().due <= now)
			{
				const ClickCommand c = p.toServer.front();
				p.toServer.pop_front();
				ServerClick(p, c, (int)(rng() % 100) < refusePercent);
			}
		}
		SendQueue();
		for (Player &p : players)
		{
			while (!p.toClient.empty() && p.toClient.front().due <= now)
			{
				const Message m = p.toClient.front();
				p.toClient.pop_front();
				Receive(p, m);
			}
		}
	}

	bool Quiet() const
	{
		for (const Player &p : players)
		{
			if (!p.toServer.empty() || !p.toClient.empty() || p.sending)
				return false;
		}
		return true;
	}

	// Everything has arrived: all pictures are what the server's list makes
	void CheckSame(unsigned seed)
	{
		for (int i = 0; i < 2000 && !Quiet(); i++)
			Step(0.05, 0);
		CHECK(Quiet(), "seed %u: messages left", seed);
		Picture right(PROPS, 0);
		for (int change : kept)
			Apply(layout, change, right);
		for (const Player &p : players)
		{
			CHECK(p.picture == right, "seed %u: player %d of %d has another picture", seed, p.index, (int)players.size());
			CHECK(p.waiting.Count() == 0, "seed %u: player %d: %d clicks without an answer", seed, p.index,
			    (int)p.waiting.Count());
		}
	}
};

void Simulate(unsigned seed)
{
	Game g(seed, 2 + seed % 15);
	const int refuse = seed % 3 == 0 ? 0 : 10;
	for (int part = 0; part < 3; part++)
	{
		for (int i = 0; i < 300; i++)
		{
			for (Player &p : g.players)
			{
				if (g.rng() % 8 == 0)
					g.ClickHere(p, g.rng() % 16);
			}
			if (g.rng() % 10 == 0)
				g.MapChange(16 + g.rng() % 8);
			if (seed % 4 == 1 && g.rng() % 100 == 0)
				g.NewRound();
			if (seed % 4 == 2 && g.rng() % 60 == 0)
				g.Join(g.players[g.rng() % g.players.size()]);
			g.Step(0.01 + (g.rng() % 20) / 1000.0, refuse);
		}
		g.CheckSame(seed);
	}
}

// One player alone: each click is played once, at the click
void Alone()
{
	Game g(7, 1);
	g.CheckSame(7);
	for (int i = 0; i < 1000; i++) // the count starts again three times
	{
		g.ClickHere(g.players[0], i % 16);
		CHECK(g.players[0].played == i + 1, "click %d played %d times", i, g.players[0].played - i);
		g.Step(0.01, 0);
	}
	g.CheckSame(7);
	CHECK(g.players[0].played == 1000, "1000 clicks played %d times", g.players[0].played);
}

void Numbers()
{
	using worldscreen::WaitingClicks;
	for (int first = 1; first <= 255; first++)
	{
		// ten clicks wait, the server has dealt with the first four
		WaitingClicks w;
		int number = first, fourth = 0;
		for (int i = 0; i < 10; i++)
		{
			CHECK(number >= 1 && number <= 255, "number %d", number);
			w.Add(number, "b1", i);
			if (i == 3)
				fourth = number;
			number = worldscreen::NextClickNumber(number);
		}
		int played = 0;
		w.OnReset(fourth, 100, [&](const char *, double age) { CHECK(age == 100 - 4 - played, "age %f", age); played++; return true; });
		CHECK(w.Count() == 6 && played == 6, "from %d: %d wait, %d played", first, (int)w.Count(), played);
		w.OnReset(0, 100, [&](const char *, double) { return true; }); // 0: the server knows of none
		CHECK(w.Count() == 6, "from %d: %d wait after a reset without a number", first, (int)w.Count());
	}
	WaitingClicks full;
	int n = 0;
	for (; !full.Full(); n++)
		full.Add(n + 1, "b1", 0);
	CHECK(n == WaitingClicks::MAX_WAITING, "%d clicks fit", n);
}

void Shared()
{
	CHECK(WScreen_HasAnim("anim:a"), "anim:a");
	CHECK(WScreen_HasAnim("door, anim:a"), "door, anim:a");
	CHECK(WScreen_HasAnim(" anim:a,door"), " anim:a,door");
	CHECK(!WScreen_HasAnim("door"), "door");
	CHECK(!WScreen_HasAnim("door,animal"), "door,animal");
	CHECK(!WScreen_HasAnim("xanim:a"), "xanim:a");
	CHECK(!WScreen_HasAnim(""), "empty");
	CHECK(!WScreen_HasAnim(nullptr), "none");
	CHECK(!WScreen_HasAnim(", ,"), "commas");

	// a player who clicks as fast as the client lets them is never refused, whatever the delay does to the clicks
	wscreen_limit_t client = {}, server = {};
	std::mt19937 rng(1);
	std::deque<double> way;
	int sent = 0, taken = 0;
	double last = 0;
	for (double t = 1; t < 200; t += 0.01)
	{
		if (WScreen_Allow(&client, (float)t, 1, WSCREEN_CLICK_RATE, WSCREEN_CLICK_BURST))
		{
			last = std::max(last, t + (rng() % 700) / 1000.0);
			way.push_back(last);
			sent++;
		}
		for (; !way.empty() && way.front() <= t; way.pop_front())
			taken += WScreen_Allow(&server, (float)t, 1, WSCREEN_CLICK_RATE, WSCREEN_CLICK_BURST_SERVER);
	}
	CHECK(sent > 990 && sent < 1010, "%d clicks in 199 s", sent);
	CHECK(taken == sent - (int)way.size(), "%d of %d taken", taken, sent);
	// a thousand at once
	wscreen_limit_t flood = {};
	int ok = 0;
	for (int i = 0; i < 1000; i++)
		ok += WScreen_Allow(&flood, 5, 1, WSCREEN_CLICK_RATE, WSCREEN_CLICK_BURST_SERVER);
	CHECK(ok == (int)WSCREEN_CLICK_BURST_SERVER, "%d of 1000 taken", ok);
	// a new map: the clock starts again
	CHECK(WScreen_Allow(&flood, 1, 1, WSCREEN_CLICK_RATE, WSCREEN_CLICK_BURST_SERVER), "refused after a map change");
}
} // namespace

int main(int argc, char **argv)
{
	const std::string off = argc > 1 ? argv[1] : "";
	s_bReplay = off != "--without-replay";
	s_bNumbers = off != "--without-numbers";
	s_bReset = off != "--without-reset";
	const unsigned RUNS = off.empty() ? 150 : 20; // a counter-test shows it soon
	for (unsigned seed = 0; seed < RUNS; seed++)
		Simulate(seed);
	if (off.empty())
	{
		Alone();
		Numbers();
		Shared();
	}
	if (s_iFailed)
	{
		printf("%d checks failed\n", s_iFailed);
		return 1;
	}
	printf("OK: %u games of 2 to 16 players, everybody has the same picture\n", RUNS);
	return 0;
}
