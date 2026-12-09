//========= SBO VGUI2: key bindings in texts =========//
//
// Purpose: see sbo_key_bindings.h.
//=================================================================//

#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include <map>

#include <tier2/tier2.h>
#include <IGameUIFuncs.h>
#include <tier1/strtools.h>
#include <FileSystem.h>
#include <vgui/ILocalize.h>
#include <vgui_controls/Controls.h>

#include "sbo_bridge.h"
#include "sbo_key_bindings.h"
#include "sbo_menus.h"
#include "vgui2_api.h"

namespace
{
const char *KB_ACT_LIST = "gfx/shell/kb_act.lst";

void AppendWide(wchar_t *out, size_t &o, size_t outChars, const wchar_t *value)
{
	for (; *value && o < outChars - 1; value++)
		out[o++] = *value;
}

bool IsCommandChar(wchar_t c)
{
	return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'_';
}

// Does the binding run the command? 'command' has no '+'/'-'. A binding's leading '+' is skipped (the engine binds
// "+reload", the key's release runs "-reload"). wholeBinding: only "+reload" itself; otherwise any command of a
// multi-command binding ("+reload; say reloading") with any arguments ("impulse 201").
bool BindingRunsCommand(const char *binding, const char *command, bool wholeBinding)
{
	const size_t len = strlen(command);
	while (binding && *binding)
	{
		while (*binding == ' ' || *binding == '\t')
			binding++;
		if (*binding == '+')
			binding++;

		if (!Q_strnicmp(binding, command, (int)len))
		{
			const char next = binding[len];
			if (!next || (!wholeBinding && (next == ' ' || next == '\t' || next == ';')))
				return true;
		}

		if (wholeBinding)
			return false;
		binding = strchr(binding, ';');
		if (binding)
			binding++;
	}
	return false;
}

// kb_act.lst, command (lower case) -> description, read once
std::map<std::string, std::wstring> s_KbAct;
bool s_bKbActRead = false;

std::string Lower(const std::string &text)
{
	std::string out = text;
	for (char &c : out)
		c = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
	return out;
}

void ReadKbAct()
{
	s_bKbActRead = true;
	if (!g_pFullFileSystem)
		return;

	FileHandle_t fh = g_pFullFileSystem->Open(KB_ACT_LIST, "rb");
	if (!fh)
		return;
	unsigned size = g_pFullFileSystem->Size(fh);
	if (size > 64 * 1024)
		size = 64 * 1024;
	std::string text(size, '\0');
	if (size > 0 && g_pFullFileSystem->Read(&text[0], (int)size, fh) != (int)size)
		text.clear();
	g_pFullFileSystem->Close(fh);

	for (const auto &p : sboui::ParseKeyListPairs(text, 512))
	{
		if (p.first.empty() || p.second.empty() || !Q_stricmp(p.first.c_str(), "blank"))
			continue;

		std::wstring description;
		const wchar_t *localized = nullptr;
		if (p.second[0] == '#' && g_pVGuiLocalize)
		{
			localized = g_pVGuiLocalize->Find(p.second.c_str());
			if (!localized)
				localized = g_pVGuiLocalize->Find(p.second.c_str() + 1);
		}
		if (localized)
			description = localized;
		else
		{
			wchar_t wide[256];
			sboui::TextToWide(p.second.c_str(), wide, sizeof(wide));
			description = wide;
		}

		// the first entry of a command counts (as GameUI's list shows it)
		s_KbAct.insert(std::make_pair(Lower(p.first), description));
	}
}
} // namespace

