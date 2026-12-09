//========= SBO: Discord Rich Presence =========//
//
// Purpose: Game glue for Discord Rich Presence, see discord_rpc.h.
//==============================================//

// C++ headers first: SBO's headers define macros (min/max, ...) that break them
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <chrono>
#include <string>
#ifndef _WIN32
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "discord_ipc.h"
#include "../version/sbo_version.h"

#include "hud.h"
#include "cl_util.h"
#include "viewport.h"
#include "net_api.h"

#include "discord_rpc.h"

#ifndef SBO_DISCORD_APP_ID
#define SBO_DISCORD_APP_ID ""
#endif

// Art asset key of the large image (Discord developer portal -> Rich Presence -> Art Assets).
#define SBO_DISCORD_IMAGE "sbo"

// How often the presence is rebuilt from the game state (the IPC client sends only changes, rate-limited).
#define REBUILD_INTERVAL 1.0

static cvar_t *cl_discord_rpc;
static discord::IpcClient s_ipc;
static bool s_active;
static double s_nextRebuild;
static std::string s_session; // "<map>@<server address>" the elapsed time counts from
static long long s_mapStart;  // unix time the current map was entered on this server

// connection and error notes: only with developer 1 or 2
static void LogToConsole(const char *msg)
{
	gEngfuncs.Con_DPrintf("%s", msg);
}

// Keeps only an "ip:port" prefix (digits, dots, colon), like OpenAG's sanitize_address: the join secret comes from
// another player's Discord and ends up in a console command.
static std::string SanitizeAddress(const std::string &s)
{
	size_t n = 0;
	while (n < s.size() && ((s[n] >= '0' && s[n] <= '9') || s[n] == '.' || s[n] == ':'))
		n++;
	return s.substr(0, n);
}

// The server's address as other players can reach it, "" for none (not connected, or a listen server we host:
// the engine only knows "loopback" then).
static std::string JoinableServerAddress()
{
	if (!gEngfuncs.pNetAPI)
		return "";
	net_status_t status;
	memset(&status, 0, sizeof(status));
	gEngfuncs.pNetAPI->Status(&status);
	if (!status.connected)
		return "";
	const char *adr = gEngfuncs.pNetAPI->AdrToString(&status.remote_address);
	std::string s = SanitizeAddress(adr ? adr : "");
	if (s.empty() || s.find(':') == std::string::npos || !strncmp(s.c_str(), "127.", 4) || !strncmp(s.c_str(), "0.", 2))
		return "";
	return s;
}

// Discord events (subscribed in DiscordRpc_Init): the player clicked "Join" on a friend's profile or invite (the
// friend's join secret arrives here), or someone asked to join the player's game (accepted automatically, like
// OpenAG: SBO servers are public).
static void OnDiscordEvent(const char *evt, const std::string &json)
{
	if (!strcmp(evt, "ACTIVITY_JOIN"))
	{
		std::string adr = SanitizeAddress(discord::JsonField(json, "secret"));
		if (adr.empty())
			return;
		char cmd[96];
		snprintf(cmd, sizeof(cmd), "connect %s\n", adr.c_str());
		gEngfuncs.pfnConsolePrint("Discord: joining a friend's game.\n");
		gEngfuncs.pfnClientCmd(cmd);
	}
	else if (!strcmp(evt, "ACTIVITY_JOIN_REQUEST"))
	{
		// data.user.id: read inside "user", the payload also carries the activity with its own party "id"
		std::string user = discord::JsonFrom(json, "user");
		std::string id = discord::JsonField(user, "id");
		std::string name = discord::JsonField(user, "username");
		if (id.empty())
			return;
		char pid[24];
		snprintf(pid, sizeof(pid), "%lu", discord::ProcessId());
		s_ipc.SendCommand("SEND_ACTIVITY_JOIN_INVITE",
		    "{\"user_id\":\"" + discord::JsonEscape(id.c_str()) + "\",\"pid\":" + pid + "}");
		char msg[192];
		snprintf(msg, sizeof(msg), "Discord: %s asked to join your game (accepted).\n", name.c_str());
		gEngfuncs.pfnConsolePrint(msg);
	}
}

