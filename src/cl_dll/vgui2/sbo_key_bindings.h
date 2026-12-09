//========= SBO VGUI2: key bindings in texts =========//
//
// Purpose: The key a player bound to a command, as the texts of map entities show it (env_tutor's "%+command%",
//          env_hudhint's key), the command's description from gfx/shell/kb_act.lst (Options > Keyboard's list,
//          env_hudhint without a message) and the parser of GameUI's list files (kb_act.lst, kb_def.lst).
//
// SDK world (hl1_source_sdk headers).
//=================================================================//

#ifndef SBO_KEY_BINDINGS_H
#define SBO_KEY_BINDINGS_H

#include <wchar.h>

#include <string>
#include <utility>
#include <vector>

namespace sboui
{
//! The engine's name of the primary key bound to the command ("r", "MOUSE1", "SPACE"), nullptr if none. A leading
//! '+' / '-' of the command is ignored.
const char *FindKeyForCommand(const char *command);

//! The key bound to the command in capitals ("R", "MOUSE1"); unbound: "UNBOUND".
void KeyForCommand(const char *command, wchar_t *out, int outChars);

//! "%+command%" / "%command%" -> the key bound to the command, "%n" -> the local player's name. text holds at most
//! textChars characters (the terminator included).
void ReplaceKeyPlaceholders(wchar_t *text, int textChars);

//! The command's description in gfx/shell/kb_act.lst ("+use" -> "Use item (buttons, scientists, ...)"), a "#token"
//! localized; nullptr if the list has none. Without a '+' / '-' the "+command" entry is found too. The file is read
//! once.
const wchar_t *KeyActionDescription(const char *command);

//! "command" "text" pairs of a GameUI list file (kb_act.lst, kb_def.lst): quoted or bare tokens, // comments.
std::vector<std::pair<std::string, std::string>> ParseKeyListPairs(const std::string &text, size_t maxPairs);
} // namespace sboui

#endif // SBO_KEY_BINDINGS_H