namespace sboui
{
// The engine's name of the primary key bound to the command ("r", "MOUSE1", "SPACE"), nullptr if none: the key
// Options > Keyboard shows in its "Key" column, not the "Alternate" one. GameUI (COptionsSubKeyboard::
// FillInCurrentBindings) walks the keys 0..255 and AddBinding moves the item's key to the alternate slot for each
// further key, so the highest key number is the primary one (MOUSE1 241 over ENTER 13).
// Scans the engine's bindings with IGameUIFuncs::Key_BindingForKey/Key_NameForKey (the engine's GameUI interface,
// as BHL's MOTD uses GetVGUI2KeyCodeForBind): cl_enginefunc_t::Key_LookupBinding (the engine's Key_NameForBinding)
// skips the binding's '+' and compares only strlen(argument) characters, so "+reload" never matches and
// "attack" also matches a "+attack2" key. It's only the fallback if the interface is missing.
const char *FindKeyForCommand(const char *command)
{
	if (command[0] == '+' || command[0] == '-')
		command++;
	if (!command[0])
		return nullptr;

	if (!g_pGameUIFuncs)
		return sbo::LookupKeyBinding(command);

	const int NUM_ENGINE_KEYS = 256; // keys.c keybindings[256]
	for (int pass = 0; pass < 2; pass++)
	{
		for (int keyNum = NUM_ENGINE_KEYS - 1; keyNum >= 0; keyNum--)
		{
			const char *binding = g_pGameUIFuncs->Key_BindingForKey(keyNum);
			if (!binding || !binding[0] || !BindingRunsCommand(binding, command, pass == 0))
				continue;

			const char *key = g_pGameUIFuncs->Key_NameForKey(keyNum);
			if (key && key[0])
				return key;
		}
	}
	return nullptr;
}

// Source's convention (UTIL_ReplaceKeyBindings, the instructor's hint bindings), e.g. "%+reload%" -> "R"
void KeyForCommand(const char *command, wchar_t *out, int outChars)
{
	const char *key = FindKeyForCommand(command);

	char name[96];
	if (key)
	{
		// the engine's key names: "r", "MOUSE1", "SHIFT", ... -> upper case
		size_t i = 0;
		for (; key[i] && i < sizeof(name) - 1; i++)
			name[i] = (key[i] >= 'a' && key[i] <= 'z') ? (char)(key[i] - 'a' + 'A') : key[i];
		name[i] = '\0';
	}
	else
		snprintf(name, sizeof(name), "UNBOUND");

	TextToWide(name, out, outChars * (int)sizeof(wchar_t));
}

void ReplaceKeyPlaceholders(wchar_t *text, int textChars)
{
	if (textChars <= 0)
		return;

	std::wstring buffer(textChars, L'\0');
	wchar_t *out = &buffer[0];
	const size_t outChars = (size_t)textChars;
	size_t o = 0;

	for (const wchar_t *p = text; *p && o < outChars - 1;)
	{
		if (*p == L'%')
		{
			const wchar_t *q = p + 1;
			if (*q == L'+' || *q == L'-')
				q++;
			const wchar_t *nameStart = q;
			while (IsCommandChar(*q) && q - p < 64)
				q++;

			if (q > nameStart && *q == L'%')
			{
				char command[72];
				int n = 0;
				for (const wchar_t *c = p + 1; c < q; c++)
					command[n++] = (char)*c;
				command[n] = '\0';

				wchar_t key[128];
				KeyForCommand(command, key, sizeof(key) / sizeof(key[0]));
				AppendWide(out, o, outChars, key);
				p = q + 1;
				continue;
			}

			if (p[1] == L'n')
			{
				// colour codes (^0..^9, ^xRGB, ^#RRGGBB) follow hud_colortext as far as plain text can: removed, or as typed (0)
				const char *name = sbo::GetPlayerName(sbo::GetLocalPlayerIndex());
				wchar_t value[128];
				TextToWide(VGui2_Chat_RemoveColorCodes(name ? name : ""), value, sizeof(value));
				AppendWide(out, o, outChars, value);
				p += 2;
				continue;
			}
		}

		out[o++] = *p++;
	}

	out[o] = 0;
	memcpy(text, out, (o + 1) * sizeof(wchar_t));
}

const wchar_t *KeyActionDescription(const char *command)
{
	if (!command || !command[0])
		return nullptr;

	if (!s_bKbActRead)
		ReadKbAct();

	const std::string key = Lower(command);
	auto it = s_KbAct.find(key);
	if (it == s_KbAct.end() && key[0] != '+' && key[0] != '-')
		it = s_KbAct.find("+" + key);
	return it != s_KbAct.end() ? it->second.c_str() : nullptr;
}

std::vector<std::pair<std::string, std::string>> ParseKeyListPairs(const std::string &text, size_t maxPairs)
{
	std::vector<std::string> toks;
	size_t i = 0;
	while (i < text.size() && toks.size() < maxPairs * 2)
	{
		const char c = text[i];
		if ((unsigned char)c <= ' ')
		{
			i++;
			continue;
		}
		if (c == '/' && i + 1 < text.size() && text[i + 1] == '/')
		{
			while (i < text.size() && text[i] != '\n')
				i++;
			continue;
		}
		std::string tok;
		if (c == '"')
		{
			i++;
			while (i < text.size() && text[i] != '"' && tok.size() < 128)
				tok += text[i++];
			while (i < text.size() && text[i] != '"')
				i++;
			i++;
		}
		else
		{
			while (i < text.size() && (unsigned char)text[i] > ' ' && tok.size() < 128)
				tok += text[i++];
			while (i < text.size() && (unsigned char)text[i] > ' ')
				i++;
		}
		toks.push_back(tok);
	}
	std::vector<std::pair<std::string, std::string>> pairs;
	for (size_t k = 0; k + 1 < toks.size(); k += 2)
		pairs.push_back(std::make_pair(toks[k], toks[k + 1]));
	return pairs;
}
} // namespace sboui