#ifdef _WIN32
// Lets Discord start the game when a friend clicks "Join" and SBO isn't running (discord-rpc's Discord_Register):
// HKCU\Software\Classes\discord-<app id> -> "<hl.exe>" -game <gamedir>. Per user, no admin rights needed.
static void RegisterLaunchCommand()
{
	wchar_t exe[MAX_PATH];
	if (!GetModuleFileNameW(nullptr, exe, MAX_PATH))
		return;
	wchar_t game[64];
	const char *gamedir = gEngfuncs.pfnGetGameDirectory();
	MultiByteToWideChar(CP_UTF8, 0, gamedir && gamedir[0] ? gamedir : "syndicate", -1, game, 64);

	wchar_t key[128], cmd[MAX_PATH + 96], name[128];
	_snwprintf(key, 128, L"Software\\Classes\\discord-%hs", SBO_DISCORD_APP_ID);
	_snwprintf(cmd, MAX_PATH + 96, L"\"%s\" -game %s", exe, game);
	_snwprintf(name, 128, L"URL:Run game %hs protocol", SBO_DISCORD_APP_ID);
	RegSetKeyValueW(HKEY_CURRENT_USER, key, nullptr, REG_SZ, name, (DWORD)((wcslen(name) + 1) * sizeof(wchar_t)));
	RegSetKeyValueW(HKEY_CURRENT_USER, key, L"URL Protocol", REG_SZ, L"", sizeof(wchar_t));
	wchar_t sub[160];
	_snwprintf(sub, 160, L"%s\\DefaultIcon", key);
	RegSetKeyValueW(HKEY_CURRENT_USER, sub, nullptr, REG_SZ, exe, (DWORD)((wcslen(exe) + 1) * sizeof(wchar_t)));
	_snwprintf(sub, 160, L"%s\\shell\\open\\command", key);
	RegSetKeyValueW(HKEY_CURRENT_USER, sub, nullptr, REG_SZ, cmd, (DWORD)((wcslen(cmd) + 1) * sizeof(wchar_t)));
}
#else
// The same on Linux, the way discord-rpc registers a Steam game (discord_register_linux.cpp,
// Discord_RegisterSteamGame): a desktop entry ~/.local/share/applications/discord-<app id>.desktop that handles the
// URL scheme discord-<app id>, made the scheme's default handler with xdg-mime. The command starts the mod through
// Steam, xdg-open steam://rungameid/<mod's Steam game ID>: hl_linux started outside Steam has no Steam runtime and
// crashes. discord-rpc's "%u" is left out: xdg-open takes one URL, and the join arrives over the socket anyway.
// Per user. Nothing happens without $HOME; a missing xdg-mime only loses the association.
static void RegisterLaunchCommand()
{
	const char *home = getenv("HOME");
	if (!home || !home[0])
		return;

	// the game directory is a plain folder name; anything else falls back like the Windows code's default
	const char *gamedir = gEngfuncs.pfnGetGameDirectory();
	std::string game = gamedir && gamedir[0] ? gamedir : "syndicate";
	for (size_t i = 0; i < game.size(); i++)
	{
		if (!isalnum((unsigned char)game[i]) && game[i] != '_' && game[i] != '-')
		{
			game = "syndicate";
			break;
		}
	}

	// 70 = Half-Life, the Steam app the mod runs on
	std::string entry = "[Desktop Entry]\nName=Game " SBO_DISCORD_APP_ID "\nExec=xdg-open steam://rungameid/"
	    + discord::SteamModGameId(70, game.c_str())
	    + "\nType=Application\nNoDisplay=true\nCategories=Discord;Games;\n"
	      "MimeType=x-scheme-handler/discord-" SBO_DISCORD_APP_ID ";\n";

	std::string path = std::string(home) + "/.local";
	mkdir(path.c_str(), 0755);
	path += "/share";
	mkdir(path.c_str(), 0755);
	path += "/applications";
	mkdir(path.c_str(), 0755);
	path += "/discord-" SBO_DISCORD_APP_ID ".desktop";

	// unchanged since the last start: nothing to write, and no xdg-mime process
	std::string old;
	if (FILE *f = fopen(path.c_str(), "r"))
	{
		char buf[512];
		size_t n;
		while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
			old.append(buf, n);
		fclose(f);
	}
	if (old == entry)
		return;

	FILE *f = fopen(path.c_str(), "w");
	if (!f)
		return;
	fwrite(entry.data(), 1, entry.size(), f);
	fclose(f);

	// discord-rpc: system(). The application ID is compiled in, nothing here comes from outside.
	if (system("xdg-mime default discord-" SBO_DISCORD_APP_ID ".desktop x-scheme-handler/discord-" SBO_DISCORD_APP_ID
	           " >/dev/null 2>&1") != 0)
		LogToConsole("Discord: could not register the join handler (xdg-mime).\n");
}
#endif

