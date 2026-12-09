// A stand-in for the Discord desktop app, for testing the real game (client.dll / client.so) without Discord or a
// Discord account. Serves the local RPC socket the game connects to (Windows: \\.\pipe\discord-ipc-0; Linux:
// $XDG_RUNTIME_DIR/discord-ipc-0, else $TMPDIR, else /tmp), answers like Discord (READY, SUBSCRIBE and SET_ACTIVITY
// acknowledged), and writes every frame to the log, one line each: "<seconds> <connection> <in|out> <opcode> <json>".
//
// Events Discord would send are injected through a control file: each new line is one event, held until the game
// has subscribed to it (as Discord holds a pending join while it starts the game):
//   join <secret>             ACTIVITY_JOIN: the player clicked Join on a friend's profile or invite
//   request <user id> <name>  ACTIVITY_JOIN_REQUEST: someone asked to join the player's game
//   ping                      a PING (the game answers PONG)
//   close                     closes the connection the way Discord does when it quits (the game reconnects)
//
// Usage: fake_discord_live <log file> <control file> [seconds, default 600]
// Build: g++ -std=c++17 -O2 -static fake_discord_live.cpp -o fake_discord_live      (Linux)
//        clang-cl /EHsc /O2 /MT fake_discord_live.cpp /Fefake_discord_live.exe     (Windows, as run_test_wine.sh)
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <chrono>
#include <string>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

static FILE *s_log;
static int s_conn;
static const auto s_t0 = std::chrono::steady_clock::now();

static double Now()
{
	return std::chrono::duration<double>(std::chrono::steady_clock::now() - s_t0).count();
}

static void Log(const char *dir, uint32_t op, const std::string &json)
{
	fprintf(s_log, "%.2f %d %s %u %s\n", Now(), s_conn, dir, op, json.c_str());
	fflush(s_log);
}

#ifdef _WIN32
typedef HANDLE Conn;
static const Conn NO_CONN = INVALID_HANDLE_VALUE;
static HANDLE s_listen = INVALID_HANDLE_VALUE;

