//=========================================================
// env_hudhint: a key hint on the HUD ("E  Use item"): the key the player bound to a command and what it does.
// docs-site/docs/mapping/entities/env_hudhint.md, sdk/syndicate.fgd.
//
// Port of halflife-featureful's env_hudhint (FreeSlave/halflife-featureful, dlls/maprules.cpp CEnvHudHint, the
// client's cl_dll/hud_hint.cpp): "command" names the command, the client finds the key bound to it and, without a
// "message", the command's description in gfx/shell/kb_act.lst. SBO: the message is the entity's own text (featureful:
// a messages.json ID), the hint is drawn like game_timer's box, and the entity has a hold time, Off, All Players, once
// per player and Show on player spawn.
//=========================================================

#ifndef ENV_HUDHINT_H
#define ENV_HUDHINT_H

class CBasePlayer;

// env_hudhint spawnflags
#define SF_HUDHINT_ALLPLAYERS		1	// every player in play; default: the activator (a player)
#define SF_HUDHINT_ONCE				2	// each player sees it once (per map)
#define SF_HUDHINT_ON_SPAWN			4	// shown to every player when he spawns into play

// The HudHint message (client: src/cl_dll/vgui2/hud_hint.cpp): byte show, short id (the entity's index);
// show 1: short hold time in tenths of a second (0 = until hidden), string command, string message
#define HUDHINT_MAX_COMMAND			47	// bytes of "command" sent
#define HUDHINT_MAX_MESSAGE			127	// bytes of "message" sent (with the command: under the 192-byte message limit)

// The player spawned (CBasePlayer::Spawn): the hints with "Show on player spawn"
void HudHint_PlayerSpawned( CBasePlayer *pPlayer );

#endif // ENV_HUDHINT_H
