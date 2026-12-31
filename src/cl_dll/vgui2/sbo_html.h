//========= SBO: HTML MOTD and map briefings, text checks =========//
//
// Purpose: what decides whether a MOTD is shown as a web page (docs/HTML_MOTD.md), in plain C++ (no SDK or SBO
//          headers) so tests/html_motd/run_test.sh can build it alone with ASan/UBSan.
//            * IsURL:  the MOTD is a web address (Counter-Strike 1.6: the MOTD window loads that page)
//            * IsHtml: the MOTD is HTML (it starts with "<!DOCTYPE html" or "<html", as an HTML MOTD written for
//                      Counter-Strike 1.6 does)
//          Anything else is plain text, shown as before.
//            * AsksForKeyboard: a map's page has the line that asks for the keyboard
//            * MayOpen: where a page may go on to
//=================================================================//

#ifndef SBO_VGUI2_SBO_HTML_H
#define SBO_VGUI2_SBO_HTML_H

#include <stddef.h>
#include <string.h>

namespace sbohtml
{
//! The next character of a URL ("%20": the one it stands for); url goes on past it
inline char NextURLChar(const char *&url)
{
	const auto digit = [](char c) {
		return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
	};
	if (url[0] == '%' && digit(url[1]) >= 0 && digit(url[2]) >= 0)
	{
		url += 3;
		return (char)(digit(url[-2]) * 16 + digit(url[-1]));
	}
	return *url++;
}

//! a-z for A-Z
inline char LowerCase(char c)
{
	return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

//! True if url is a file ("file:///...", or "file://<computer>/..." for a game folder on a network path) whose name is
//! path's ("maps/<map>.htm": the part after the last '/'), in small or capital letters: Windows makes no difference.
inline bool IsFileURLOf(const char *url, const char *path)
{
	if (!url || !path || strncmp(url, "file://", 7) != 0)
		return false;
	const size_t length = strcspn(url, "?#"); // the page with a parameter, or at an anchor, is the same page
	const char *urlName = url + length;
	while (urlName[-1] != '/')
		urlName--;
	const char *slash = strrchr(path, '/');
	const char *name = slash ? slash + 1 : path;
	if (!*name || urlName < url + 8) // "file://name": the name of a computer
		return false;
	while (urlName < url + length && *name && LowerCase(NextURLChar(urlName)) == LowerCase(*name))
		name++;
	return urlName == url + length && !*name;
}

//! True if url is a file in folder ("file:///.../maps/", as the browser writes it) or in a folder under it
inline bool IsInFolder(const char *url, const char *folder)
{
	const size_t length = strlen(folder);
	if (!length || strncmp(url, folder, length) != 0)
		return false;
	// and does not leave it again: "..", also written with %2E, %2F or %5C
	int dots = 0; // of a name that has only dots so far, else -1
	for (const char *p = url + length;;)
	{
		const char c = *p && *p != '?' && *p != '#' ? NextURLChar(p) : 0;
		if (!c || c == '/' || c == '\\')
		{
			if (dots == 2)
				return false;
			if (!c)
				return true;
			dots = 0;
		}
		else
			dots = c == '.' && dots >= 0 ? dots + 1 : -1;
	}
}

//! Skips an UTF-8 byte order mark and white space (space, tab, CR, LF, FF, VT).
inline const char *SkipLeadingSpace(const char *text)
{
	if ((unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF)
		text += 3;
	while (*text == ' ' || *text == '\t' || *text == '\r' || *text == '\n' || *text == '\f' || *text == '\v')
		text++;
	return text;
}

//! True if text starts with prefix, ignoring ASCII case. Stops at text's terminating 0.
inline bool StartsWithNoCase(const char *text, const char *prefix)
{
	for (; *prefix; text++, prefix++)
	{
		if (LowerCase(*text) != LowerCase(*prefix)) // also the end of text
			return false;
	}
	return true;
}

//! True if text (after a BOM and white space) starts with "http://" or "https://" and has a host after it.
inline bool IsURL(const char *text)
{
	if (!text)
		return false;
	text = SkipLeadingSpace(text);
	size_t n;
	if (StartsWithNoCase(text, "https://"))
		n = 8;
	else if (StartsWithNoCase(text, "http://"))
		n = 7;
	else
		return false;
	char c = text[n];
	return c != 0 && c != '/' && c != ' ' && c != '\t' && c != '\r' && c != '\n';
}

//! True if text (after a BOM and white space) starts with "<!DOCTYPE html" or with "<html" followed by '>', '/'
//! or white space (ASCII case ignored).
inline bool IsHtml(const char *text)
{
	if (!text)
		return false;
	text = SkipLeadingSpace(text);
	if (StartsWithNoCase(text, "<!doctype html"))
		return true;
	if (!StartsWithNoCase(text, "<html"))
		return false;
	char c = text[5];
	return c == '>' || c == '/' || c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f';
}

//! True if a page may go to url, in itself or in a frame: the web, the files of its own folder (IsInFolder; "": none) and
//! what it makes itself. Not steam://, mailto: and the other programs' links, not the other files of the computer.
inline bool MayOpen(const char *url, const char *folder)
{
	if (!url)
		return false;
	if (StartsWithNoCase(url, "http://") || StartsWithNoCase(url, "https://") || StartsWithNoCase(url, "data:")
	    || StartsWithNoCase(url, "blob:"))
		return true;
	const size_t length = strcspn(url, "?#");
	if ((length == 11 && StartsWithNoCase(url, "about:blank")) || (length == 12 && StartsWithNoCase(url, "about:srcdoc")))
		return true;
	return IsInFolder(url, folder);
}

//! HTML white space
inline bool IsSpace(char c)
{
	return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f';
}

//! Reads the next attribute of a tag (text: after the tag's name or the last attribute) into name and value ("" without
//! one; cut to their size). Returns the text after it, nullptr at the end of the tag or the text.
inline const char *NextAttribute(const char *text, char *name, size_t nameSize, char *value, size_t valueSize)
{
	size_t n = 0, v = 0;
	name[0] = value[0] = 0;
	while (IsSpace(*text) || *text == '/')
		text++;
	if (!*text || *text == '>')
		return nullptr;
	for (; *text && *text != '>' && *text != '=' && *text != '/' && !IsSpace(*text); text++)
	{
		if (n + 1 < nameSize)
			name[n++] = *text;
	}
	name[n] = 0;
	while (IsSpace(*text))
		text++;
	if (*text != '=')
		return text;
	text++;
	while (IsSpace(*text))
		text++;
	const char quote = (*text == '"' || *text == '\'') ? *text++ : 0;
	for (; *text && (quote ? *text != quote : (*text != '>' && !IsSpace(*text))); text++)
	{
		if (v + 1 < valueSize)
			value[v++] = *text;
	}
	value[v] = 0;
	if (quote && *text)
		text++;
	return text;
}

//! True if the page (its HTML) asks for the keyboard: <meta name="sbo-keyboard" content="yes"> before its <body>, any
//! case, not in a comment, a script or a style sheet.
inline bool AsksForKeyboard(const char *html)
{
	if (!html)
		return false;
	for (const char *p = strchr(html, '<'); p; p = strchr(p, '<'))
	{
		// what is skipped as a whole: up to its end, no end: nothing after it counts
		static const char *const skipped[][2] = {{"<!--", "-->"}, {"<script", "</script"}, {"<style", "</style"}, {"<title", "</title"}};
		const char *end = nullptr;
		for (const auto &s : skipped)
		{
			if (StartsWithNoCase(p, s[0]))
				end = s[1];
		}
		if (end)
		{
			while (*p && !StartsWithNoCase(p, end))
				p++;
			if (!*p)
				return false;
			p++;
			continue;
		}
		if (StartsWithNoCase(p, "<body"))
			return false;
		if (!StartsWithNoCase(p, "<meta") || !(IsSpace(p[5]) || p[5] == '/'))
		{
			p++;
			continue;
		}
		bool keyboard = false, yes = false;
		char name[16], value[16]; // longer than any of the words looked for
		for (const char *a = p + 5; (a = NextAttribute(a, name, sizeof(name), value, sizeof(value))) != nullptr; p = a)
		{
			if (StartsWithNoCase(name, "name") && !name[4])
				keyboard = StartsWithNoCase(value, "sbo-keyboard") && !value[12];
			else if (StartsWithNoCase(name, "content") && !name[7])
				yes = StartsWithNoCase(value, "yes") && !value[3];
		}
		if (keyboard)
			return yes;
		if (*p)
			p++;
	}
	return false;
}

//! The URL to give the browser: text without its leading BOM / white space and without trailing white space,
//! copied into out (always 0-terminated). False (out = "") if it doesn't fit.
inline bool CopyURL(const char *text, char *out, size_t outSize)
{
	if (!out || outSize == 0)
		return false;
	out[0] = 0;
	if (!text)
		return false;
	text = SkipLeadingSpace(text);
	size_t len = 0;
	while (text[len])
		len++;
	while (len > 0 && (text[len - 1] == ' ' || text[len - 1] == '\t' || text[len - 1] == '\r' || text[len - 1] == '\n'))
		len--;
	if (len + 1 > outSize)
		return false;
	for (size_t i = 0; i < len; i++)
		out[i] = text[i];
	out[len] = 0;
	return true;
}
} // namespace sbohtml

#endif // SBO_VGUI2_SBO_HTML_H