static Conn Accept()
{
	if (s_listen == INVALID_HANDLE_VALUE)
	{
		s_listen = CreateNamedPipeW(L"\\\\.\\pipe\\discord-ipc-0", PIPE_ACCESS_DUPLEX,
		                            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_NOWAIT, 1, 65536, 65536, 0, nullptr);
		if (s_listen == INVALID_HANDLE_VALUE)
		{
			fprintf(stderr, "CreateNamedPipe failed (%lu): is Discord (or another fake) running?\n", GetLastError());
			exit(2);
		}
	}
	if (ConnectNamedPipe(s_listen, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED)
	{
		DWORD mode = PIPE_READMODE_BYTE | PIPE_WAIT;
		SetNamedPipeHandleState(s_listen, &mode, nullptr, nullptr);
		Conn c = s_listen;
		s_listen = INVALID_HANDLE_VALUE;
		return c;
	}
	return NO_CONN;
}

// -1 broken, else bytes read (0 = nothing yet)
static long Read(Conn c, char *buf, size_t n)
{
	DWORD avail = 0;
	if (!PeekNamedPipe(c, nullptr, 0, nullptr, &avail, nullptr))
		return -1;
	if (!avail)
		return 0;
	DWORD got = 0;
	if (!ReadFile(c, buf, avail < n ? avail : (DWORD)n, &got, nullptr))
		return -1;
	return (long)got;
}

static bool Write(Conn c, const std::string &data)
{
	DWORD w = 0;
	return WriteFile(c, data.data(), (DWORD)data.size(), &w, nullptr) && w == data.size();
}

static void CloseConn(Conn c)
{
	DisconnectNamedPipe(c);
	CloseHandle(c);
}

static void Idle() { Sleep(20); }
#else
typedef int Conn;
static const Conn NO_CONN = -1;
static int s_listen = -1;
static std::string s_path;

static Conn Accept()
{
	if (s_listen < 0)
	{
		const char *dir = getenv("XDG_RUNTIME_DIR");
		if (!dir || !*dir)
			dir = getenv("TMPDIR");
		if (!dir || !*dir)
			dir = "/tmp";
		sockaddr_un addr{};
		addr.sun_family = AF_UNIX;
		if (snprintf(addr.sun_path, sizeof(addr.sun_path), "%s/discord-ipc-0", dir) >= (int)sizeof(addr.sun_path))
		{
			fprintf(stderr, "socket path too long: %s/discord-ipc-0\n", dir);
			exit(2);
		}
		// a socket file left by an earlier run (nobody listens on it): Discord replaces it the same way
		int probe = socket(AF_UNIX, SOCK_STREAM, 0);
		if (connect(probe, (sockaddr *)&addr, sizeof(addr)) != 0)
			unlink(addr.sun_path);
		close(probe);
		s_listen = socket(AF_UNIX, SOCK_STREAM, 0);
		if (bind(s_listen, (sockaddr *)&addr, sizeof(addr)) != 0 || listen(s_listen, 1) != 0)
		{
			fprintf(stderr, "cannot listen on %s (%s): is Discord (or another fake) running?\n", addr.sun_path, strerror(errno));
			exit(2);
		}
		fcntl(s_listen, F_SETFL, fcntl(s_listen, F_GETFL) | O_NONBLOCK);
		s_path = addr.sun_path;
		fprintf(s_log, "%.2f - listening on %s\n", Now(), addr.sun_path);
	}
	int c = accept(s_listen, nullptr, nullptr);
	if (c >= 0)
		fcntl(c, F_SETFL, fcntl(c, F_GETFL) | O_NONBLOCK);
	return c;
}

static long Read(Conn c, char *buf, size_t n)
{
	long r = (long)recv(c, buf, n, 0);
	if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
		return 0;
	return r <= 0 ? -1 : r;
}

static bool Write(Conn c, const std::string &data)
{
	size_t off = 0;
	while (off < data.size())
	{
		ssize_t n = send(c, data.data() + off, data.size() - off, MSG_NOSIGNAL);
		if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
			continue;
		if (n <= 0)
			return false;
		off += (size_t)n;
	}
	return true;
}

static void CloseConn(Conn c) { close(c); }
static void Idle() { usleep(20000); }
#endif

static bool Send(Conn c, uint32_t op, const std::string &json)
{
	std::string frame(8, '\0');
	uint32_t len = (uint32_t)json.size();
	for (int i = 0; i < 4; i++)
	{
		frame[i] = (char)((op >> (8 * i)) & 0xff);
		frame[4 + i] = (char)((len >> (8 * i)) & 0xff);
	}
	Log("out", op, json);
	return Write(c, frame + json);
}

// "nonce":"<value>" of a command, for the acknowledgement
static std::string Nonce(const std::string &json)
{
	size_t p = json.find("\"nonce\":\"");
	if (p == std::string::npos)
		return "null";
	p += 9;
	size_t e = json.find('"', p);
	return "\"" + json.substr(p, e - p) + "\"";
}

static std::string Field(const std::string &json, const char *key)
{
	std::string pat = std::string("\"") + key + "\":\"";
	size_t p = json.find(pat);
	if (p == std::string::npos)
		return "";
	p += pat.size();
	return json.substr(p, json.find('"', p) - p);
}

int main(int argc, char **argv)
{
	if (argc < 3)
	{
		fprintf(stderr, "usage: fake_discord_live <log file> <control file> [seconds]\n");
		return 1;
	}
	s_log = fopen(argv[1], "ab");
	if (!s_log)
		return 1;
	const char *control = argv[2];
	double until = argc > 3 ? atof(argv[3]) : 600;
	long controlRead = 0;
	{
		// events already in the control file at start are meant for the first connection
		FILE *f = fopen(control, "ab");
		if (f)
			fclose(f);
	}

	std::vector<std::string> pending; // injected events not delivered yet
	Conn c = NO_CONN;
	std::string buf;
	bool subscribed[2] = {false, false}; // ACTIVITY_JOIN, ACTIVITY_JOIN_REQUEST
	fprintf(s_log, "%.2f - start, control file %s\n", Now(), control);
	fflush(s_log);

	while (Now() < until)
	{
		// new control lines
		if (FILE *f = fopen(control, "rb"))
		{
			fseek(f, controlRead, SEEK_SET);
			char line[512];
			while (fgets(line, sizeof(line), f))
			{
				if (!strchr(line, '\n'))
					break; // incomplete line: read it next time
				controlRead += (long)strlen(line);
				line[strcspn(line, "\r\n")] = 0;
				if (line[0])
				{
					pending.push_back(line);
					fprintf(s_log, "%.2f - control: %s\n", Now(), line);
					fflush(s_log);
				}
			}
			fclose(f);
		}

		if (c == NO_CONN)
		{
			c = Accept();
			if (c == NO_CONN)
			{
				Idle();
				continue;
			}
			s_conn++;
			buf.clear();
			subscribed[0] = subscribed[1] = false;
			fprintf(s_log, "%.2f %d connected\n", Now(), s_conn);
			fflush(s_log);
		}

		char tmp[4096];
		long n = Read(c, tmp, sizeof(tmp));
		if (n < 0)
		{
			fprintf(s_log, "%.2f %d closed by the game\n", Now(), s_conn);
			fflush(s_log);
			CloseConn(c);
			c = NO_CONN;
			continue;
		}
		buf.append(tmp, (size_t)n);
		while (buf.size() >= 8)
		{
			const unsigned char *h = (const unsigned char *)buf.data();
			uint32_t op = h[0] | (h[1] << 8) | (h[2] << 16) | ((uint32_t)h[3] << 24);
			uint32_t len = h[4] | (h[5] << 8) | (h[6] << 16) | ((uint32_t)h[7] << 24);
			if (buf.size() < 8 + (size_t)len)
				break;
			std::string json = buf.substr(8, len);
			buf.erase(0, 8 + (size_t)len);
			Log("in", op, json);
			std::string cmd = Field(json, "cmd");
			if (op == 0)
				Send(c, 1, "{\"cmd\":\"DISPATCH\",\"evt\":\"READY\",\"nonce\":null,\"data\":{\"v\":1,\"config\":{},"
				           "\"user\":{\"id\":\"100000000000000001\",\"username\":\"fake-discord\"}}}");
			else if (op == 3)
				Send(c, 4, json);
			else if (op == 1 && cmd == "SUBSCRIBE")
			{
				std::string evt = Field(json, "evt");
				if (evt == "ACTIVITY_JOIN")
					subscribed[0] = true;
				if (evt == "ACTIVITY_JOIN_REQUEST")
					subscribed[1] = true;
				Send(c, 1, "{\"cmd\":\"SUBSCRIBE\",\"evt\":null,\"nonce\":" + Nonce(json) + ",\"data\":{\"evt\":\"" + evt + "\"}}");
			}
			else if (op == 1 && cmd == "SET_ACTIVITY")
				Send(c, 1, "{\"cmd\":\"SET_ACTIVITY\",\"evt\":null,\"nonce\":" + Nonce(json) + ",\"data\":{}}");
			else if (op == 1)
				Send(c, 1, "{\"cmd\":\"" + cmd + "\",\"evt\":null,\"nonce\":" + Nonce(json) + ",\"data\":null}");
		}

		// deliver what the game has subscribed to, in order
		while (c != NO_CONN && !pending.empty())
		{
			std::string ev = pending.front();
			char a[256] = "", b[256] = "";
			if (!strncmp(ev.c_str(), "join ", 5) && subscribed[0])
			{
				sscanf(ev.c_str() + 5, "%255s", a);
				Send(c, 1, std::string("{\"cmd\":\"DISPATCH\",\"evt\":\"ACTIVITY_JOIN\",\"nonce\":null,\"data\":{\"secret\":\"") + a + "\"}}");
			}
			else if (!strncmp(ev.c_str(), "request ", 8) && subscribed[1])
			{
				sscanf(ev.c_str() + 8, "%255s %255s", a, b);
				Send(c, 1, std::string("{\"cmd\":\"DISPATCH\",\"evt\":\"ACTIVITY_JOIN_REQUEST\",\"nonce\":null,\"data\":{"
				                       "\"activity\":{\"party\":{\"id\":\"sbo-request-test\"}},\"type\":1,"
				                       "\"user\":{\"id\":\"") + a + "\",\"username\":\"" + b + "\"}}}");
			}
			else if (ev == "ping")
				Send(c, 3, "{\"ping\":1}");
			else if (ev == "close")
			{
				Send(c, 2, "{\"code\":1000,\"message\":\"fake Discord closed\"}");
				CloseConn(c);
				c = NO_CONN;
			}
			else if (!strncmp(ev.c_str(), "join ", 5) || !strncmp(ev.c_str(), "request ", 8))
				break; // not subscribed yet: hold it
			else
				fprintf(s_log, "%.2f - unknown control line: %s\n", Now(), ev.c_str());
			pending.erase(pending.begin());
		}
		Idle();
	}
	if (c != NO_CONN)
		CloseConn(c);
#ifndef _WIN32
	if (!s_path.empty())
		unlink(s_path.c_str()); // the game would otherwise keep trying a socket nobody serves
#endif
	fprintf(s_log, "%.2f - end\n", Now());
	fclose(s_log);
	return 0;
}