void DiscordRpc_Init()
{
	static const char *const s_events[] = {"ACTIVITY_JOIN", "ACTIVITY_JOIN_REQUEST", nullptr};
	cl_discord_rpc = CVAR_CREATE("cl_discord_rpc", "1", FCVAR_ARCHIVE);
	s_ipc.Init(SBO_DISCORD_APP_ID, LogToConsole, s_events, OnDiscordEvent);
	if (SBO_DISCORD_APP_ID[0])
		RegisterLaunchCommand();
}

// "maps/co_aemos.bsp" -> "co_aemos"
static void BaseMapName(const char *level, char *out, size_t outSize)
{
	const char *base = strrchr(level, '/');
	base = base ? base + 1 : level;
	strncpy(out, base, outSize - 1);
	out[outSize - 1] = 0;
	char *dot = strrchr(out, '.');
	if (dot)
		*dot = 0;
}

// Game mode from the map prefix, as the server's InstallGameRules (gamerules.cpp) picks it.
static const char *GameMode(const char *map)
{
	if (!strncmp(map, "co_", 3))
		return "Co-op";
	if (!strncmp(map, "br_", 3))
		return "Battle Royale";
	if (!strncmp(map, "sp_", 3))
		return "Teamplay";
	return "Bounty Killer";
}

// Server name without SBO/BHL colour codes (^0-^9, ^xRGB with three hex digits, ^#RRGGBB with six) and control
// characters.
static std::string CleanName(const char *s)
{
	std::string out;
	for (; s && *s; s++)
	{
		if (s[0] == '^' && s[1] >= '0' && s[1] <= '9')
		{
			s++;
			continue;
		}
		if (s[0] == '^' && (s[1] == 'x' || s[1] == 'X') && isxdigit((unsigned char)s[2]) && isxdigit((unsigned char)s[3]) && isxdigit((unsigned char)s[4]))
		{
			s += 4;
			continue;
		}
		if (s[0] == '^' && s[1] == '#' && isxdigit((unsigned char)s[2]) && isxdigit((unsigned char)s[3]) && isxdigit((unsigned char)s[4])
		    && isxdigit((unsigned char)s[5]) && isxdigit((unsigned char)s[6]) && isxdigit((unsigned char)s[7]))
		{
			s += 7;
			continue;
		}
		if ((unsigned char)*s >= 0x20)
			out += *s;
	}
	while (!out.empty() && out.back() == ' ')
		out.pop_back();
	return out;
}

static int PlayerCount()
{
	int n = 0;
	for (int i = 1; i <= gEngfuncs.GetMaxClients(); i++)
	{
		hud_player_info_t info;
		memset(&info, 0, sizeof(info));
		GetPlayerInfo(i, &info);
		if (info.name && info.name[0])
			n++;
	}
	return n;
}

