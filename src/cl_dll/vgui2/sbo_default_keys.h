//========= SBO VGUI2: default keys for an existing config.cfg =========//
//
// Purpose: What a key's binding runs, and which default keys a player with a config.cfg of his own gets once
//          (docs/DEFAULT_BINDS.md): default.cfg only reaches a game folder without a config.cfg. No SDK or engine
//          dependencies (tests/default_keys/ builds it alone).
//=================================================================//

#ifndef SBO_DEFAULT_KEYS_H
#define SBO_DEFAULT_KEYS_H

#include <stddef.h>
#include <string.h>

#include <string>
#include <vector>

namespace sboui
{
constexpr int NUM_ENGINE_KEYS = 256; // keys.c keybindings[256]

//! Does the binding run the command? 'command' has no '+'/'-'. A binding's leading '+' is skipped (the engine binds
//! "+reload", the key's release runs "-reload"). wholeBinding: only "+reload" itself; otherwise any command of a
//! multi-command binding ("+reload; say reloading") with any arguments ("impulse 201"). Case doesn't matter.
inline bool BindingRunsCommand(const char *binding, const char *command, bool wholeBinding)
{
	auto lower = [](char c) { return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c; };
	while (binding && *binding)
	{
		while (*binding == ' ' || *binding == '\t')
			binding++;
		if (*binding == '+')
			binding++;

		size_t len = 0;
		while (command[len] && lower(binding[len]) == lower(command[len]))
			len++;
		if (!command[len])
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

//! The console commands that give a player with his own config.cfg the default keys of the objectives (H) and the map
//! briefing (B), "" for none. bindings: what each of the engine's keys runs, by key number (letters: their lower case
//! ASCII). given: the game folder had its turn already.
//! A key is only set if no key runs the command yet and the key itself is free.
inline std::string MissingDefaultKeys(const std::vector<std::string> &bindings, bool given)
{
	if (given || bindings.size() < (size_t)NUM_ENGINE_KEYS)
		return "";

	auto isBound = [&bindings](const char *command)
	{
		for (const std::string &binding : bindings)
		{
			if (BindingRunsCommand(binding.c_str(), command, false))
				return true;
		}
		return false;
	};

	std::string commands;
	if (!isBound("objectives") && bindings['h'].empty())
		commands += "bind \"h\" \"objectives\"\n";
	if (!isBound("showbriefing") && bindings['b'].empty())
		commands += "bind \"b\" \"showbriefing\"\n";
	return commands;
}
} // namespace sboui

#endif // SBO_DEFAULT_KEYS_H