static std::string BuildActivity()
{
	using discord::JsonEscape;
	const char *level = gEngfuncs.pfnGetLevelName();
	std::string json = "{";
	// The game and its version (the client's own, as on the Advanced dialog's Version tab), in the large image's
	// hover text; Discord's first line is the application's name from the developer portal.
	const std::string assets = ",\"assets\":{\"large_image\":\"" SBO_DISCORD_IMAGE "\",\"large_text\":\"Syndicate Black Ops "
	    + JsonEscape(SboVersion_Number()) + "\"}";

	if (!level || !level[0])
	{
		s_session.clear();
		json += "\"details\":\"In the main menu\"";
		json += ",\"state\":\"Version " + JsonEscape(SboVersion_Number()) + "\"";
		return json + assets + "}";
	}

	char map[64];
	BaseMapName(level, map, sizeof(map));
	std::string address = JoinableServerAddress();
	// a new map, or another server with the same map (connecting from one server straight to the next)
	if (s_session != std::string(map) + "@" + address)
	{
		s_session = std::string(map) + "@" + address;
		s_mapStart = (long long)time(nullptr);
	}

	std::string server = CleanName(gViewPort ? gViewPort->m_szServerName : "");
	std::string state = GameMode(map);
	state += " | ";
	state += map;
	if (g_iUser1)
		state += " | Spectating";

	// Discord refuses the whole update for a details or state line under 2 characters
	json += "\"details\":\"" + JsonEscape(server.size() < 2 ? "Playing online" : server.c_str()) + "\"";
	json += ",\"state\":\"" + JsonEscape(state.c_str()) + "\"";
	char buf[160];
	snprintf(buf, sizeof(buf), ",\"timestamps\":{\"start\":%lld}", s_mapStart);
	json += buf;
	json += assets;
	int maxPlayers = gEngfuncs.GetMaxClients();
	if (maxPlayers > 1)
	{
		// Same party id for everyone on the server; Discord groups them and shows "(n of max)", and hides Join
		// while the server is full. Privacy 1 (public): friends get "Join" right away instead of only "Ask to
		// Join" (Discord's party privacy; the friend's own Discord privacy settings still apply).
		int players = PlayerCount();
		if (players < 1)
			players = 1; // the player is on the server even before the scoreboard has the names
		if (players > maxPlayers)
			players = maxPlayers;
		snprintf(buf, sizeof(buf), "\",\"size\":[%d,%d]", players, maxPlayers);
		json += ",\"party\":{\"id\":\"sbo-" + JsonEscape(address.empty() ? map : address.c_str()) + buf;
		json += address.empty() ? "}" : ",\"privacy\":1}";
		// Join secret = the server address: Discord offers "Join" (and "Ask to Join") to friends, and the player
		// can invite people from Discord (OnDiscordEvent).
		if (!address.empty())
			json += ",\"secrets\":{\"join\":\"" + JsonEscape(address.c_str()) + "\"}";
	}
	return json + "}";
}

void DiscordRpc_Frame()
{
	// HUD_Frame's argument is the frame time, not a clock: use a monotonic clock of our own.
	static const auto s_t0 = std::chrono::steady_clock::now();
	const double time = std::chrono::duration<double>(std::chrono::steady_clock::now() - s_t0).count();

	if (!cl_discord_rpc)
		return;

	if (cl_discord_rpc->value == 0 || !SBO_DISCORD_APP_ID[0])
	{
		if (s_active)
		{
			s_ipc.Disconnect();
			s_active = false;
		}
		return;
	}
	s_active = true;

	if (time >= s_nextRebuild)
	{
		s_nextRebuild = time + REBUILD_INTERVAL;
		s_ipc.SetActivity(BuildActivity());
	}
	s_ipc.Update(time);
}
