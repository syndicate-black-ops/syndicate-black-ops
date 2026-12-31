	/***
*
*	Copyright (c) 1996-2002, Valve LLC. All rights reserved.
*	
*	This product contains software technology licensed from Id 
*	Software, Inc. ("Id Technology").  Id Technology (c) 1996 Id Software, Inc. 
*	All Rights Reserved.
*
*   Use, distribution, and modification of this source code and/or resulting
*   object code is restricted to non-commercial enhancements to products from
*   Valve LLC.  All other use, distribution, or modification is prohibited
*   without written permission from Valve LLC.
*
****/
/*

===== player.cpp ========================================================

  functions dealing with the player

*/

#include "extdll.h"
#include "util.h"

#include "cbase.h"
#include "player.h"
#include "trains.h"
#include "nodes.h"
#include "weapons.h"
#include "soundent.h"
#include "monsters.h"
#include "shake.h"
#include "decals.h"
#include "gamerules.h"
#include "game.h"
#include "usercmd.h"	// SBO 2.0 AFK: AfkCheckInput
#include "pm_shared.h"	// halflife-updated: OBS_NONE
#include "hltv.h"
#include "tutor.h"
#include "game_messagebox.h"
#include "env_overlay.h"	// SBO 2.0: env_overlay
#include "overlay_shared.h"
#include "objective_shared.h"	// SBO 2.0: trigger_objective
#include "waypoint_shared.h"	// SBO 2.1: info_waypoint
#include "colorcorrection.h"	// SBO 2.0: color_correction
#include "colorcorrection_shared.h"
#include "game_timer.h"
#include "env_hudhint.h"	// SBO 2.3: env_hudhint "Show on player spawn"
#include "triggers.h"	// ReGameDLL_CS: CClientFog (env_fog)
#include "sbo_test.h"	// SBO_TEST_COMMANDS builds: test_shotluck (docs/dev/ENTITY_TESTS.md)
#include "effects.h"	// SoHL: EnvSky_SendState (env_sky)
#include "objecthint.h"	// SBO 2.0: object hints
#include "server_menu_shared.h"	// SBO 2.0: server menus (the message name)
#include "gmmode.h"	// SBO 2.0 Game Master mode
#include "round_hooks.h"	// SBO 2.0: Logic_IsPlayerInPlay

// SBO 2.1 (docs/STATE_LOGIC.md "Entity states"): a player is On while in play, and Off while dead, a spectator or the
// Game Master, so they never count for multi_watcher or watcher_count
STATE CBasePlayer::GetState( CBaseEntity *pActivator )
{
	return Logic_IsPlayerInPlay( this ) ? STATE_ON : STATE_OFF;
}
#include "inventory.h"	// SBO 2.0 inventory (item_pickup, player_inventory)
#include "movewith.h"	// SBO 2.0: entity parenting

// #define DUCKFIX

extern DLL_GLOBAL ULONG		g_ulModelIndexPlayer;
extern DLL_GLOBAL BOOL		g_fGameOver;
extern DLL_GLOBAL	BOOL	g_fDrawLines;
int gEvilImpulse101;
int m_iGlow;			// SBO: cloak sprites (CBasePlayer::Cloak)
int m_iSpriteTexture;
int loca;				// SBO: last hit group location (TraceAttack)
extern int m_Mode;
extern cvar_t junior;
extern DLL_GLOBAL int		g_iSkillLevel, gDisplayTitle;
extern DLL_GLOBAL string_t	g_iszChapterTitle;	// world.cpp: worldspawn "chaptertitle"


BOOL gInitHUD = TRUE;

extern void CopyToBodyQue(entvars_t* pev);
extern void respawn(entvars_t *pev, BOOL fCopyCorpse);
extern Vector VecBModelOrigin(entvars_t *pevBModel );
extern int m_SpawnLocate;
extern string_t g_iszSpawnSet;	// maprules.cpp: the named spawn set multispawn made active
extern edict_t *EntSelectSpawnPoint( CBaseEntity *pPlayer );
extern void Spectate_CheckPendingId( CBasePlayer *pPlayer );	// client.cpp
extern void Spectate_MenuConfirmed( CBasePlayer *pPlayer );	// client.cpp
extern void Spectate_MoveAfk( CBasePlayer *pPlayer );	// client.cpp

// the world node graph
extern CGraph	WorldGraph;

#define TRAIN_ACTIVE	0x80 
#define TRAIN_NEW		0xc0
#define TRAIN_OFF		0x00
#define TRAIN_NEUTRAL	0x01
#define TRAIN_SLOW		0x02
#define TRAIN_MEDIUM	0x03
#define TRAIN_FAST		0x04 
#define TRAIN_BACK		0x05

#define	FLASH_DRAIN_TIME	 1.2 //100 units/3 minutes
#define	FLASH_CHARGE_TIME	 0.2 // 100 units/20 seconds  (seconds per unit)

// Global Savedata for player
TYPEDESCRIPTION	CBasePlayer::m_playerSaveData[] = 
{
	DEFINE_FIELD( CBasePlayer, m_flFlashLightTime, FIELD_TIME ),
	DEFINE_FIELD( CBasePlayer, m_iFlashBattery, FIELD_INTEGER ),

	DEFINE_FIELD( CBasePlayer, m_afButtonLast, FIELD_INTEGER ),
	DEFINE_FIELD( CBasePlayer, m_afButtonPressed, FIELD_INTEGER ),
	DEFINE_FIELD( CBasePlayer, m_afButtonReleased, FIELD_INTEGER ),

	DEFINE_ARRAY( CBasePlayer, m_rgItems, FIELD_INTEGER, MAX_ITEMS ),
	DEFINE_FIELD( CBasePlayer, m_afPhysicsFlags, FIELD_INTEGER ),

	DEFINE_FIELD( CBasePlayer, m_flTimeStepSound, FIELD_TIME ),
	DEFINE_FIELD( CBasePlayer, m_flTimeWeaponIdle, FIELD_TIME ),
	DEFINE_FIELD( CBasePlayer, m_flSwimTime, FIELD_TIME ),
	DEFINE_FIELD( CBasePlayer, m_flDuckTime, FIELD_TIME ),
	DEFINE_FIELD( CBasePlayer, m_flWallJumpTime, FIELD_TIME ),

	DEFINE_FIELD( CBasePlayer, m_flSuitUpdate, FIELD_TIME ),
	DEFINE_ARRAY( CBasePlayer, m_rgSuitPlayList, FIELD_INTEGER, CSUITPLAYLIST ),
	DEFINE_FIELD( CBasePlayer, m_iSuitPlayNext, FIELD_INTEGER ),
	DEFINE_ARRAY( CBasePlayer, m_rgiSuitNoRepeat, FIELD_INTEGER, CSUITNOREPEAT ),
	DEFINE_ARRAY( CBasePlayer, m_rgflSuitNoRepeatTime, FIELD_TIME, CSUITNOREPEAT ),
	DEFINE_FIELD( CBasePlayer, m_lastDamageAmount, FIELD_INTEGER ),

	DEFINE_ARRAY( CBasePlayer, m_rgpPlayerItems, FIELD_CLASSPTR, MAX_ITEM_TYPES ),
	DEFINE_FIELD( CBasePlayer, m_pActiveItem, FIELD_CLASSPTR ),
	DEFINE_FIELD( CBasePlayer, m_pLastItem, FIELD_CLASSPTR ),
	
	DEFINE_ARRAY( CBasePlayer, m_rgAmmo, FIELD_INTEGER, MAX_AMMO_SLOTS ),
	DEFINE_FIELD( CBasePlayer, m_idrowndmg, FIELD_INTEGER ),
	DEFINE_FIELD( CBasePlayer, m_idrownrestored, FIELD_INTEGER ),
	DEFINE_FIELD( CBasePlayer, m_tSneaking, FIELD_TIME ),

	DEFINE_FIELD( CBasePlayer, m_iTrain, FIELD_INTEGER ),
	DEFINE_FIELD( CBasePlayer, m_bitsHUDDamage, FIELD_INTEGER ),
	DEFINE_FIELD( CBasePlayer, m_flFallVelocity, FIELD_FLOAT ),
	DEFINE_FIELD( CBasePlayer, m_iTargetVolume, FIELD_INTEGER ),
	DEFINE_FIELD( CBasePlayer, m_iWeaponVolume, FIELD_INTEGER ),
	DEFINE_FIELD( CBasePlayer, m_iExtraSoundTypes, FIELD_INTEGER ),
	DEFINE_FIELD( CBasePlayer, m_iWeaponFlash, FIELD_INTEGER ),
	DEFINE_FIELD( CBasePlayer, m_fLongJump, FIELD_BOOLEAN ),
	DEFINE_FIELD( CBasePlayer, m_fInitHUD, FIELD_BOOLEAN ),
	DEFINE_FIELD( CBasePlayer, m_bChapterTitleShown, FIELD_BOOLEAN ),	// SBO 2.0: once per map
	DEFINE_FIELD( CBasePlayer, m_tbdPrev, FIELD_TIME ),

	DEFINE_FIELD( CBasePlayer, m_pTank, FIELD_EHANDLE ),
	DEFINE_FIELD( CBasePlayer, m_iHideHUD, FIELD_INTEGER ),
	DEFINE_FIELD( CBasePlayer, m_iFOV, FIELD_INTEGER ),
	DEFINE_FIELD( CBasePlayer, m_iWeaponBitsHigh, FIELD_INTEGER ),	// SBO 2.1: weapon ids 32..63 (m_iClientWeaponBitsHigh: resent after ResetHUD)
	
	//DEFINE_FIELD( CBasePlayer, m_fDeadTime, FIELD_FLOAT ), // only used in multiplayer games
	//DEFINE_FIELD( CBasePlayer, m_fGameHUDInitialized, FIELD_INTEGER ), // only used in multiplayer games
	//DEFINE_FIELD( CBasePlayer, m_flStopExtraSoundTime, FIELD_TIME ),
	//DEFINE_FIELD( CBasePlayer, m_fKnownItem, FIELD_INTEGER ), // reset to zero on load
	//DEFINE_FIELD( CBasePlayer, m_iPlayerSound, FIELD_INTEGER ),	// Don't restore, set in Precache()
	DEFINE_FIELD( CBasePlayer, m_SndRoomtype, FIELD_INTEGER ),	// halflife-updated: restored, resent through m_ClientSndRoomtype
	DEFINE_FIELD( CBasePlayer, m_bTriggerFrozen, FIELD_BOOLEAN ),	// SBO 2.0: trigger_playerfreeze
	//DEFINE_FIELD( CBasePlayer, m_SndLast, FIELD_EHANDLE ),	// Don't restore, client needs reset
	//DEFINE_FIELD( CBasePlayer, m_flSndRange, FIELD_FLOAT ),	// Don't restore, client needs reset
	//DEFINE_FIELD( CBasePlayer, m_fNewAmmo, FIELD_INTEGER ), // Don't restore, client needs reset
	//DEFINE_FIELD( CBasePlayer, m_flgeigerRange, FIELD_FLOAT ),	// Don't restore, reset in Precache()
	//DEFINE_FIELD( CBasePlayer, m_flgeigerDelay, FIELD_FLOAT ),	// Don't restore, reset in Precache()
	//DEFINE_FIELD( CBasePlayer, m_igeigerRangePrev, FIELD_FLOAT ),	// Don't restore, reset in Precache()
	//DEFINE_FIELD( CBasePlayer, m_iStepLeft, FIELD_INTEGER ), // Don't need to restore
	//DEFINE_ARRAY( CBasePlayer, m_szTextureName, FIELD_CHARACTER, CBTEXTURENAMEMAX ), // Don't need to restore
	//DEFINE_FIELD( CBasePlayer, m_chTextureType, FIELD_CHARACTER ), // Don't need to restore
	//DEFINE_FIELD( CBasePlayer, m_fNoPlayerSound, FIELD_BOOLEAN ), // Don't need to restore, debug
	//DEFINE_FIELD( CBasePlayer, m_iUpdateTime, FIELD_INTEGER ), // Don't need to restore
	//DEFINE_FIELD( CBasePlayer, m_iClientHealth, FIELD_INTEGER ), // Don't restore, client needs reset
	//DEFINE_FIELD( CBasePlayer, m_iClientBattery, FIELD_INTEGER ), // Don't restore, client needs reset
	//DEFINE_FIELD( CBasePlayer, m_iClientHideHUD, FIELD_INTEGER ), // Don't restore, client needs reset
	//DEFINE_FIELD( CBasePlayer, m_fWeapon, FIELD_BOOLEAN ),  // Don't restore, client needs reset
	//DEFINE_FIELD( CBasePlayer, m_nCustomSprayFrames, FIELD_INTEGER ), // Don't restore, depends on server message after spawning and only matters in multiplayer
	//DEFINE_FIELD( CBasePlayer, m_vecAutoAim, FIELD_VECTOR ), // Don't save/restore - this is recomputed
	//DEFINE_ARRAY( CBasePlayer, m_rgAmmoLast, FIELD_INTEGER, MAX_AMMO_SLOTS ), // Don't need to restore
	//DEFINE_FIELD( CBasePlayer, m_flCloakHurtTime, FIELD_TIME ), // SBO 2.1: Don't need to restore (the cloak, m_iCloak, isn't either)
	//DEFINE_FIELD( CBasePlayer, m_flCloakLastUpdate, FIELD_TIME ), // SBO 2.1: Don't need to restore
	//DEFINE_FIELD( CBasePlayer, m_flCloakStrikeTime, FIELD_TIME ), // SBO 2.3: Don't need to restore
	//DEFINE_FIELD( CBasePlayer, m_fOnTarget, FIELD_BOOLEAN ), // Don't need to restore
	//DEFINE_FIELD( CBasePlayer, m_nCustomSprayFrames, FIELD_INTEGER ), // Don't need to restore
	
};	


int giPrecacheGrunt = 0;
int gmsgShake = 0;
int gmsgFade = 0;
int gmsgSelAmmo = 0;
int gmsgFlashlight = 0;
int gmsgFlashBattery = 0;
int gmsgResetHUD = 0;
int gmsgInitHUD = 0;
int gmsgShowGameTitle = 0;
int gmsgCurWeapon = 0;
int gmsgWeaponsHigh = 0;
int gmsgHealth = 0;
int gmsgDamage = 0;
int gmsgBattery = 0;
int gmsgTrain = 0;
int gmsgLogo = 0;
int gmsgWeaponList = 0;
int gmsgAmmoX = 0;
int gmsgHudText = 0;
int gmsgDeathMsg = 0;
int gmsgScoreInfo = 0;
int gmsgTeamInfo = 0;
int gmsgTeamScore = 0;
int gmsgGameMode = 0;
int gmsgMOTD = 0;
int gmsgServerName = 0;
int gmsgAmmoPickup = 0;
int gmsgWeapPickup = 0;
int gmsgItemPickup = 0;
int gmsgHideWeapon = 0;
int gmsgSetCurWeap = 0;
int gmsgSayText = 0;
int gmsgTextMsg = 0;
int gmsgSetFOV = 0;
int gmsgShowMenu = 0;
int gmsgGeigerRange = 0;
int gmsgSpectator = 0;
int gmsgVGUIMenu = 0;
int gmsgGlowShell = 0;
int gmsgTeamNames = 0;
int gmsgFlammePosition = 0;
int gmsgFumeePosition = 0;
int gmsgPlayerSpawn = 0;
int gmsgStateFumee = 0;
int gmsgStateFlamme = 0;
int gmsgAurora = 0;		// SBO 2.0: env_particle (env_particle.cpp, game_shared/aurora_shared.h)
int gmsgGmMode = 0;		// SBO 2.0: Game Master mode state (gmmode.cpp, game_shared/gm_catalog.h)
int gmsgGmEntry = 0;	// SBO 2.0: a Game Master plugin's card text (gmmode.cpp gm_entry_text, game_shared/gm_catalog.h)
int gmsgGmStatus = 0;	// SBO 2.0: a Game Master's status strip (gmmode.cpp GmUpdateHud, game_shared/gm_catalog.h)
int gmsgGmNotice = 0;	// SBO 2.0: a short GM notice under the crosshair (gmmode.cpp GmMode_Notice, a plugin, game_shared/gm_catalog.h)
int gmsgGmPlayers = 0;
int gmsgGmMonsters = 0;	// SBO 2.0: a Game Master's monsters on the players window's map (gmmode.cpp GmUpdateHud)	// SBO 2.0: the players a Game Master sees (gmmode.cpp GmUpdateHud, game_shared/gm_catalog.h)

int gmsgStatusText = 0;
int gmsgStatusValue = 0; 
int gmsgSboXP = 0;	// chat-vgui2: coop XP for the VGUI2 scoreboard (SboScoreboard_*)
int gmsgRoundStatus = 0;	// SBO 2.0: the loadout menu's round line (RoundStatus_Update, coop.cpp)
int gmsgHeavyLimit = 0;	// SBO 2.0: the loadout menu's heavy weapon team limits (HeavyLimit_Update, coop.cpp)
int gmsgCapability = 0;	// SBO 2.0 (Featureful): the player's suppressed capabilities (UpdateClientData)
int gmsgCheats = 0;	// SBO 2.1: the server's sv_cheats value (UpdateClientData; the in-game editors need 2)
int gmsgServerMenu = 0;	// SBO 2.0: plugins' server menus (server_menu_api.amxx sends it; docs/SERVER_MENUS.md)
int gmsgSboModeInfo = 0;	// SBO 2.0: scoreboard round / frag limit line (SboModeInfo_*, multiplay_gamerules.cpp)
int gmsgRoundTime = 0;	// SBO 2.0: spectator timer (RoundTime_*, multiplay_gamerules.cpp)
int gmsgSpecHealth2 = 0;	// SBO 2.0: spectator target info (Observer_SendTargetInfo, observer.cpp)
int gmsgPlayerAfk = 0;	// SBO 2.0: AFK sign above a player (CBasePlayer::AfkSetMarked)
int gmsgTyping = 0;	// SBO 2.4.2: who is typing in the chat (chat_typing.cpp)
int gmsgSboDeathMsg = 0;	// chat-vgui2: kill feed entries with NPC names (SboKillfeed_*, multiplay_gamerules.cpp)
int gmsgTutorText = 0;	// CS:CZ tutor window, env_tutor (tutor.cpp)
int gmsgTutorPart = 0;
int gmsgTutorClose = 0;
int gmsgMessageBox = 0;	// game_messagebox (game_messagebox.cpp)
int gmsgMsgBoxPart = 0;
int gmsgReceiveW = 0;	// ReGameDLL_CS: CS 1.6 weather (SendWeatherInfo)
int gmsgFog = 0;		// ReGameDLL_CS: env_fog
int gmsgFogZone = 0;	// PROTOTYPE: the env_fogzone list for the client (triggers.cpp FogZone_Send)
int gmsgGameTimer = 0;	// SBO 2.0: game_timer (game_timer.cpp)
int gmsgHudHint = 0;	// SBO 2.3: env_hudhint (env_hudhint.cpp)
int gmsgMirror = 0;		// SBO 2.0: env_mirror (env_mirror.cpp)
int gmsgEntGlow = 0;	// SBO 2.1: env_entity_glow (env_entity_glow.cpp)
int gmsgWaypoint = 0;	// SBO 2.1: info_waypoint (info_waypoint.cpp)
int gmsgObjective = 0;	// SBO 2.0: trigger_objective (trigger_objective.cpp; game_shared/objective_shared.h)
int gmsgOverlay = 0;	// SBO 2.0: env_overlay (env_overlay.cpp; plugins may send it: docs/ENV_OVERLAY.md)
int gmsgColorCorr = 0;	// SBO 2.0: color_correction / color_correction_volume (colorcorrection.cpp)
int gmsgWScreen = 0;	// SBO 2.0: vgui_screen (vgui_screen.cpp)
int gmsgSeqSpeak = 0;	// SBO 2.0: trigger_sequence, a sentence for the clients' sentence player (trigger_sequence.cpp)
int gmsgSetSky = 0;		// SoHL: env_sky (effects.cpp)
int gmsgWorldText = 0;	// SBO 2.0: point_worldtext (point_worldtext.cpp, game_shared/worldtext_shared.h)
int gmsgWorldTextP = 0;
int gmsgMatFile = 0;	// SBO 2.0: the map's materials file (sound.cpp, docs/MATERIALS.md)
int gmsgWaterHit = 0;	// SBO 2.1: water splashes of server-fired bullets (water_hit.cpp)
int gmsgGrassInfo = 0;	// SBO 2.0: CS:CZ Deleted Scenes' grass (sound.cpp, docs/MATERIALS.md)
int gmsgViewModel = 0;	// SBO 2.0: halflife issue #199, the view model's render properties (SetViewModelRender)
int gmsgRenderFade = 0;	// SBO 2.0: env_render fades drawn by the clients (render_fade.cpp)
int gmsgHeadScale = 0;	// SBO 2.0: a player's head scale (head_scale.cpp)
int gmsgKfIcon = 0;	// SBO 2.0: a killfeed icon set by a plugin (killfeed_icons.cpp)
int gmsgInventory = 0;	// SBO 2.0: an inventory item's count (inventory.cpp, game_shared/inventory_shared.h)
int gmsgBreakModel = 0;	// SBO 2.0: break gibs with a model scale (func_break.cpp CBreakable::BreakModel; Featureful's name)
int gmsgLightOrigin = 0;	// SBO 2.0: info_light_origin, a model entity's light point (light_origin.cpp)
int gmsgObjectHint = 0;	// SBO 2.0: object hints, sent to each living player (objecthint.cpp; Featureful's name)
int gmsgKeyedDLight = 0;	// SBO 2.0: env_dlight lights on the clients (env_dlight.cpp)
int gmsgStaticProp = 0;	// SBO 2.0: env_static props drawn by the clients (env_static.cpp)
int gmsgMapMusic = 0;	// SBO 2.0: ambient_music, the track the clients' MP3 player plays (sound.cpp)
int gmsgPlayVideo = 0;	// SBO 2.0: game_playvideo, Aura's full-screen video (maprules.cpp)
int gmsgWeatherVol = 0;	// SBO 2.0: env_rain / env_snow and func_rainvolume / func_snowvolume (triggers.cpp)



void LinkUserMessages( void )
{
	// Already taken care of?
	if ( gmsgSelAmmo )
	{
		return;
	}

	gmsgSelAmmo = REG_USER_MSG("SelAmmo", sizeof(SelAmmo));
	gmsgCurWeapon = REG_USER_MSG("CurWeapon", -1);
	gmsgGeigerRange = REG_USER_MSG("Geiger", 1);
	gmsgFlashlight = REG_USER_MSG("Flashlight", 2);
	gmsgFlashBattery = REG_USER_MSG("FlashBat", 1);
	gmsgHealth = REG_USER_MSG( "Health", 2 );	// halflife-updated (halflife#2149): short, so health > 255 is shown
	gmsgDamage = REG_USER_MSG( "Damage", 12 );
	gmsgBattery = REG_USER_MSG( "Battery", 2);
	gmsgTrain = REG_USER_MSG( "Train", 1);
	gmsgHudText = REG_USER_MSG( "HudText", -1 );
	gmsgSayText = REG_USER_MSG( "SayText", -1 );
	gmsgTextMsg = REG_USER_MSG( "TextMsg", -1 );
	gmsgWeaponList = REG_USER_MSG("WeaponList", -1);
	gmsgResetHUD = REG_USER_MSG("ResetHUD", 1);		// called every respawn
	gmsgInitHUD = REG_USER_MSG("InitHUD", 0 );		// called every time a new player joins the server
	gmsgShowGameTitle = REG_USER_MSG("GameTitle", 1);
	gmsgDeathMsg = REG_USER_MSG( "DeathMsg", -1 );
	gmsgScoreInfo = REG_USER_MSG( "ScoreInfo", 9 );
	gmsgTeamInfo = REG_USER_MSG( "TeamInfo", -1 );  // sets the name of a player's team
	gmsgTeamScore = REG_USER_MSG( "TeamScore", -1 );  // sets the score of a team on the scoreboard
	gmsgGameMode = REG_USER_MSG( "GameMode", 1 );
	gmsgMOTD = REG_USER_MSG( "MOTD", -1 );
	gmsgServerName = REG_USER_MSG( "ServerName", -1 );
	gmsgAmmoPickup = REG_USER_MSG( "AmmoPickup", -1 );	// SBO: 3 bytes (the amount a short); a plugin may still send 2
	gmsgWeapPickup = REG_USER_MSG( "WeapPickup", 1 );
	gmsgWeaponsHigh = REG_USER_MSG( "WeaponsHigh", 4 );	// SBO 2.1 (Half-Life Unified SDK "Weapons"): long m_iWeaponBitsHigh, weapon ids 32..63
	gmsgItemPickup = REG_USER_MSG( "ItemPickup", -1 );
	gmsgHideWeapon = REG_USER_MSG( "HideWeapon", 1 );
	gmsgSetFOV = REG_USER_MSG( "SetFOV", 1 );
	gmsgShowMenu = REG_USER_MSG( "ShowMenu", -1 );
	gmsgShake = REG_USER_MSG("ScreenShake", sizeof(ScreenShake));
	gmsgFade = REG_USER_MSG("ScreenFade", sizeof(ScreenFade));
	gmsgAmmoX = REG_USER_MSG("AmmoX", -1);
	gmsgTeamNames = REG_USER_MSG( "TeamNames", -1 );
	gmsgSpectator = REG_USER_MSG( "Spectator", 2 );
	gmsgVGUIMenu = REG_USER_MSG( "VGUIMenu", 1 );
	gmsgGlowShell = REG_USER_MSG( "GlowShell", 2 );
	gmsgFumeePosition = REG_USER_MSG( "FumeePos", -1 );
	gmsgFlammePosition = REG_USER_MSG( "FlammePos", -1 );

	gmsgStatusText = REG_USER_MSG("StatusText", -1);
	gmsgPlayerSpawn = REG_USER_MSG( "PlayerSpawn", 1 );
	gmsgStateFumee = REG_USER_MSG( "StateFumee", 1 );
	gmsgStateFlamme = REG_USER_MSG( "StateFlamme", 1 );
	gmsgStatusValue = REG_USER_MSG("StatusValue", 3); 
	gmsgSboXP = REG_USER_MSG( "SboXP", 5 );		// chat-vgui2: byte client, long XP (coop scoreboard)
	gmsgRoundStatus = REG_USER_MSG( "RoundStatus", 3 );	// SBO 2.0: byte state, short seconds (the loadout menu's NEXT ROUND IN)
	gmsgCapability = REG_USER_MSG( "Capability", 4 );	// SBO 2.0 (Featureful): long PLAYER_SUPPRESS_* bits
	gmsgCheats = REG_USER_MSG( "Cheats", 1 );	// SBO 2.1: byte sv_cheats (0..255); the engine itself tells clients only 0 or 1
	gmsgHeavyLimit = REG_USER_MSG( "HeavyLimit", 4 );	// SBO 2.0: byte grenade launchers taken, byte max, byte nuclear launchers taken, byte max (the loadout menu's FULL)
	// SBO 2.0: server menus (game_shared/server_menu_shared.h): the game never sends it; registered here so that AMX Mod X
	// plugins can (Metamod only knows the messages the game DLL registers, so a plugin's own RegUserMsg cannot be sent)
	gmsgServerMenu = REG_USER_MSG( SERVERMENU_MSG_NAME, -1 );
	gmsgSboModeInfo = REG_USER_MSG( "SboModeInfo", 5 );	// SBO 2.0: byte type, short value1, short value2 (scoreboard)
	gmsgPlayerAfk = REG_USER_MSG( "PlayerAfk", 2 );	// SBO 2.0: byte client, byte 1 = AFK sign on / 0 = off
	gmsgTyping = REG_USER_MSG( "Typing", 4 );	// SBO 2.4.2: long, bit n - 1 = player n is typing in the chat
	gmsgRoundTime = REG_USER_MSG( "RoundTime", 5 );	// SBO 2.0: long seconds, byte mode (spectator timer; CS's name)
	gmsgSpecHealth2 = REG_USER_MSG( "SpecHealth2", 10 );	// SBO 2.0: byte player, short health, short armor, byte weapon, byte flags, byte BR wins, short view model (CS's name)
	gmsgSboDeathMsg = REG_USER_MSG( "SboDeathMsg", -1 );	// chat-vgui2: NPC kill feed entries (SboKillfeed_*)
	// CS:CZ tutor window (env_tutor; tutor.cpp). TutorPart: the start of a text too long for one TutorText
	// (a message name has at most 11 characters: REG_USER_MSG).
	// CZ's TutorLine / TutorState aren't used.
	gmsgTutorText = REG_USER_MSG( "TutorText", -1 );
	gmsgTutorPart = REG_USER_MSG( "TutorPart", -1 );
	gmsgTutorClose = REG_USER_MSG( "TutorClose", -1 );

	// game_messagebox (game_messagebox.cpp; halflife-featureful's "MessageBox"). MsgBoxPart: the start of a text too
	// long for one MessageBox
	gmsgMessageBox = REG_USER_MSG( "MessageBox", -1 );
	gmsgMsgBoxPart = REG_USER_MSG( "MsgBoxPart", -1 );
	gmsgReceiveW = REG_USER_MSG( "ReceiveW", 1 );	// ReGameDLL_CS (client.cpp): weather type, 0 none, 1 rain, 2 snow
	gmsgWeatherVol = REG_USER_MSG( "WeatherVol", 39 );	// SBO 2.0: a rain / snow, whole-map or volume (triggers.cpp CWeatherBase::Send)
	gmsgFogZone = REG_USER_MSG( "FogZone", 21 );	// PROTOTYPE: byte index, byte flags, 6 coords, 3 bytes color, float density
	gmsgFog = REG_USER_MSG( "Fog", 7 );		// ReGameDLL_CS (client.cpp): env_fog colour (3 bytes) and density (float)
	gmsgGameTimer = REG_USER_MSG( "GameTimer", -1 );	// SBO 2.0: game_timer state (game_timer.cpp SendState)
	gmsgHudHint = REG_USER_MSG( "HudHint", -1 );	// SBO 2.3: env_hudhint (env_hudhint.cpp; featureful's name)
	gmsgMirror = REG_USER_MSG( "Mirror", -1 );	// SBO 2.0: env_mirror state (env_mirror.cpp SendState)
	gmsgEntGlow = REG_USER_MSG( "EntGlow", -1 );	// SBO 2.1: env_entity_glow state (env_entity_glow.cpp SendState)
	gmsgWaypoint = REG_USER_MSG( WAYPOINT_MSG_NAME, -1 );	// SBO 2.1: info_waypoint markers (game_shared/waypoint_shared.h)
	gmsgObjective = REG_USER_MSG( OBJECTIVE_MSG_NAME, -1 );	// SBO 2.0: trigger_objective (game_shared/objective_shared.h)
	gmsgOverlay = REG_USER_MSG( OVERLAY_MSG_NAME, -1 );	// SBO 2.0: env_overlay (game_shared/overlay_shared.h)
	gmsgColorCorr = REG_USER_MSG( COLORCORR_MSG_NAME, -1 );	// SBO 2.0: color correction (game_shared/colorcorrection_shared.h)
	gmsgWScreen = REG_USER_MSG( "WScreen", -1 );	// SBO 2.0: vgui_screen world screens (vgui_screen.cpp)
	gmsgSeqSpeak = REG_USER_MSG( "SeqSpeak", -1 );	// SBO 2.0: one string, a sentence of at most 120 characters (game_shared/sequence_speak.h)
	gmsgMapMusic = REG_USER_MSG( "MapMusic", -1 );	// SBO 2.0: state, serial, path of at most 63 characters (game_shared/map_music_shared.h)
	gmsgKeyedDLight = REG_USER_MSG( "KeyedDLight", -1 );	// SBO 2.0: env_dlight / env_elight, at most 17 bytes (game_shared/dlight_shared.h)
	gmsgStaticProp = REG_USER_MSG( "StaticProp", -1 );	// SBO 2.0: env_static, at most 36 bytes + a model name (game_shared/static_props_shared.h)
	gmsgRenderFade = REG_USER_MSG( "RenderFade", -1 );	// SBO 2.0: env_render fade, at most 31 bytes (game_shared/render_fade_shared.h)
	gmsgHeadScale = REG_USER_MSG( "HeadScale", 3 );	// SBO 2.0: player index, head scale (game_shared/head_scale_shared.h)
	gmsgPlayVideo = REG_USER_MSG( "PlayVideo", -1 );	// SBO 2.0: two names in video/, at most 116 bytes (game_shared/video_shared.h)
	gmsgLightOrigin = REG_USER_MSG( "LightOrigin", 10 );	// SBO 2.0: info_light_origin (game_shared/light_origin_shared.h)
	gmsgObjectHint = REG_USER_MSG( "ObjectHint", -1 );	// SBO 2.0: object hint, at most 84 bytes (game_shared/objecthint_shared.h)
	gmsgSetSky = REG_USER_MSG( "SetSky", 16 );	// SoHL 1.8 (LRC, AJH): env_sky mode, sky camera (3 coords), scale; SBO 2.1: the sky room's fog (color, density, skybox fog)
	gmsgMatFile = REG_USER_MSG( "MatFile", -1 );	// SBO 2.0: string, the map's materials file ("" none), < 64 bytes
	gmsgWaterHit = REG_USER_MSG( "WaterHit", -1 );	// SBO 2.1: byte count (at most MAT_WATERHIT_MAX), count x (3 coords, byte player hit)
	gmsgGrassInfo = REG_USER_MSG( "GrassInfo", -1 );	// CS:CZ DS: string sprite, 3 coords, long density
	gmsgAurora = REG_USER_MSG( "Aurora", -1 );	// SBO 2.0: env_particle, func_particlevolume state, at most 92 bytes (game_shared/aurora_shared.h)
	// SBO 2.0: point_worldtext: a text's state, and the pieces of a long text before it (game_shared/worldtext_shared.h)
	gmsgWorldText = REG_USER_MSG( "WorldText", -1 );
	gmsgWorldTextP = REG_USER_MSG( "WorldTextP", -1 );
	// SBO 2.0: ValveSoftware/halflife issue #199 (Arkshine): byte rendermode, renderfx, r, g, b, renderamt, skin, body;
	// no data: back to the view model's own (SetViewModelRender, docs/VIEWMODEL.md). Variable size: XDM sends 7 bytes.
	gmsgViewModel = REG_USER_MSG( "ViewModel", -1 );
	gmsgBreakModel = REG_USER_MSG( "BreakModel", -1 );	// SBO 2.0: TE_BREAKMODEL's fields + short scale * 100 (Featureful 0a0160c4)
	gmsgKfIcon = REG_USER_MSG( "KfIcon", -1 );	// SBO 2.0: a killfeed icon, at most 98 bytes (game_shared/killfeed_icons_shared.h)
	gmsgInventory = REG_USER_MSG( INVENTORY_MSG_NAME, -1 );	// SBO 2.0: an inventory item, at most 67 bytes (game_shared/inventory_shared.h)

	gmsgGmMode = REG_USER_MSG( "GmMode", -1 );	// SBO 2.0: byte state, byte event, byte entry, string label (game_shared/gm_catalog.h)
	gmsgGmEntry = REG_USER_MSG( "GmEntry", -1 );	// SBO 2.0: byte entry, byte variant + 1, byte slot, short seconds, string text (game_shared/gm_catalog.h)
	gmsgGmStatus = REG_USER_MSG( "GmStatus", 23 );	// SBO 2.0: game_shared/gm_catalog.h
	gmsgGmPlayers = REG_USER_MSG( "GmPlayers", -1 );	// SBO 2.0: byte part, byte rows, rows x 15 bytes (game_shared/gm_catalog.h)
	gmsgGmNotice = REG_USER_MSG( "GmNotice", -1 );
	gmsgGmMonsters = REG_USER_MSG( "GmMonsters", -1 );	// SBO 2.0: byte part, byte rows, rows x 11 bytes (game_shared/gm_catalog.h)	// SBO 2.0: string text, a short GM notice line (game_shared/gm_catalog.h)

}

LINK_ENTITY_TO_CLASS( player, CBasePlayer );

//=========================================================
// SBO 2.0: "ViewModel" message (ValveSoftware/halflife issue #199, Arkshine's proposal; the client: cl_dll/view.cpp
// V_MsgFunc_ViewModel; docs/VIEWMODEL.md). The view model's render properties for this player, kept until changed or
// reset: a respawn or a weapon switch keeps them, a new map or connection starts without. Sent to the player now and
// with every HUD (re)initialisation (UpdateClientData: fullupdate, demo recording), and by
// Observer_CheckViewModelRender to the spectators watching the player in first person. Every value 0 is a reset
// (the client reads it so too). Plugins can send the message themselves (the client keeps the last one, whoever sent
// it); this is the game's own way, which also reaches the spectators.
//=========================================================
static int s_iViewModelRenderSerial = 0;	// for m_iViewModelRenderSerial: unique over all players

void CBasePlayer::SetViewModelRender( int iRenderMode, int iRenderFx, int r, int g, int b, int iRenderAmt, int iSkin, int iBody )
{
	const int rgValues[8] = { iRenderMode, iRenderFx, r, g, b, iRenderAmt, iSkin, iBody };

	m_bViewModelRender = FALSE;

	for ( int i = 0; i < 8; i++ )
	{
		m_rgViewModelRender[i] = (byte)( rgValues[i] < 0 ? 0 : ( rgValues[i] > 255 ? 255 : rgValues[i] ) );

		if ( m_rgViewModelRender[i] )
			m_bViewModelRender = TRUE;
	}

	m_iViewModelRenderSerial = ++s_iViewModelRenderSerial;

	// while a spectator sees the watched player's state, its own goes out when that ends
	if ( !m_iViewModelRenderFrom )
		SendViewModelRender( this );
}

void CBasePlayer::ResetViewModelRender( void )
{
	SetViewModelRender( 0, 0, 0, 0, 0, 0, 0, 0 );
}

void CBasePlayer::SendViewModelRender( CBasePlayer *pFrom )
{
	MESSAGE_BEGIN( MSG_ONE, gmsgViewModel, NULL, pev );
	if ( pFrom && pFrom->m_bViewModelRender )
	{
		for ( int i = 0; i < 8; i++ )
			WRITE_BYTE( pFrom->m_rgViewModelRender[i] );
	}
	MESSAGE_END();
}

void CBasePlayer::ShowMenu( int bitsValidSlots, int nDisplayTime, BOOL fNeedMore, char *pszText )
{
	MESSAGE_BEGIN( MSG_ONE, gmsgShowMenu, NULL, pev );
		WRITE_SHORT( bitsValidSlots );
		WRITE_CHAR( nDisplayTime );
		WRITE_BYTE( fNeedMore );
		WRITE_STRING( pszText );
	MESSAGE_END();
}

void ShowVGUI( CBasePlayer *pPlayer, int iMenu )
{
	// SBO 2.0 GM mode: no game window over a Game Master but the GM intro / help (19), as the GM mode plugin
	// (message_vgui_menu: every VGUIMenu blocked while in GM mode)
	if ( pPlayer->m_bGameMaster && iMenu != 19 )
		return;

	MESSAGE_BEGIN( MSG_ONE, gmsgVGUIMenu, NULL, pPlayer->pev );
		WRITE_BYTE( iMenu );
	MESSAGE_END();
}



void CBasePlayer :: Pain( void )
{
	float	flRndSound;//sound randomizer

	flRndSound = RANDOM_FLOAT ( 0 , 1 ); 
	
	if ( flRndSound <= 0.33 )
		EMIT_SOUND(ENT(pev), CHAN_VOICE, "player/pl_pain5.wav", 1, ATTN_NORM);
	else if ( flRndSound <= 0.66 )	
		EMIT_SOUND(ENT(pev), CHAN_VOICE, "player/pl_pain6.wav", 1, ATTN_NORM);
	else
		EMIT_SOUND(ENT(pev), CHAN_VOICE, "player/pl_pain7.wav", 1, ATTN_NORM);
}

/* 
 *
 */
Vector VecVelocityForDamage(float flDamage)
{
	Vector vec(RANDOM_FLOAT(-100,100), RANDOM_FLOAT(-100,100), RANDOM_FLOAT(200,300));

	if (flDamage > -50)
		vec = vec * 0.7;
	else if (flDamage > -200)
		vec = vec * 2;
	else
		vec = vec * 10;
	
	return vec;
}

#if 0 /*
static void ThrowGib(entvars_t *pev, char *szGibModel, float flDamage)
{
	edict_t *pentNew = CREATE_ENTITY();
	entvars_t *pevNew = VARS(pentNew);

	pevNew->origin = pev->origin;
	SET_MODEL(ENT(pevNew), szGibModel);
	UTIL_SetSize(pevNew, g_vecZero, g_vecZero);

	pevNew->velocity		= VecVelocityForDamage(flDamage);
	pevNew->movetype		= MOVETYPE_BOUNCE;
	pevNew->solid			= SOLID_NOT;
	pevNew->avelocity.x		= RANDOM_FLOAT(0,600);
	pevNew->avelocity.y		= RANDOM_FLOAT(0,600);
	pevNew->avelocity.z		= RANDOM_FLOAT(0,600);
	CHANGE_METHOD(ENT(pevNew), em_think, SUB_Remove);
	pevNew->ltime		= gpGlobals->time;
	pevNew->nextthink	= gpGlobals->time + RANDOM_FLOAT(10,20);
	pevNew->frame		= 0;
	pevNew->flags		= 0;
}
	
	
static void ThrowHead(entvars_t *pev, char *szGibModel, floatflDamage)
{
	SET_MODEL(ENT(pev), szGibModel);
	pev->frame			= 0;
	pev->nextthink		= -1;
	pev->movetype		= MOVETYPE_BOUNCE;
	pev->takedamage		= DAMAGE_NO;
	pev->solid			= SOLID_NOT;
	pev->view_ofs		= Vector(0,0,8);
	UTIL_SetSize(pev, Vector(-16,-16,0), Vector(16,16,56));
	pev->velocity		= VecVelocityForDamage(flDamage);
	pev->avelocity		= RANDOM_FLOAT(-1,1) * Vector(0,600,0);
	pev->origin.z -= 24;
	ClearBits(pev->flags, FL_ONGROUND);
}


*/ 
#endif

// HL25: a player let go of the controls of pTrain (func_tracktrain or func_vehicle)
static void ReleaseVehicleDriver( CBaseEntity *pTrain, CBasePlayer *pPlayer )
{
	if ( pTrain && pTrain->Classify() == CLASS_VEHICLE )
		( (CFuncVehicle *)pTrain )->ReleaseDriver( pPlayer );
}

// SBO 2.0: the player lets go of everything it controls: a func_tank (halflife-updated, halflife #2594) and the
// controls of a func_tracktrain / func_vehicle. For players who stop playing without PreThink / PlayerUse noticing:
// PreThink returns for the dying and for observers before its train code, so PFLAG_ONTRAIN, FL_ONTRAIN (pm_shared
// zeroes the move commands: a spectator couldn't roam), the train HUD and the vehicle's driver stayed. The train or
// vehicle itself is left as it is, as when a player steps off the controls: a func_tracktrain keeps its speed, a
// func_vehicle slows down by itself.
void CBasePlayer::ReleaseControls( void )
{
	if ( m_pTank != NULL )
	{
		m_pTank->Use( this, this, USE_OFF, 0 );
		m_pTank = NULL;
	}

	if ( m_afPhysicsFlags & PFLAG_ONTRAIN )
	{
		m_afPhysicsFlags &= ~PFLAG_ONTRAIN;
		ReleaseVehicleDriver( CBaseEntity::Instance( pev->groundentity ), this );	// HL25
	}
	ClearBits( pev->flags, FL_ONTRAIN );

	// the Train message with 0 hides the HUD (UpdateClientData). Always: Precache keeps m_iTrain for the next spawn
	// (halflife #3064), and without TRAIN_ACTIVE (controls taken, never moved) PreThink didn't clear it either
	m_iTrain = TRAIN_NEW|TRAIN_OFF;
}

// SBO 2.0: the player's view goes back to the player. A trigger_camera gives the view back only to a living player
// (CTriggerCamera::FollowTarget), so a player who died or started observing while a camera had the view kept
// watching it: the death camera and the spectator modes move the player, and the client still drew the camera's
// view. ReGameDLL_CS resets the view in CHalfLifeMultiplay::PlayerKilled; here it is done for every game mode and
// for players who start observing alive. The camera itself runs to its end and fires its targets as before.
void CBasePlayer::ResetViewEntity( void )
{
	m_hViewEntity = NULL;
	SET_VIEW( edict(), edict() );
}

int TrainSpeed(int iSpeed, int iMax)
{
	float fSpeed, fMax;
	int iRet = 0;

	fMax = (float)iMax;
	fSpeed = iSpeed;

	fSpeed = fSpeed/fMax;

	if (iSpeed < 0)
		iRet = TRAIN_BACK;
	else if (iSpeed == 0)
		iRet = TRAIN_NEUTRAL;
	else if (fSpeed < 0.33)
		iRet = TRAIN_SLOW;
	else if (fSpeed < 0.66)
		iRet = TRAIN_MEDIUM;
	else
		iRet = TRAIN_FAST;

	return iRet;
}

void CBasePlayer :: DeathSound( void )
{
	// water death sounds
	if (pev->waterlevel == 3)
	{
		// player/h2odeath.wav is not precached: emitting it plays nothing and the engine prints
		// "SV_BuildSoundMsg: player/h2odeath.wav not precached", so no sound is emitted here
		// EMIT_SOUND(ENT(pev), CHAN_VOICE, "player/h2odeath.wav", 1, ATTN_NONE);
		return;
	}

	// temporarily using pain sounds for death sounds
	switch (RANDOM_LONG(1,5)) 
	{
	case 1: 
		EMIT_SOUND(ENT(pev), CHAN_VOICE, "player/pl_pain5.wav", 1, ATTN_NORM);
		break;
	case 2: 
		EMIT_SOUND(ENT(pev), CHAN_VOICE, "player/pl_pain6.wav", 1, ATTN_NORM);
		break;
	case 3: 
		EMIT_SOUND(ENT(pev), CHAN_VOICE, "player/pl_pain7.wav", 1, ATTN_NORM);
		break;
	}

	// play one of the suit death alarms
	EMIT_GROUPNAME_SUIT(ENT(pev), "HEV_DEAD");
}

// override takehealth
// bitsDamageType indicates type of damage healed. 

int CBasePlayer :: TakeHealth( float flHealth, int bitsDamageType )
{
	return CBaseMonster :: TakeHealth (flHealth, bitsDamageType);

}

Vector CBasePlayer :: GetGunPosition( )
{
//	UTIL_MakeVectors(pev->v_angle);
//	m_HackedGunPos = pev->view_ofs;
	Vector origin;
	
	origin = pev->origin + pev->view_ofs;

	return origin;
}

//=========================================================
// TraceAttack
//=========================================================
void CBasePlayer :: TraceAttack( entvars_t *pevAttacker, float flDamage, Vector vecDir, TraceResult *ptr, int bitsDamageType)
{
	// SBO 2.0: a bullet (DMG_BULLET: FireBullets / FireBulletsPlayer) does nothing at all to a player in godmode:
	// no hit messages for the victim or the shooter, no blood, and no damage call (see TakeDamage). Returns before
	// 'loca' is set, which the next TakeDamage would otherwise use. Every other damage type is handled as before.
	if ( FBitSet( pev->flags, FL_GODMODE ) && ( bitsDamageType & DMG_BULLET ) )
		return;

	// SBO 2.0 (Featureful): trigger_camera "Player Invulnerable": no blood, no hit (see TakeDamage)
	if ( CameraWithFlag( SF_CAMERA_PLAYER_INVULNERABLE ) )
		return;

	if ( pev->takedamage )
	{
		m_LastHitGroup = ptr->iHitgroup;

		loca = 0;

		switch ( ptr->iHitgroup )
		{
		case HITGROUP_GENERIC:
			break;
		case HITGROUP_HEAD:
			loca = 1;
			if ( junior.value == 1 )
				flDamage *= 2;
			else
				flDamage *= 10;
			SboHitMessage( this, SBO_HITMSG_HEAD, "My fucking head" );	// chat-vgui2: throttled
			if ( !strcmp( STRING(pevAttacker->classname), "player" ) )
				ClientPrint( pevAttacker, HUD_PRINTCENTER, "Head Shot !!!\n" );
			break;
		case HITGROUP_CHEST:
			loca = 2;
			if ( junior.value != 1 )
				flDamage *= 2;
			SboHitMessage( this, SBO_HITMSG_CHEST, "My chest !!!\n" );
			break;
		case HITGROUP_STOMACH:
			loca = 3;
			if ( junior.value != 1 )
				flDamage *= 3;
			SboHitMessage( this, SBO_HITMSG_STOMACH, "Arg !!! my stomach !!\n" );
			break;
		case HITGROUP_LEFTARM:
		case HITGROUP_RIGHTARM:
			loca = 4;
			SboHitMessage( this, SBO_HITMSG_ARM, "This is my arm fucker !\n" );
			break;
		case HITGROUP_LEFTLEG:
		case HITGROUP_RIGHTLEG:
			loca = 5;
			if ( FBitSet( pev->flags, FL_GODMODE ) )
			{
				// SBO 2.0: godmode keeps the legs (CBaseMonster::TakeDamage refuses the damage itself)
			}
			else if ( m_Mode == 3 )
			{
				if ( m_iSboMaxSpeed >= 130 )	// SBO: hl.dll keeps 'cmp 0x82; jl' (not > 129)
				{
					m_iSboMaxSpeed -= 20;
					pev->fov = m_iFOV = 0;	// SBO 2.0: the player's own FOV (default_fov), not 90
					g_engfuncs.pfnSetClientMaxspeed( ENT(pev), m_iSboMaxSpeed );
				}
			}
			else
			{
				m_iSboMaxSpeed = 110;
				pev->fov = m_iFOV = 0;	// SBO 2.0: the player's own FOV (default_fov), not 90
				g_engfuncs.pfnSetClientMaxspeed( ENT(pev), m_iSboMaxSpeed );
			}
			SboHitMessage( this, SBO_HITMSG_LEG, "Oh no my leg !\n" );
			flDamage /= 2;
			break;
		default:
			break;
		}

		SpawnBlood(ptr->vecEndPos, BloodColor(), flDamage);// a little surface blood.
		TraceBleed( flDamage, vecDir, ptr, bitsDamageType );
		AddMultiDamage( pevAttacker, this, flDamage, bitsDamageType );
	}
}

/*
	Take some damage.  
	NOTE: each call to TakeDamage with bitsDamageType set to a time-based damage
	type will cause the damage time countdown to be reset.  Thus the ongoing effects of poison, radiation
	etc are implemented with subsequent calls to TakeDamage using DMG_GENERIC.
*/

#define ARMOR_RATIO	 0.5	// Armor Takes 80% of the damage
#define ARMOR_BONUS  0.6	// Each Point of Armor is work 1/x points of health

int CBasePlayer :: TakeDamage( entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int bitsDamageType )
{
	// have suit diagnose the problem - ie: report damage type
	int bitsDamage = bitsDamageType;
	int ffound = TRUE;
	int fmajor;
	int fcritical;
	int fTookDamage;
	int ftrivial;
	float flRatio;
	float flBonus;
	float flHealthPrev = pev->health;

	// Already dead
	if ( !IsAlive() )
		return 0;
	// go take the damage first

	// SBO 2.0: bullet damage is refused up front in godmode, before the shooter's critical-shot messages, the
	// armor drain and its messages, the pain sound, the HUD damage indicator (pev->dmg_take) and the view punch
	// below. Other damage types still run through all of it and are refused in CBaseMonster::TakeDamage (HL SDK).
	if ( FBitSet( pev->flags, FL_GODMODE ) && ( bitsDamageType & DMG_BULLET ) )
		return 0;

	// SBO 2.0 (Featureful): no damage at all while a trigger_camera with "Player Invulnerable" has the view
	if ( CameraWithFlag( SF_CAMERA_PLAYER_INVULNERABLE ) )
		return 0;

	
	CBaseEntity *pAttacker = CBaseEntity::Instance(pevAttacker);

	// SBO: random critical / weak hits
	int iShot = RANDOM_LONG( 1, 100 );	// SBO 2.0: whole numbers 1-100, each 1 in 100 (1.38: RANDOM_FLOAT truncated, 100 never came up)
#ifdef SBO_TEST_COMMANDS
	if ( Test_ShotLuckOff() )	// test builds only: test_shotluck 0, an exact hit (the draw above still happens)
		iShot = 50;
#endif

	if ( iShot == 1 )
	{
		flDamage *= 2;
		if ( !strcmp( STRING(pevAttacker->classname), "player" ) )
			ClientPrint( pevAttacker, HUD_PRINTCENTER, "PERFECT SHOT\n" );
	}
	else if ( iShot == 2 )
	{
		flDamage *= 1.5;
		if ( !strcmp( STRING(pevAttacker->classname), "player" ) )
			ClientPrint( pevAttacker, HUD_PRINTCENTER, "CRITICAL SHOT\n" );
	}
	else if ( iShot == 99 )
	{
		flDamage /= 2;
		if ( !strcmp( STRING(pevAttacker->classname), "player" ) )
			ClientPrint( pevAttacker, HUD_PRINTCENTER, "FAIL SHOT\n" );
	}
	else if ( iShot == 100 )
	{
		flDamage /= 4;
		if ( !strcmp( STRING(pevAttacker->classname), "player" ) )
			ClientPrint( pevAttacker, HUD_PRINTCENTER, "VERY BAD SHOT\n" );
	}

	if ( !strcmp( STRING(pevAttacker->classname), "player" ) )
	{
		if ( GetClassPtr((CBasePlayer *)pevAttacker)->m_bTargeting == 1 )
			flDamage *= 2;
	}

	if ( m_iSpawnProtectTime > gpGlobals->time )
		flDamage = 0;

	if ( m_iSboDeployFlag == 1 )
		flDamage /= 2;

	pAttacker = CBaseEntity::Instance(pevAttacker);

	if ( !g_pGameRules->FPlayerCanTakeDamage( this, pAttacker ) )
	{
		// Refuse the damage
		return 0;
	}

	// keep track of amount of damage last sustained
	m_lastDamageAmount = flDamage;

	// SBO: armor types. loca is the hit group TraceAttack recorded: 1 head, 2 chest, 3 stomach, 4 arms, 5 legs.
	// The player models have no back hit group: the chest (Spine2/Spine3/Neck) and stomach (Pelvis/Spine1)
	// hitboxes cover the back as well, so "torso, stomach and back" is loca 2 and 3.
	const float flArmorBefore = pev->armorvalue;	// SBO 2.0 cheat_infinitearmor: given back after the switch

	switch ( m_iArmorType )
	{
	case 1:
		// SBO 2.0: Cyber Torso Armor protects the torso, stomach and back, as its description (#SBO_Item_torso)
		// says. 1.38 tested the chest only (loca 2), so stomach hits went through without armor.
		if ( loca == 2 || loca == 3 )
		{
			EMIT_SOUND(ENT(pev), CHAN_ITEM, "weapons/ric7.wav", 1, ATTN_NORM);
			loca = 0;

			if (pev->armorvalue && !(bitsDamageType & (DMG_FALL | DMG_DROWN)) )
			{
				float flNew = flDamage * 0.5f;
				float flArmor;

				flArmor = (flDamage - flNew) / 0.6;

				if (flArmor > pev->armorvalue)
					pev->armorvalue = 0;
				else
					pev->armorvalue -= flArmor;

				int iSave = RANDOM_FLOAT( 1, 10 );
				if ( iSave == 5 )
				{
					flDamage = 1;
					ClientPrint( pev, HUD_PRINTCENTER, "Your armor saved your life\n" );
				}
				else
					flDamage = flNew;
			}
		}
		break;

	case 2:
		// SBO 2.0: Cyber Torso and Skull Armor protects the torso, stomach, back and head, as its description
		// (#SBO_Item_skull) says. 1.38 tested the chest and head only (loca 2, 1), so stomach hits went through.
		if ( loca == 2 || loca == 3 || loca == 1 )
		{
			if ( loca == 1 )
			{
				int iSkull = RANDOM_FLOAT( 1, 20 );
				if ( iSkull == 10 )
				{
					flDamage = 1;
					ClientPrint( pev, HUD_PRINTCENTER, "Your cyber skull saved your life\n" );
				}
			}

			EMIT_SOUND(ENT(pev), CHAN_ITEM, "weapons/ric7.wav", 1, ATTN_NORM);
			loca = 0;

			if (pev->armorvalue && !(bitsDamageType & (DMG_FALL | DMG_DROWN)) )
			{
				// SBO 2.0: absorbs 70%, as #SBO_Item_skull says (1.38: flDamage / 3, 67% absorbed)
				float flNew = flDamage * 0.3f;
				float flArmor;

				flArmor = (flDamage - flNew) * 2.0;

				if (flArmor > pev->armorvalue)
					pev->armorvalue = 0;
				else
					pev->armorvalue -= flArmor;

				int iSave = RANDOM_FLOAT( 1, 10 );
				if ( iSave == 5 )
				{
					flDamage = 1;
					ClientPrint( pev, HUD_PRINTCENTER, "Your armor saved your life\n" );
				}
				else
					flDamage = flNew;
			}
		}
		break;

	case 3:
		if ( loca == 2 || loca == 3 || loca == 4 || loca == 5 )	// hl.dll: four compares (egcs makes a range test)
		{
			EMIT_SOUND(ENT(pev), CHAN_ITEM, "weapons/ric7.wav", 1, ATTN_NORM);
			loca = 0;

			if (pev->armorvalue && !(bitsDamageType & (DMG_FALL | DMG_DROWN)) )
			{
				// SBO 2.0: absorbs 60%, as #SBO_Item_skin says (1.38: flDamage / 2.3, 57% absorbed)
				float flNew = flDamage * 0.4f;
				float flArmor;

				flArmor = (flDamage - flNew) / 0.6;

				if (flArmor > pev->armorvalue)
					pev->armorvalue = 0;
				else
					pev->armorvalue -= flArmor;

				int iSave = RANDOM_FLOAT( 1, 10 );
				if ( iSave == 5 )
				{
					flDamage = 1;
					ClientPrint( pev, HUD_PRINTCENTER, "Your armor saved your life\n" );
				}
				else
					flDamage = flNew;
			}
		}
		break;

	default:
		loca = 0;
		// SBO: no flBonus/flRatio setup at the top (its 0.6f/0.5f pool constants would come first in .rodata);
		// flRatio is set here (placement guessed: anywhere after the iShot block gives the same bytes)
		flRatio = ARMOR_RATIO;

		// Already dead
		if ( !IsAlive() )
			return 0;
		// go take the damage first

		pAttacker = CBaseEntity::Instance(pevAttacker);

		if ( !g_pGameRules->FPlayerCanTakeDamage( this, pAttacker ) )
		{
			// Refuse the damage
			return 0;
		}

		// keep track of amount of damage last sustained
		m_lastDamageAmount = flDamage;

		// Armor. 
		if (pev->armorvalue && !(bitsDamageType & (DMG_FALL | DMG_DROWN)) )// armor doesn't protect against fall or drown damage!
		{
			float flNew = flDamage * flRatio;

			float flArmor;

			flArmor = (flDamage - flNew) * ARMOR_BONUS;

			// Does this use more armor than we have?
			if (flArmor > pev->armorvalue)
			{
				flArmor = pev->armorvalue;
				flArmor *= (1/ARMOR_BONUS);
				flNew = flDamage - flArmor;
				pev->armorvalue = 0;
			}
			else
				pev->armorvalue -= flArmor;
			
			flDamage = flNew;
		}
		break;
	}

	// SBO 2.0 cheat_infinitearmor (Half-Life Unified SDK, cheat_commands.cpp): the armor absorbed its part of the
	// damage above and isn't used up
	if ( m_bCheatInfiniteArmor )
		pev->armorvalue = flArmorBefore;

	// this cast to INT is critical!!! If a player ends up with 0.5 health, the engine will get that
	// as an int (zero) and think the player is dead! (this will incite a clientside screentilt, etc)
	fTookDamage = CBaseMonster::TakeDamage(pevInflictor, pevAttacker, (int)flDamage, bitsDamageType);

	// SBO 2.1: a hit shows a cloaked player for a moment (CloakUpdate)
	if ( fTookDamage && m_iCloak == 1 )
		m_flCloakHurtTime = gpGlobals->time + CLOAK_HURT_TIME;

	// reset damage time countdown for each type of time based damage player just sustained

	{
		for (int i = 0; i < CDMG_TIMEBASED; i++)
			if (bitsDamageType & (DMG_PARALYZE << i))
				m_rgbTimeBasedDamage[i] = 0;
	}

	// tell director about it
	MESSAGE_BEGIN( MSG_SPEC, SVC_DIRECTOR );
		WRITE_BYTE ( 9 );	// command length in bytes
		WRITE_BYTE ( DRC_CMD_EVENT );	// take damage event
		WRITE_SHORT( ENTINDEX(this->edict()) );	// index number of primary entity
		WRITE_SHORT( ENTINDEX(ENT(pevInflictor)) );	// index number of secondary entity
		WRITE_LONG( 5 );   // eventflags (priority and flags)
	MESSAGE_END();


	// how bad is it, doc?

	ftrivial = (pev->health > 75 || m_lastDamageAmount < 5);
	fmajor = (m_lastDamageAmount > 25);
	fcritical = (pev->health < 30);

	// handle all bits set in this damage message,
	// let the suit give player the diagnosis

	// UNDONE: add sounds for types of damage sustained (ie: burn, shock, slash )

	// UNDONE: still need to record damage and heal messages for the following types

		// DMG_BURN	
		// DMG_FREEZE
		// DMG_BLAST
		// DMG_SHOCK

	m_bitsDamageType |= bitsDamage; // Save this so we can report it to the client
	m_bitsHUDDamage = -1;  // make sure the damage bits get resent

	while (fTookDamage && (!ftrivial || (bitsDamage & DMG_TIMEBASED)) && ffound && bitsDamage)
	{
		ffound = FALSE;

		if (bitsDamage & DMG_CLUB)
		{
			if (fmajor)
				SetSuitUpdate("!HEV_DMG4", FALSE, SUIT_NEXT_IN_30SEC);	// minor fracture
			bitsDamage &= ~DMG_CLUB;
			ffound = TRUE;
		}
		if (bitsDamage & (DMG_FALL | DMG_CRUSH))
		{
			if (fmajor)
				SetSuitUpdate("!HEV_DMG5", FALSE, SUIT_NEXT_IN_30SEC);	// major fracture
			else
				SetSuitUpdate("!HEV_DMG4", FALSE, SUIT_NEXT_IN_30SEC);	// minor fracture
	
			bitsDamage &= ~(DMG_FALL | DMG_CRUSH);
			ffound = TRUE;
		}
		
		if (bitsDamage & DMG_BULLET)
		{
			if (m_lastDamageAmount > 5)
				SetSuitUpdate("!HEV_DMG6", FALSE, SUIT_NEXT_IN_30SEC);	// blood loss detected
			//else
			//	SetSuitUpdate("!HEV_DMG0", FALSE, SUIT_NEXT_IN_30SEC);	// minor laceration
			
			bitsDamage &= ~DMG_BULLET;
			ffound = TRUE;
		}

		if (bitsDamage & DMG_SLASH)
		{
			if (fmajor)
				SetSuitUpdate("!HEV_DMG1", FALSE, SUIT_NEXT_IN_30SEC);	// major laceration
			else
				SetSuitUpdate("!HEV_DMG0", FALSE, SUIT_NEXT_IN_30SEC);	// minor laceration

			bitsDamage &= ~DMG_SLASH;
			ffound = TRUE;
		}
		
		if (bitsDamage & DMG_SONIC)
		{
			if (fmajor)
				SetSuitUpdate("!HEV_DMG2", FALSE, SUIT_NEXT_IN_1MIN);	// internal bleeding
			bitsDamage &= ~DMG_SONIC;
			ffound = TRUE;
		}

		if (bitsDamage & (DMG_POISON | DMG_PARALYZE))
		{
			SetSuitUpdate("!HEV_DMG3", FALSE, SUIT_NEXT_IN_1MIN);	// blood toxins detected
			bitsDamage &= ~(DMG_POISON | DMG_PARALYZE);
			ffound = TRUE;
		}

		if (bitsDamage & DMG_ACID)
		{
			SetSuitUpdate("!HEV_DET1", FALSE, SUIT_NEXT_IN_1MIN);	// hazardous chemicals detected
			bitsDamage &= ~DMG_ACID;
			ffound = TRUE;
		}

		if (bitsDamage & DMG_NERVEGAS)
		{
			SetSuitUpdate("!HEV_DET0", FALSE, SUIT_NEXT_IN_1MIN);	// biohazard detected
			bitsDamage &= ~DMG_NERVEGAS;
			ffound = TRUE;
		}

		if (bitsDamage & DMG_RADIATION)
		{
			SetSuitUpdate("!HEV_DET2", FALSE, SUIT_NEXT_IN_1MIN);	// radiation detected
			bitsDamage &= ~DMG_RADIATION;
			ffound = TRUE;
		}
		if (bitsDamage & DMG_SHOCK)
		{
			bitsDamage &= ~DMG_SHOCK;
			ffound = TRUE;
		}
	}

	pev->punchangle.x = -2;

	if (fTookDamage && !ftrivial && fmajor && flHealthPrev >= 75) 
	{
		// first time we take major damage...
		// turn automedic on if not on
		SetSuitUpdate("!HEV_MED1", FALSE, SUIT_NEXT_IN_30MIN);	// automedic on

		// give morphine shot if not given recently
		SetSuitUpdate("!HEV_HEAL7", FALSE, SUIT_NEXT_IN_30MIN);	// morphine shot
	}
	
	if (fTookDamage && !ftrivial && fcritical && flHealthPrev < 75)
	{

		// already took major damage, now it's critical...
		if (pev->health < 6)
			SetSuitUpdate("!HEV_HLTH3", FALSE, SUIT_NEXT_IN_10MIN);	// near death
		else if (pev->health < 20)
			SetSuitUpdate("!HEV_HLTH2", FALSE, SUIT_NEXT_IN_10MIN);	// health critical
	
		// give critical health warnings
		if (!RANDOM_LONG(0,3) && flHealthPrev < 50)
			SetSuitUpdate("!HEV_DMG7", FALSE, SUIT_NEXT_IN_5MIN); //seek medical attention
	}

	// if we're taking time based damage, warn about its continuing effects
	if (fTookDamage && (bitsDamageType & DMG_TIMEBASED) && flHealthPrev < 75)
		{
			if (flHealthPrev < 50)
			{
				if (!RANDOM_LONG(0,3))
					SetSuitUpdate("!HEV_DMG7", FALSE, SUIT_NEXT_IN_5MIN); //seek medical attention
			}
			else
				SetSuitUpdate("!HEV_HLTH1", FALSE, SUIT_NEXT_IN_10MIN);	// health dropping
		}

	return fTookDamage;
}

//=========================================================
// PackDeadPlayerItems - call this when a player dies to
// pack up the appropriate weapons and ammo items, and to
// destroy anything that shouldn't be packed.
//
// This is pretty brute force :(
//=========================================================
void CBasePlayer::PackDeadPlayerItems( void )
{
	int iWeaponRules;
	int iAmmoRules;
	int i;
	// halflife-updated (halflife #3030): was [ 20 ], SBO has more weapons than that (stack overflow in BR)
	CBasePlayerWeapon *rgpPackWeapons[ MAX_WEAPONS ];
	int iPackAmmo[ MAX_AMMO_SLOTS + 1];
	int iPW = 0;// index into packweapons array
	int iPA = 0;// index into packammo array

	memset(rgpPackWeapons, NULL, sizeof(rgpPackWeapons) );
	memset(iPackAmmo, -1, sizeof(iPackAmmo) );

	// get the game rules 
	iWeaponRules = g_pGameRules->DeadPlayerWeapons( this );
 	iAmmoRules = g_pGameRules->DeadPlayerAmmo( this );

	if ( iWeaponRules == GR_PLR_DROP_GUN_NO && iAmmoRules == GR_PLR_DROP_AMMO_NO )
	{
		// nothing to pack. Remove the weapons and return. Don't call create on the box!
		RemoveAllItems( TRUE );
		return;
	}

// go through all of the weapons and make a list of the ones to pack
	for ( i = 0 ; i < MAX_ITEM_TYPES ; i++ )
	{
		if ( m_rgpPlayerItems[ i ] )
		{
			// there's a weapon here. Should I pack it?
			CBasePlayerItem *pPlayerItem = m_rgpPlayerItems[ i ];

			while ( pPlayerItem )
			{
				switch( iWeaponRules )
				{
				case GR_PLR_DROP_GUN_ACTIVE:
					if ( m_pActiveItem && pPlayerItem == m_pActiveItem && iPW < MAX_WEAPONS - 1 )
					{
						// this is the active item. Pack it.
						rgpPackWeapons[ iPW++ ] = (CBasePlayerWeapon *)pPlayerItem;
					}
					break;

				case GR_PLR_DROP_GUN_ALL:
					if ( iPW < MAX_WEAPONS - 1 )	// keep a NULL terminator
						rgpPackWeapons[ iPW++ ] = (CBasePlayerWeapon *)pPlayerItem;
					break;

				default:
					break;
				}

				pPlayerItem = pPlayerItem->m_pNext;
			}
		}
	}

// now go through ammo and make a list of which types to pack.
	if ( iAmmoRules != GR_PLR_DROP_AMMO_NO )
	{
		for ( i = 0 ; i < MAX_AMMO_SLOTS ; i++ )
		{
			if ( m_rgAmmo[ i ] > 0 )
			{
				// player has some ammo of this type.
				switch ( iAmmoRules )
				{
				case GR_PLR_DROP_AMMO_ALL:
					iPackAmmo[ iPA++ ] = i;
					break;

				case GR_PLR_DROP_AMMO_ACTIVE:
					if ( m_pActiveItem && i == m_pActiveItem->PrimaryAmmoIndex() ) 
					{
						// this is the primary ammo type for the active weapon
						iPackAmmo[ iPA++ ] = i;
					}
					else if ( m_pActiveItem && i == m_pActiveItem->SecondaryAmmoIndex() ) 
					{
						// this is the secondary ammo type for the active weapon
						iPackAmmo[ iPA++ ] = i;
					}
					break;

				default:
					break;
				}
			}
		}
	}

	// SBO 2.0: a weapon that would be in the box without a single shot is not packed: its clip is empty and none
	// of its ammo goes into the box (the BR rules pack every weapon but only the active weapon's ammo; a player who
	// had shot everything left a box with a weapon nobody could fire). Weapons without ammo (melee) are packed.
	if ( iPW > 0 )
	{
		int iKept = 0;

		for ( i = 0 ; i < iPW ; i++ )
		{
			CBasePlayerWeapon *pWeapon = rgpPackWeapons[ i ];
			int iAmmo1 = pWeapon->PrimaryAmmoIndex();
			int iAmmo2 = pWeapon->SecondaryAmmoIndex();
			BOOL bUsable = ( iAmmo1 < 0 && iAmmo2 < 0 ) || pWeapon->m_iClip > 0;

			for ( int j = 0 ; !bUsable && j < iPA ; j++ )
			{
				if ( iPackAmmo[ j ] == iAmmo1 || iPackAmmo[ j ] == iAmmo2 )
					bUsable = TRUE;
			}

			if ( bUsable )
				rgpPackWeapons[ iKept++ ] = pWeapon;
		}

		for ( i = iKept ; i < iPW ; i++ )
			rgpPackWeapons[ i ] = NULL;

		iPW = iKept;
	}

	// SBO 2.0: nothing to pack (no weapon chosen by the rules and no ammo for it, e.g. the co-op / BR / bounty rules
	// with an empty active weapon): no box. An empty weaponbox was an edict for 120 seconds per death.
	if ( iPW == 0 && iPA == 0 )
	{
		RemoveAllItems( TRUE );
		return;
	}

// create a box to pack the stuff into.
	CWeaponBox *pWeaponBox
 = (CWeaponBox *)CBaseEntity::Create( "weaponbox", pev->origin, pev->angles, edict() );

	pWeaponBox->pev->angles.x = 0;// don't let weaponbox tilt.
	pWeaponBox->pev->angles.z = 0;

	pWeaponBox->SetThink( &CWeaponBox::Kill );
	pWeaponBox->pev->nextthink = gpGlobals->time + 120;

// back these two lists up to their first elements
	iPA = 0;
	iPW = 0;

// pack the ammo
	while ( iPackAmmo[ iPA ] != -1 )
	{
		pWeaponBox->PackAmmo( MAKE_STRING( CBasePlayerItem::AmmoInfoArray[ iPackAmmo[ iPA ] ].pszName ), m_rgAmmo[ iPackAmmo[ iPA ] ] );
		iPA++;
	}

// now pack all of the items in the lists
	while ( rgpPackWeapons[ iPW ] )
	{
		// weapon unhooked from the player. Pack it into der box.
		pWeaponBox->PackWeapon( rgpPackWeapons[ iPW ] );

		iPW++;
	}

	pWeaponBox->pev->velocity = pev->velocity * 1.2;// weaponbox has player's velocity, then some.

	RemoveAllItems( TRUE );// now strip off everything that wasn't handled by the code above.
}

void CBasePlayer::RemoveAllItems( BOOL removeSuit )
{
	Inventory_Strip( this );	// SBO 2.0 inventory: every strip sends his items back to their placed spots

	if (m_pActiveItem)
	{
		ResetAutoaim( );
		m_pActiveItem->Holster( );
		m_pActiveItem = NULL;
	}

	m_pLastItem = NULL;

	// halflife-updated (halflife #2594): stop controlling a func_tank when stripped
	if ( m_pTank != NULL )
	{
		m_pTank->Use( this, this, USE_OFF, 0 );
		m_pTank = NULL;
	}

	int i;
	CBasePlayerItem *pPendingItem;
	for (i = 0; i < MAX_ITEM_TYPES; i++)
	{
		m_pActiveItem = m_rgpPlayerItems[i];
		while (m_pActiveItem)
		{
			pPendingItem = m_pActiveItem->m_pNext; 
			m_pActiveItem->Drop( );
			m_pActiveItem = pPendingItem;
		}
		m_rgpPlayerItems[i] = NULL;
	}
	m_pActiveItem = NULL;

	pev->viewmodel		= 0;
	pev->weaponmodel	= 0;
	
	if ( removeSuit )
		pev->weapons = 0;
	else
		pev->weapons &= ~WEAPON_ALLWEAPONS;
	m_iWeaponBitsHigh = 0;	// SBO 2.1: weapon ids 32..63

	for ( i = 0; i < MAX_AMMO_SLOTS;i++)
		m_rgAmmo[i] = 0;

	// SBO 2.0: a strip of a living player (player_weaponstrip, a round reset, a plugin) ends a sniper rifle's zoom
	// and its slowdown, as the next weapon's Deploy (DefaultDeploy) does on a switch; UpdateClientData below sends
	// the FOV. The dead and observers are left to Killed / StartObserver.
	if ( IsAlive() && !IsObserver() && !( m_afPhysicsFlags & PFLAG_OBSERVER ) )
	{
		pev->fov = m_iFOV = 0;
		g_engfuncs.pfnSetClientMaxspeed( ENT(pev), m_iSboMaxSpeed );
	}

	UpdateClientData();
	// send Selected Weapon Message to our client
	MESSAGE_BEGIN( MSG_ONE, gmsgCurWeapon, NULL, pev );
		WRITE_BYTE(0);
		WRITE_BYTE(0);
		WRITE_BYTE(0);
	MESSAGE_END();
}

/*
 * GLOBALS ASSUMED SET:  g_ulModelIndexPlayer
 *
 * ENTITY_METHOD(PlayerDie)
 */
entvars_t *g_pevLastInflictor;  // Set in combat.cpp.  Used to pass the damage inflictor for death messages.
								// Better solution:  Add as parameter to all Killed() functions.

void CBasePlayer::Killed( entvars_t *pevAttacker, int iGib )
{
	CSound *pSound;

	Inventory_PlayerKilled( this );	// SBO 2.0 inventory: his items drop where he died (before any strip)

	// Holster weapon immediately, to allow it to cleanup
	if ( m_pActiveItem )
		m_pActiveItem->Holster( );

	// HL25 (CHalfLifeMultiplay::PlayerKilled): a func_vehicle's kill goes to its driver (the vehicle stays the
	// inflictor, so the death notice reads "vehicle"). Done here so every SBO game mode's PlayerKilled gets it.
	CBaseEntity *pVehicle = CBaseEntity::Instance( pevAttacker );
	if ( pVehicle && pVehicle->Classify() == CLASS_VEHICLE )
	{
		CBasePlayer *pDriver = ( (CFuncVehicle *)pVehicle )->GetDriver();
		if ( pDriver )
			pevAttacker = pDriver->pev;
	}

	g_pGameRules->PlayerKilled( this, pevAttacker, g_pevLastInflictor );

	SboScoreboard_Update( this );	// chat-vgui2: scoreboard category (dead)

	ReleaseControls();	// func_tank, train / vehicle controls and the train HUD
	ResetViewEntity();	// a trigger_camera's view (ReGameDLL_CS); FL_FROZEN from the camera is cleared below

	// this client isn't going to be thinking for a while, so reset the sound until they respawn

	pSound = CSoundEnt::SoundPointerForIndex( CSoundEnt::ClientSoundIndex( edict() ) );
	{
		if ( pSound )
		{
			pSound->Reset();
		}
	}

	SetAnimation( PLAYER_DIE );
	
	m_iRespawnFrames = 0;

	pev->modelindex = g_ulModelIndexPlayer;    // don't use eyes

	pev->deadflag		= DEAD_DYING;
	pev->movetype		= MOVETYPE_TOSS;
	ClearBits( pev->flags, FL_ONGROUND );
	if (pev->velocity.z < 10)
		pev->velocity.z += RANDOM_FLOAT(0,300);

	// clear out the suit message cache so we don't keep chattering
	SetSuitUpdate(NULL, FALSE, 0);

	// send "health" update message to zero
	m_iClientHealth = 0;
	MESSAGE_BEGIN( MSG_ONE, gmsgHealth, NULL, pev );
		WRITE_SHORT( m_iClientHealth );
	MESSAGE_END();

	// Tell Ammo Hud that the player is dead
	MESSAGE_BEGIN( MSG_ONE, gmsgCurWeapon, NULL, pev );
		WRITE_BYTE(0);
		WRITE_BYTE(0XFF);
		WRITE_BYTE(0xFF);
	MESSAGE_END();

	// reset FOV
	pev->fov = m_iFOV = m_iClientFOV = 0;

	MESSAGE_BEGIN( MSG_ONE, gmsgSetFOV, NULL, pev );
		WRITE_BYTE(0);
	MESSAGE_END();


	// UNDONE: Put this in, but add FFADE_PERMANENT and make fade time 8.8 instead of 4.12
	// UTIL_ScreenFade( edict(), Vector(128,0,0), 6, 15, 255, FFADE_OUT | FFADE_MODULATE );

	// SBO: drop the cloak, before the gib check so a gibbed player loses it too
	if ( m_iCloak == 1 )
		Cloak();
	else
		m_iCloak = 0;

	if ( ( pev->health < -40 && iGib != GIB_NEVER ) || iGib == GIB_ALWAYS )
	{
		pev->solid			= SOLID_NOT;
		GibMonster();	// This clears pev->model
		pev->effects |= EF_NODRAW;
		return;
	}

	DeathSound();
	FlashlightTurnOff();

	// SBO: drop the cybereye
	if ( m_iCybereye == 1 )
		Cybereye();
	else
		m_iCybereye = 0;

	pev->renderamt = 255;
	pev->renderfx = kRenderFxNone;
	pev->rendermode = kRenderNormal;
	
	pev->angles.x = 0;
	pev->angles.z = 0;

	SetThink(&CBasePlayer::PlayerDeathThink);
	pev->nextthink = gpGlobals->time + 0.1;
}


// Set the activity based on an event or current state
void CBasePlayer::SetAnimation( PLAYER_ANIM playerAnim )
{
	int animDesired;
	float speed;
	char szAnim[64];

	speed = pev->velocity.Length2D();

	if (pev->flags & FL_FROZEN)
	{
		speed = 0;
		playerAnim = PLAYER_IDLE;
	}

	switch (playerAnim) 
	{
	case PLAYER_JUMP:
		m_IdealActivity = ACT_HOP;
		break;
	
	case PLAYER_SUPERJUMP:
		m_IdealActivity = ACT_LEAP;
		break;
	
	case PLAYER_DIE:
		m_IdealActivity = ACT_DIESIMPLE;
		m_IdealActivity = GetDeathActivity( );
		break;

	case PLAYER_ATTACK1:	
		switch( m_Activity )
		{
		case ACT_HOVER:
		case ACT_SWIM:
		case ACT_HOP:
		case ACT_LEAP:
		case ACT_DIESIMPLE:
			m_IdealActivity = m_Activity;
			break;
		default:
			m_IdealActivity = ACT_RANGE_ATTACK1;
			break;
		}
		break;
	case PLAYER_IDLE:
	case PLAYER_WALK:
		// SBO 2.0 (Featureful a5565b68): swimming first, so a jump into deep water ends in the swim animation
		if ( pev->waterlevel > 1 )
		{
			if ( speed == 0 )
				m_IdealActivity = ACT_HOVER;
			else
				m_IdealActivity = ACT_SWIM;
		}
		else if ( !FBitSet( pev->flags, FL_ONGROUND ) && (m_Activity == ACT_HOP || m_Activity == ACT_LEAP) )	// Still jumping
		{
			m_IdealActivity = m_Activity;
		}
		else
		{
			m_IdealActivity = ACT_WALK;
		}
		break;
	}

	switch (m_IdealActivity)
	{
	case ACT_HOVER:
	case ACT_LEAP:
	case ACT_SWIM:
	case ACT_HOP:
	case ACT_DIESIMPLE:
	default:
		if ( m_Activity == m_IdealActivity)
			return;
		m_Activity = m_IdealActivity;

		animDesired = LookupActivity( m_Activity );
		// Already using the desired animation?
		if (pev->sequence == animDesired)
			return;

		pev->gaitsequence = 0;
		pev->sequence		= animDesired;
		pev->frame			= 0;
		ResetSequenceInfo( );
		return;

	case ACT_RANGE_ATTACK1:
		if ( FBitSet( pev->flags, FL_DUCKING ) )	// crouching
			strcpy( szAnim, "crouch_shoot_" );
		else
			strcpy( szAnim, "ref_shoot_" );
		strcat( szAnim, m_szAnimExtention );
		animDesired = LookupSequence( szAnim );
		if (animDesired == -1)
			animDesired = 0;

		if ( pev->sequence != animDesired || !m_fSequenceLoops )
		{
			pev->frame = 0;
		}

		if (!m_fSequenceLoops)
		{
			pev->effects |= EF_NOINTERP;
		}

		m_Activity = m_IdealActivity;

		pev->sequence		= animDesired;
		ResetSequenceInfo( );
		break;

	case ACT_WALK:
		if (m_Activity != ACT_RANGE_ATTACK1 || m_fSequenceFinished)
		{
			if ( FBitSet( pev->flags, FL_DUCKING ) )	// crouching
				strcpy( szAnim, "crouch_aim_" );
			else
				strcpy( szAnim, "ref_aim_" );
			strcat( szAnim, m_szAnimExtention );
			animDesired = LookupSequence( szAnim );
			if (animDesired == -1)
				animDesired = 0;
			m_Activity = ACT_WALK;
		}
		else
		{
			animDesired = pev->sequence;
		}
	}

	if ( FBitSet( pev->flags, FL_DUCKING ) )
	{
		if ( speed == 0)
		{
			pev->gaitsequence	= LookupActivity( ACT_CROUCHIDLE );
			// pev->gaitsequence	= LookupActivity( ACT_CROUCH );
		}
		else
		{
			pev->gaitsequence	= LookupActivity( ACT_CROUCH );
		}
	}
	else if ( speed > 220 )
	{
		pev->gaitsequence	= LookupActivity( ACT_RUN );
	}
	else if (speed > 0)
	{
		pev->gaitsequence	= LookupActivity( ACT_WALK );
	}
	else
	{
		// pev->gaitsequence	= LookupActivity( ACT_WALK );
		pev->gaitsequence	= LookupSequence( "deep_idle" );
	}


	// Already using the desired animation?
	if (pev->sequence == animDesired)
		return;

	//ALERT( at_console, "Set animation to %d\n", animDesired );
	// Reset to first frame of desired animation
	pev->sequence		= animDesired;
	pev->frame			= 0;
	ResetSequenceInfo( );
}

/*
===========
TabulateAmmo
This function is used to find and store 
all the ammo we have into the ammo vars.
============
*/
void CBasePlayer::TabulateAmmo()
{
	ammo_rockets = AmmoInventory( GetAmmoIndex( "rockets" ) );
}


/*
===========
WaterMove
============
*/
#define AIRTIME	12		// lung full of air lasts this many seconds

void CBasePlayer::WaterMove()
{
	int air;

	if (pev->movetype == MOVETYPE_NOCLIP)
		return;

	if (pev->health < 0)
		return;

	// waterlevel 0 - not in water
	// waterlevel 1 - feet in water
	// waterlevel 2 - waist in water
	// waterlevel 3 - head in water

	if (pev->waterlevel != 3) 
	{
		// not underwater
		
		// play 'up for air' sound
		if (pev->air_finished < gpGlobals->time)
			EMIT_SOUND(ENT(pev), CHAN_VOICE, "player/pl_wade1.wav", 1, ATTN_NORM);
		else if (pev->air_finished < gpGlobals->time + 9)
			EMIT_SOUND(ENT(pev), CHAN_VOICE, "player/pl_wade2.wav", 1, ATTN_NORM);

		pev->air_finished = gpGlobals->time + AIRTIME;
		pev->dmg = 2;

		// if we took drowning damage, give it back slowly
		if (m_idrowndmg > m_idrownrestored)
		{
			// set drowning damage bit.  hack - dmg_drownrecover actually
			// makes the time based damage code 'give back' health over time.
			// make sure counter is cleared so we start count correctly.
			
			// NOTE: this actually causes the count to continue restarting
			// until all drowning damage is healed.

			m_bitsDamageType |= DMG_DROWNRECOVER;
			m_bitsDamageType &= ~DMG_DROWN;
			m_rgbTimeBasedDamage[itbd_DrownRecover] = 0;
		}

	}
	else
	{	// fully under water
		// stop restoring damage while underwater
		m_bitsDamageType &= ~DMG_DROWNRECOVER;
		m_rgbTimeBasedDamage[itbd_DrownRecover] = 0;

		// SBO 2.0 cheat_infiniteair (Half-Life Unified SDK, cheat_commands.cpp): the air never runs out (HLU skips the
		// drowning; refilling it also keeps the gasp sounds and the HUD's air as for a fresh breath)
		if ( m_bCheatInfiniteAir )
			pev->air_finished = gpGlobals->time + AIRTIME;

		if (pev->air_finished < gpGlobals->time)		// drown!
		{
			if (pev->pain_finished < gpGlobals->time)
			{
				// take drowning damage
				pev->dmg += 1;
				if (pev->dmg > 5)
					pev->dmg = 5;
				const float oldHealth = pev->health;
				TakeDamage(VARS(eoNullEntity), VARS(eoNullEntity), pev->dmg, DMG_DROWN);
				pev->pain_finished = gpGlobals->time + 1;
				
				// track drowning damage, give it back when
				// player finally takes a breath

				// halflife-updated: Account for god mode, the unkillable flag, potential damage mitigation
				// and gaining health from drowning to avoid counting damage not actually taken.
				const float drownDamageTaken = max( 0.f, (float)floor( oldHealth - pev->health ) );
				m_idrowndmg += drownDamageTaken;
			} 
		}
		else
		{
			m_bitsDamageType &= ~DMG_DROWN;
		}
	}

	if (!pev->waterlevel)
	{
		if (FBitSet(pev->flags, FL_INWATER))
		{       
			ClearBits(pev->flags, FL_INWATER);
		}
		return;
	}
	
	// make bubbles

	// halflife-updated (halflife #3110): only when fully under water (no breathing sounds in shallow water)
	if (pev->waterlevel == 3)
	{
		air = (int)(pev->air_finished - gpGlobals->time);
		if (!RANDOM_LONG(0,0x1f) && RANDOM_LONG(0,AIRTIME-1) >= air)
		{
			switch (RANDOM_LONG(0,3))
			{
			case 0:	EMIT_SOUND(ENT(pev), CHAN_BODY, "player/pl_swim1.wav", 0.8, ATTN_NORM); break;
			case 1:	EMIT_SOUND(ENT(pev), CHAN_BODY, "player/pl_swim2.wav", 0.8, ATTN_NORM); break;
			case 2:	EMIT_SOUND(ENT(pev), CHAN_BODY, "player/pl_swim3.wav", 0.8, ATTN_NORM); break;
			case 3:	EMIT_SOUND(ENT(pev), CHAN_BODY, "player/pl_swim4.wav", 0.8, ATTN_NORM); break;
			}
		}
	}

	if (pev->watertype == CONTENT_LAVA)		// do damage
	{
		if (pev->dmgtime < gpGlobals->time)
			TakeDamage(VARS(eoNullEntity), VARS(eoNullEntity), 10 * pev->waterlevel, DMG_BURN);
	}
	else if (pev->watertype == CONTENT_SLIME)		// do damage
	{
		pev->dmgtime = gpGlobals->time + 1;
		TakeDamage(VARS(eoNullEntity), VARS(eoNullEntity), 4 * pev->waterlevel, DMG_ACID);
	}
	
	if (!FBitSet(pev->flags, FL_INWATER))
	{
		SetBits(pev->flags, FL_INWATER);
		pev->dmgtime = 0;
	}
}


// TRUE if the player is attached to a ladder
BOOL CBasePlayer::IsOnLadder( void )
{ 
	return ( pev->movetype == MOVETYPE_FLY );
}

void CBasePlayer::PlayerDeathThink(void)
{
	float flForward;

	if (FBitSet(pev->flags, FL_ONGROUND))
	{
		flForward = pev->velocity.Length() - 20;
		if (flForward <= 0)
			pev->velocity = g_vecZero;
		else    
			pev->velocity = flForward * pev->velocity.Normalize();
	}

	if ( HasWeapons() )
	{
		// we drop the guns here because weapons that have an area effect and can kill their user
		// will sometimes crash coming back from CBasePlayer::Killed() if they kill their owner because the
		// player class sometimes is freed. It's safer to manipulate the weapons once we know
		// we aren't calling into any of their code anymore through the player pointer.
		PackDeadPlayerItems();
	}


	if (pev->modelindex && (!m_fSequenceFinished) && (pev->deadflag == DEAD_DYING))
	{
		StudioFrameAdvance( );

		m_iRespawnFrames++;				// Note, these aren't necessarily real "frames", so behavior is dependent on # of client movement commands
		if ( m_iRespawnFrames < 120 )   // Animations should be no longer than this
			return;
	}

	// once we're done animating our death and we're on the ground, we want to set movetype to None so our dead body won't do collisions and stuff anymore
	// this prevents a bug where the dead body would go to a player's head if he walked over it while the dead player was clicking their button to respawn
	if ( pev->movetype != MOVETYPE_NONE && FBitSet(pev->flags, FL_ONGROUND) )
		pev->movetype = MOVETYPE_NONE;

	if (pev->deadflag == DEAD_DYING)
		pev->deadflag = DEAD_DEAD;
	
	StopAnimation();

	pev->effects |= EF_NOINTERP;
	pev->framerate = 0.0;

	BOOL fAnyButtonDown = (pev->button & ~IN_SCORE );
	
	// wait for all buttons released
	if (pev->deadflag == DEAD_DEAD)
	{
		if (fAnyButtonDown)
			return;

		if ( g_pGameRules->FPlayerCanRespawn( this ) )
		{
			m_fDeadTime = gpGlobals->time;
			pev->deadflag = DEAD_RESPAWNABLE;
		}
		
		return;
	}

// if the player has been dead for one second longer than allowed by forcerespawn, 
// forcerespawn isn't on. Send the player off to an intermission camera until they 
// choose to respawn.
	if ( g_pGameRules->IsMultiplayer() && ( gpGlobals->time > (m_fDeadTime + 6) ) && !(m_afPhysicsFlags & PFLAG_OBSERVER) )
	{
		// go to dead camera. 
		StartDeathCam();
	}
	
// wait for any button down,  or mp_forcerespawn is set and the respawn time is up
	if (!fAnyButtonDown 
		&& !( g_pGameRules->IsMultiplayer() && forcerespawn.value > 0 && (gpGlobals->time > (m_fDeadTime + 5))) )
		return;

	pev->button = 0;
	m_iRespawnFrames = 0;

	//ALERT(at_console, "Respawn\n");

	respawn(pev, !(m_afPhysicsFlags & PFLAG_OBSERVER) );// don't copy a corpse if we're in deathcam.
	pev->nextthink = -1;
}

//=========================================================
// StartDeathCam - find an intermission spot and send the
// player off into observer mode
//=========================================================
void CBasePlayer::StartDeathCam( void )
{
	edict_t *pSpot, *pNewSpot;
	int iRand;

	if ( pev->view_ofs == g_vecZero )
	{
		// don't accept subsequent attempts to StartDeathCam()
		return;
	}

	pSpot = FIND_ENTITY_BY_CLASSNAME( NULL, "info_intermission");	

	if ( !FNullEnt( pSpot ) )
	{
		// at least one intermission spot in the world.
		iRand = RANDOM_LONG( 0, 3 );

		while ( iRand > 0 )
		{
			pNewSpot = FIND_ENTITY_BY_CLASSNAME( pSpot, "info_intermission");
			
			if ( pNewSpot )
			{
				pSpot = pNewSpot;
			}

			iRand--;
		}

		CopyToBodyQue( pev );
		StartObserver( pSpot->v.origin, pSpot->v.v_angle );
	}
	else
	{
		// no intermission spot. Push them up in the air, looking down at their corpse
		TraceResult tr;
		CopyToBodyQue( pev );
		UTIL_TraceLine( pev->origin, pev->origin + Vector( 0, 0, 128 ), ignore_monsters, edict(), &tr );
		StartObserver( tr.vecEndPos, UTIL_VecToAngles( tr.vecEndPos - pev->origin  ) );
		return;
	}
}

// 
// PlayerUse - handles USE keypress
//
#define	PLAYER_SEARCH_RADIUS	(float)64

void CBasePlayer::PlayerUse ( void )
{
	// Was use pressed or released?
	if ( ! ((pev->button | m_afButtonPressed | m_afButtonReleased) & IN_USE) )
		return;

	// SBO 2.0 (Featureful player_capabilities): "Use" off, +use does nothing
	if ( m_iSuppressedCaps & PLAYER_SUPPRESS_USE )
		return;

	// Hit Use on a train?
	if ( m_afButtonPressed & IN_USE )
	{
		// SBO 2.0 (Featureful): +use ends a trigger_camera with "Stop by player input" = USE input
		CBaseEntity *pCamera = CameraWithFlag( SF_CAMERA_STOP_BY_PLAYER_INPUT_USE );
		if ( pCamera )
		{
			pCamera->Use( this, this, USE_OFF, 0 );
			return;
		}

		if ( m_pTank != NULL )
		{
			// Stop controlling the tank
			// TODO: Send HUD Update
			m_pTank->Use( this, this, USE_OFF, 0 );
			m_pTank = NULL;
			return;
		}
		else
		{
			if ( m_afPhysicsFlags & PFLAG_ONTRAIN )
			{
				m_afPhysicsFlags &= ~PFLAG_ONTRAIN;
				m_iTrain = TRAIN_NEW|TRAIN_OFF;
				ReleaseVehicleDriver( CBaseEntity::Instance( pev->groundentity ), this );	// HL25
				return;
			}
			else
			{	// Start controlling the train!
				CBaseEntity *pTrain = CBaseEntity::Instance( pev->groundentity );

				if ( pTrain && !(pev->button & IN_JUMP) && FBitSet(pev->flags, FL_ONGROUND) && (pTrain->ObjectCaps() & FCAP_DIRECTIONAL_USE) && pTrain->OnControls(pev) )
				{
					m_afPhysicsFlags |= PFLAG_ONTRAIN;
					m_iTrain = TrainSpeed(pTrain->pev->speed, pTrain->pev->impulse);
					m_iTrain |= TRAIN_NEW;
					if ( pTrain->Classify() == CLASS_VEHICLE )
					{
						// HL25: func_vehicle
						// SBO 2.0 (Featureful): the vehicle's "ignition_sound" (pev->noise3, precached by it)
						EMIT_SOUND( ENT(pev), CHAN_ITEM, FStringNull( pTrain->pev->noise3 ) ? "plats/vehicle_ignition.wav" : STRING( pTrain->pev->noise3 ), 0.8, ATTN_NORM);
						( (CFuncVehicle *)pTrain )->SetDriver( this );
					}
					else
						EMIT_SOUND( ENT(pev), CHAN_ITEM, "plats/train_use1.wav", 0.8, ATTN_NORM);
					return;
				}
			}
		}
	}

	CBaseEntity *pObject = NULL;
	CBaseEntity *pClosest = NULL;
	Vector		vecLOS;
	float flMaxDot = VIEW_FIELD_NARROW;
	float flDot;

	UTIL_MakeVectors ( pev->v_angle );// so we know which way we are facing
	
	// SBO 2.0 (Featureful 48177020 / ddb36e06 / 49f7d337, doors' and buttons' "directuse" 1): an object that may only be
	// used directly is found by a trace along the view, as Featureful. Featureful takes any usable object the trace
	// hits first; SBO takes only such an object from it, so every other object is still picked as in Half-Life
	{
		TraceResult trDirect;
		UTIL_TraceLine( pev->origin + pev->view_ofs, pev->origin + pev->view_ofs + gpGlobals->v_forward * PLAYER_SEARCH_RADIUS, dont_ignore_monsters, ENT(pev), &trDirect );
		CBaseEntity *pDirect = trDirect.pHit ? CBaseEntity::Instance( trDirect.pHit ) : NULL;
		if ( pDirect && ( pDirect->ObjectCaps() & (FCAP_IMPULSE_USE | FCAP_CONTINUOUS_USE | FCAP_ONOFF_USE) ) && ( pDirect->ObjectCaps() & FCAP_ONLYDIRECT_USE ) )
			pClosest = pDirect;
	}
	BOOL fDirectUse = pClosest != NULL;

	while ( !fDirectUse && (pObject = UTIL_FindEntityInSphere( pObject, pev->origin, PLAYER_SEARCH_RADIUS )) != NULL)
	{

		// SBO 2.0 (Featureful 48177020 / ddb36e06): "direct use only" objects only by the look above; "not through
		// walls" ones only with nothing between the player's eyes and their center
		int iSphereCaps = pObject->ObjectCaps();
		if ( ( iSphereCaps & (FCAP_IMPULSE_USE | FCAP_CONTINUOUS_USE | FCAP_ONOFF_USE) ) && !( iSphereCaps & FCAP_ONLYDIRECT_USE ) )
		{
			// !!!PERFORMANCE- should this check be done on a per case basis AFTER we've determined that
			// this object is actually usable? This dot is being done for every object within PLAYER_SEARCH_RADIUS
			// when player hits the use key. How many objects can be in that area, anyway? (sjb)
			vecLOS = (VecBModelOrigin( pObject->pev ) - (pev->origin + pev->view_ofs));
			
			// This essentially moves the origin of the target to the corner nearest the player to test to see 
			// if it's "hull" is in the view cone
			vecLOS = UTIL_ClampVectorToBox( vecLOS, pObject->pev->size * 0.5 );

			if ( iSphereCaps & FCAP_ONLYVISIBLE_USE )
			{
				TraceResult trVisible;
				UTIL_TraceLine( pev->origin + pev->view_ofs, pObject->Center(), dont_ignore_monsters, ENT(pev), &trVisible );
				if ( trVisible.flFraction < 1.0 && trVisible.pHit != pObject->edict() )
					continue;
			}

			
			flDot = DotProduct (vecLOS , gpGlobals->v_forward);
			if (flDot > flMaxDot )
			{// only if the item is in front of the user
				pClosest = pObject;
				flMaxDot = flDot;
//				ALERT( at_console, "%s : %f\n", STRING( pObject->pev->classname ), flDot );
			}
//			ALERT( at_console, "%s : %f\n", STRING( pObject->pev->classname ), flDot );
		}
	}
	pObject = pClosest;

	// Found an object
	if (pObject )
	{
		//!!!UNDONE: traceline here to prevent USEing buttons through walls			
		int caps = pObject->ObjectCaps();

		if ( m_afButtonPressed & IN_USE )
			EMIT_SOUND( ENT(pev), CHAN_ITEM, "common/wpn_select.wav", 0.4, ATTN_NORM);

		if ( ( (pev->button & IN_USE) && (caps & FCAP_CONTINUOUS_USE) ) ||
			 ( (m_afButtonPressed & IN_USE) && (caps & (FCAP_IMPULSE_USE|FCAP_ONOFF_USE)) ) )
		{
			if ( caps & FCAP_CONTINUOUS_USE )
				m_afPhysicsFlags |= PFLAG_USING;

			pObject->Use( this, this, USE_SET, 1 );
		}
		// UNDONE: Send different USE codes for ON/OFF.  Cache last ONOFF_USE object to send 'off' if you turn away
		else if ( (m_afButtonReleased & IN_USE) && (pObject->ObjectCaps() & FCAP_ONOFF_USE) )	// BUGBUG This is an "off" use
		{
			pObject->Use( this, this, USE_SET, 0 );
		}
	}
	else
	{
		if ( m_afButtonPressed & IN_USE )
			EMIT_SOUND( ENT(pev), CHAN_ITEM, "common/wpn_denyselect.wav", 0.4, ATTN_NORM);
	}
}



void CBasePlayer::Jump()
{
	Vector		vecWallCheckDir;// direction we're tracing a line to find a wall when walljumping
	Vector		vecAdjustedVelocity;
	Vector		vecSpot;
	TraceResult	tr;
	
	if (FBitSet(pev->flags, FL_WATERJUMP))
		return;
	
	if (pev->waterlevel >= 2)
	{
		return;
	}

	// jump velocity is sqrt( height * gravity * 2)

	// If this isn't the first frame pressing the jump button, break out.
	if ( !FBitSet( m_afButtonPressed, IN_JUMP ) )
		return;         // don't pogo stick

	if ( !(pev->flags & FL_ONGROUND) || !pev->groundentity )
	{
		return;
	}

// many features in this function use v_forward, so makevectors now.
	UTIL_MakeVectors (pev->angles);

	// ClearBits(pev->flags, FL_ONGROUND);		// don't stairwalk
	
	SetAnimation( PLAYER_JUMP );

	if ( m_fLongJump &&
		(pev->button & IN_DUCK) &&
		( pev->flDuckTime > 0 ) &&
		pev->velocity.Length() > 50 )
	{
		SetAnimation( PLAYER_SUPERJUMP );
	}

	// If you're standing on a conveyor, add it's velocity to yours (for momentum)
	entvars_t *pevGround = VARS(pev->groundentity);
	if ( pevGround && (pevGround->flags & FL_CONVEYOR) )
	{
		pev->velocity = pev->velocity + pev->basevelocity;
	}

	// HL25 (JoshA): CS behaviour does this for tracktrain + train as well,
	// but let's just do this for func_vehicle to avoid breaking existing content.
	//
	// If you're standing on a moving vehicle... then add the velocity of the vehicle to yours.
	if ( pevGround && FClassnameIs( pevGround, "func_vehicle" ) )
		pev->velocity = pev->velocity + pevGround->velocity;
}



// This is a glorious hack to find free space when you've crouched into some solid space
// Our crouching collisions do not work correctly for some reason and this is easier
// than fixing the problem :(
void FixPlayerCrouchStuck( edict_t *pPlayer )
{
	TraceResult trace;

	// Move up as many as 18 pixels if the player is stuck.
	for ( int i = 0; i < 18; i++ )
	{
		UTIL_TraceHull( pPlayer->v.origin, pPlayer->v.origin, dont_ignore_monsters, head_hull, pPlayer, &trace );
		if ( trace.fStartSolid )
			pPlayer->v.origin.z ++;
		else
			break;
	}
}

void CBasePlayer::Duck( )
{
	if (pev->button & IN_DUCK) 
	{
		if ( m_IdealActivity != ACT_LEAP )
		{
			SetAnimation( PLAYER_WALK );
		}
	}
}

//
// ID's player as such.
//
int  CBasePlayer::Classify ( void )
{
	return CLASS_PLAYER;
}


void CBasePlayer::AddPoints( int score, BOOL bAllowNegativeScore )
{
	// Positive score always adds
	if ( score < 0 )
	{
		if ( !bAllowNegativeScore )
		{
			if ( pev->frags < 0 )		// Can't go more negative
				return;
			
			if ( -score > pev->frags )	// Will this go negative?
			{
				score = -pev->frags;		// Sum will be 0
			}
		}
	}

	pev->frags += score;

	SboScoreboard_SendScoreInfo( this );	// chat-vgui2: scoreboard team + level
}


void CBasePlayer::AddPointsToTeam( int score, BOOL bAllowNegativeScore )
{
	int index = entindex();

	for ( int i = 1; i <= gpGlobals->maxClients; i++ )
	{
		CBaseEntity *pPlayer = UTIL_PlayerByIndex( i );

		if ( pPlayer && i != index )
		{
			if ( g_pGameRules->PlayerRelationship( this, pPlayer ) == GR_TEAMMATE )
			{
				pPlayer->AddPoints( score, bAllowNegativeScore );
			}
		}
	}
}

//Player ID
void CBasePlayer::InitStatusBar()
{
	m_flStatusBarDisappearDelay = 0;
	m_SbarString1[0] = m_SbarString0[0] = 0; 
}

void CBasePlayer::UpdateStatusBar()
{
	int newSBarState[ SBAR_END ];
	char sbuf0[ SBAR_STRING_SIZE ];
	char sbuf1[ SBAR_STRING_SIZE ];

	memset( newSBarState, 0, sizeof(newSBarState) );
	strcpy( sbuf0, m_SbarString0 );
	strcpy( sbuf1, m_SbarString1 );

	// Find an ID Target
	TraceResult tr;
	UTIL_MakeVectors( pev->v_angle + pev->punchangle );
	Vector vecSrc = EyePosition();
	Vector vecEnd = vecSrc + (gpGlobals->v_forward * MAX_ID_RANGE);
	UTIL_TraceLine( vecSrc, vecEnd, dont_ignore_monsters, edict(), &tr);

	if (tr.flFraction != 1.0)
	{
		if ( !FNullEnt( tr.pHit ) )
		{
			CBaseEntity *pEntity = CBaseEntity::Instance( tr.pHit );

			if (pEntity->Classify() == CLASS_PLAYER )
			{
				newSBarState[ SBAR_ID_TARGETNAME ] = ENTINDEX( pEntity->edict() );
				strcpy( sbuf1, "1 %p1\n2 Health: %i2%%\n3 Armor: %i3%%" );

				// allies and medics get to see the targets health
				if ( g_pGameRules->PlayerRelationship( this, pEntity ) == GR_TEAMMATE )
				{
					newSBarState[ SBAR_ID_TARGETHEALTH ] = 100 * (pEntity->pev->health / pEntity->pev->max_health);
					newSBarState[ SBAR_ID_TARGETARMOR ] = pEntity->pev->armorvalue; //No need to get it % based since 100 it's the max.
				}

				m_flStatusBarDisappearDelay = gpGlobals->time + 1.0;
			}
		}
		else if ( m_flStatusBarDisappearDelay > gpGlobals->time )
		{
			// hold the values for a short amount of time after viewing the object
			newSBarState[ SBAR_ID_TARGETNAME ] = m_izSBarState[ SBAR_ID_TARGETNAME ];
			newSBarState[ SBAR_ID_TARGETHEALTH ] = m_izSBarState[ SBAR_ID_TARGETHEALTH ];
			newSBarState[ SBAR_ID_TARGETARMOR ] = m_izSBarState[ SBAR_ID_TARGETARMOR ];
		}
	}

	BOOL bForceResend = FALSE;

	if ( strcmp( sbuf0, m_SbarString0 ) )
	{
		MESSAGE_BEGIN( MSG_ONE, gmsgStatusText, NULL, pev );
			WRITE_BYTE( 0 );
			WRITE_STRING( sbuf0 );
		MESSAGE_END();

		strcpy( m_SbarString0, sbuf0 );

		// make sure everything's resent
		bForceResend = TRUE;
	}

	if ( strcmp( sbuf1, m_SbarString1 ) )
	{
		MESSAGE_BEGIN( MSG_ONE, gmsgStatusText, NULL, pev );
			WRITE_BYTE( 1 );
			WRITE_STRING( sbuf1 );
		MESSAGE_END();

		strcpy( m_SbarString1, sbuf1 );

		// make sure everything's resent
		bForceResend = TRUE;
	}

	// Check values and send if they don't match
	for (int i = 1; i < SBAR_END; i++)
	{
		if ( newSBarState[i] != m_izSBarState[i] || bForceResend )
		{
			MESSAGE_BEGIN( MSG_ONE, gmsgStatusValue, NULL, pev );
				WRITE_BYTE( i );
				WRITE_SHORT( newSBarState[i] );
			MESSAGE_END();

			m_izSBarState[i] = newSBarState[i];
		}
	}
}









#define CLIMB_SHAKE_FREQUENCY	22	// how many frames in between screen shakes when climbing
#define	MAX_CLIMB_SPEED			200	// fastest vertical climbing speed possible
#define	CLIMB_SPEED_DEC			15	// climbing deceleration rate
#define	CLIMB_PUNCH_X			-7  // how far to 'punch' client X axis when climbing
#define CLIMB_PUNCH_Z			7	// how far to 'punch' client Z axis when climbing

#define PLAYER_NAME_RATE	10	// how often a second a player's view is checked for another player's name (PreThink)

void CBasePlayer::PreThink(void)
{
	// SBO 2.0 (Featureful player_capabilities): "Attack" off, the attack buttons do nothing this frame (the client's
	// prediction drops them too, hl_weapons.cpp). player_speed and the cheat speeds (impulse 212, cheat_speed): the
	// max speed of this frame's movement.
	if ( m_iSuppressedCaps & PLAYER_SUPPRESS_ATTACK )
		pev->button &= ~( IN_ATTACK | IN_ATTACK2 );
	ApplySpeedOverride();

	// SBO 2.1: the cloak's render amount follows what the player does
	if ( m_iCloak == 1 && IsAlive() )
		CloakUpdate( FALSE );

	// SBO 2.0 (Featureful player_flicker): a flickering flashlight turns its light off and on at random
	if ( m_bFlashlightFlicker && FlashlightIsOn() && gpGlobals->time >= m_flNextFlashlightFlick )
	{
		m_bFlickerDark = !m_bFlickerDark;
		if ( m_bFlickerDark )
			ClearBits( pev->effects, EF_DIMLIGHT );
		else
			SetBits( pev->effects, EF_DIMLIGHT );
		m_flNextFlashlightFlick = gpGlobals->time + RANDOM_FLOAT( 0.1, 0.5 );
	}

	// SBO: name of the player in front of us
	if ( m_Mode == 3 && m_bOutOfPlay == 0 )
	{
		Vector anglesAim = pev->v_angle + pev->punchangle;
		UTIL_MakeVectors( anglesAim );

		// SBO 1.38 traced this line, and sent the name again, at every movement command: with 31 players a third of the
		// server's time. PLAYER_NAME_RATE times a second is enough: the client keeps the text for 2 seconds after each
		// message (scr_centertime), so it stands without a blink. The player's index shifts his turn (0.618: neighbors
		// lie far apart as well), so that the players' lines are spread over the frames; a command's time can step back a
		// little, which is no new turn. The view vectors are set at every command, as before.
		int iTurn = (int)( gpGlobals->time * PLAYER_NAME_RATE + entindex() * 0.618f );

		if ( iTurn > m_iPlayerNameTurn || iTurn < m_iPlayerNameTurn - 1 )
		{
			m_iPlayerNameTurn = iTurn;

			TraceResult tr;
			Vector vecSrc = GetGunPosition( ) - gpGlobals->v_up * 2;
			UTIL_TraceLine( vecSrc, vecSrc + gpGlobals->v_forward * 8192, dont_ignore_monsters, ENT(pev), &tr );

			if ( FClassnameIs( tr.pHit, "player" ) )
				ClientPrint( pev, HUD_PRINTCENTER, UTIL_VarArgs( "Player: %s\n", STRING( tr.pHit->v.netname ) ) );
		}
	}

	int buttonsChanged = (m_afButtonLast ^ pev->button);	// These buttons have changed this frame
	
	// Debounced button codes for pressed/released
	// UNDONE: Do we need auto-repeat?
	m_afButtonPressed =  buttonsChanged & pev->button;		// The changed ones still down are "pressed"
	m_afButtonReleased = buttonsChanged & (~pev->button);	// The ones not down are "released"

	g_pGameRules->PlayerThink( this );

	if ( g_fGameOver )
		return;         // intermission or finale

	AfkThink();	// SBO 2.0: mp_afk_time, mp_afk_spectate_time

	UTIL_MakeVectors(pev->v_angle);             // is this still used?
	
	ItemPreFrame( );
	WaterMove();

	// SBO 2.0: observers never have a flashlight HUD: the dead and spectators in a spectator mode (IsObserver) and
	// SBO's waiting players (PFLAG_OBSERVER), who all have HIDEHUD_FLASHLIGHT from StartObserver / CheckObserver / the
	// modes' InitHUD. 1.38 cleared the flag here for PFLAG_OBSERVER whenever mp_flashlight was on, so exactly the
	// observers got the icon. Players are as in 1.38: no flashlight HUD with mp_flashlight on.
	if ( ( m_afPhysicsFlags & PFLAG_OBSERVER ) || IsObserver() )
		m_iHideHUD |= HIDEHUD_FLASHLIGHT;
	else if ( g_pGameRules && g_pGameRules->FAllowFlashlight() )
		m_iHideHUD |= HIDEHUD_FLASHLIGHT;


	// JOHN: checks if new client data (for HUD and view control) needs to be sent to the client
	UpdateClientData();
	
	CheckTimeBasedDamage();

	// Observer Button Handling
	if ( IsObserver() )
	{
		// SBO 2.0 GM mode: a Game Master roams and uses the buttons for placing (gmmode.cpp), never for targets
		if ( m_bGameMaster )
		{
			GmMode_Think( this );
			pev->impulse = 0;
			return;
		}

		Observer_HandleButtons();
		Observer_CheckTarget();		// halflife SDK 2.3: retarget, first-person FOV/weapon
		Observer_CheckProperties();
		Observer_SendTargetInfo();	// SBO 2.0: the target's state for the spectator panel, when it changed
		pev->impulse = 0;
		return;
	}

	CheckSuitUpdate();

	if (pev->deadflag >= DEAD_DYING)
	{
		PlayerDeathThink();
		return;
	}

	// So the correct flags get sent to client asap.
	//
	if ( m_afPhysicsFlags & PFLAG_ONTRAIN )
		pev->flags |= FL_ONTRAIN;
	else 
		pev->flags &= ~FL_ONTRAIN;

	// Train speed control
	if ( m_afPhysicsFlags & PFLAG_ONTRAIN )
	{
		CBaseEntity *pTrain = CBaseEntity::Instance( pev->groundentity );
		float vel;
		
		if ( !pTrain )
		{
			TraceResult trainTrace;
			// Maybe this is on the other side of a level transition
			UTIL_TraceLine( pev->origin, pev->origin + Vector(0,0,-38), ignore_monsters, ENT(pev), &trainTrace );

			// HACKHACK - Just look for the func_tracktrain classname
			if ( trainTrace.flFraction != 1.0 && trainTrace.pHit )
			pTrain = CBaseEntity::Instance( trainTrace.pHit );


			if ( !pTrain || !(pTrain->ObjectCaps() & FCAP_DIRECTIONAL_USE) || !pTrain->OnControls(pev) )
			{
				//ALERT( at_error, "In train mode with no train!\n" );
				m_afPhysicsFlags &= ~PFLAG_ONTRAIN;
				m_iTrain = TRAIN_NEW|TRAIN_OFF;
				ReleaseVehicleDriver( pTrain, this );	// HL25 (null-checked: HL25 dereferenced a null pTrain here)
				return;
			}
		}
		else if ( !FBitSet( pev->flags, FL_ONGROUND ) || FBitSet( pTrain->pev->spawnflags, SF_TRACKTRAIN_NOCONTROL ) || ( (pev->button & (IN_MOVELEFT|IN_MOVERIGHT)) && pTrain->Classify() != CLASS_VEHICLE ) )
		{
			// Turn off the train if you jump, strafe, or the train controls go dead
			// and it isn't a func_vehicle (HL25: strafe keys steer a func_vehicle)
			m_afPhysicsFlags &= ~PFLAG_ONTRAIN;
			m_iTrain = TRAIN_NEW|TRAIN_OFF;
			ReleaseVehicleDriver( pTrain, this );	// HL25
			return;
		}

		pev->velocity = g_vecZero;
		vel = 0;
		if ( pTrain->Classify() == CLASS_VEHICLE )
		{
			// HL25: func_vehicle is driven while the keys are held: forward/back accelerate/brake, strafe steers
			if ( pev->button & IN_FORWARD )
			{
				vel = 1;
				pTrain->Use( this, this, USE_SET, (float)vel );
			}
			if ( pev->button & IN_BACK )
			{
				vel = -1;
				pTrain->Use( this, this, USE_SET, (float)vel );
			}
			if ( pev->button & IN_MOVELEFT )
			{
				vel = 20;
				pTrain->Use( this, this, USE_SET, (float)vel );
			}
			if ( pev->button & IN_MOVERIGHT )
			{
				vel = 30;
				pTrain->Use( this, this, USE_SET, (float)vel );
			}
		}
		else if ( m_afButtonPressed & IN_FORWARD )
		{
			vel = 1;
			pTrain->Use( this, this, USE_SET, (float)vel );
		}
		else if ( m_afButtonPressed & IN_BACK )
		{
			vel = -1;
			pTrain->Use( this, this, USE_SET, (float)vel );
		}

		if (vel)
		{
			m_iTrain = TrainSpeed(pTrain->pev->speed, pTrain->pev->impulse);
			m_iTrain |= TRAIN_ACTIVE|TRAIN_NEW;
		}

	} else if (m_iTrain & TRAIN_ACTIVE)
		m_iTrain = TRAIN_NEW; // turn off train

	if (pev->button & IN_JUMP)
	{
		// If on a ladder, jump off the ladder
		// else Jump
		Jump();
	}


	// If trying to duck, already ducked, or in the process of ducking
	if ((pev->button & IN_DUCK) || FBitSet(pev->flags,FL_DUCKING) || (m_afPhysicsFlags & PFLAG_DUCKING) )
		Duck();

	if ( !FBitSet ( pev->flags, FL_ONGROUND ) )
	{
		m_flFallVelocity = -pev->velocity.z;
	}

	// StudioFrameAdvance( );//!!!HACKHACK!!! Can't be hit by traceline when not animating?

	// Clear out ladder pointer
	m_hEnemy = NULL;

	if ( m_afPhysicsFlags & PFLAG_ONBARNACLE )
	{
		pev->velocity = g_vecZero;
	}

	// SBO: observers can't move. Spectators (a spectator mode in iuser1) are not frozen, as in the halflife SDK:
	// PM_SpectatorMove moves them in OBS_ROAMING and FL_FROZEN would zero their movement (PM_CheckParamters)
	// SBO 2.0: a trigger_camera with "Freeze Player" keeps its player frozen while it has the view (as in the HL SDK,
	// which has no per-frame unfreeze; 1.38 cleared it here every frame). Death, observing, a respawn, disconnecting
	// and the round end take the view back (ResetViewEntity), and the camera's end unfreezes.
	if ( ( m_afPhysicsFlags & PFLAG_OBSERVER ) && !IsObserver() )
		EnableControl( FALSE );
	// SBO 2.0: a trigger_playerfreeze holds him too, until it unfreezes him or he respawns (Spawn)
	else if ( !IsFrozenByCamera() && !m_bTriggerFrozen )
		EnableControl( TRUE );
}

// SBO 2.0: the player's view is a trigger_camera that took control (SF_CAMERA_PLAYER_TAKECONTROL, triggers.cpp)
BOOL CBasePlayer::IsFrozenByCamera( void )
{
	CBaseEntity *pView = m_hViewEntity;
	return pView && IsAlive() && FClassnameIs( pView->pev, "trigger_camera" ) && FBitSet( pView->pev->spawnflags, 4 );
}

// SBO 2.0 (Featureful): the trigger_camera that has this living player's view, if it has the flag
// (SF_CAMERA_PLAYER_INVULNERABLE, SF_CAMERA_STOP_BY_PLAYER_INPUT_USE); NULL otherwise
CBaseEntity *CBasePlayer::CameraWithFlag( int iFlag )
{
	CBaseEntity *pView = m_hViewEntity;
	if ( pView && IsAlive() && FClassnameIs( pView->pev, "trigger_camera" ) && FBitSet( pView->pev->spawnflags, iFlag ) )
		return pView;
	return NULL;
}
/* Time based Damage works as follows: 
	1) There are several types of timebased damage:

		#define DMG_PARALYZE		(1 << 14)	// slows affected creature down
		#define DMG_NERVEGAS		(1 << 15)	// nerve toxins, very bad
		#define DMG_POISON			(1 << 16)	// blood poisioning
		#define DMG_RADIATION		(1 << 17)	// radiation exposure
		#define DMG_DROWNRECOVER	(1 << 18)	// drown recovery
		#define DMG_ACID			(1 << 19)	// toxic chemicals or acid burns
		#define DMG_SLOWBURN		(1 << 20)	// in an oven
		#define DMG_SLOWFREEZE		(1 << 21)	// in a subzero freezer

	2) A new hit inflicting tbd restarts the tbd counter - each monster has an 8bit counter,
		per damage type. The counter is decremented every second, so the maximum time 
		an effect will last is 255/60 = 4.25 minutes.  Of course, staying within the radius
		of a damaging effect like fire, nervegas, radiation will continually reset the counter to max.

	3) Every second that a tbd counter is running, the player takes damage.  The damage
		is determined by the type of tdb.  
			Paralyze		- 1/2 movement rate, 30 second duration.
			Nervegas		- 5 points per second, 16 second duration = 80 points max dose.
			Poison			- 2 points per second, 25 second duration = 50 points max dose.
			Radiation		- 1 point per second, 50 second duration = 50 points max dose.
			Drown			- 5 points per second, 2 second duration.
			Acid/Chemical	- 5 points per second, 10 second duration = 50 points max.
			Burn			- 10 points per second, 2 second duration.
			Freeze			- 3 points per second, 10 second duration = 30 points max.

	4) Certain actions or countermeasures counteract the damaging effects of tbds:

		Armor/Heater/Cooler - Chemical(acid),burn, freeze all do damage to armor power, then to body
							- recharged by suit recharger
		Air In Lungs		- drowning damage is done to air in lungs first, then to body
							- recharged by poking head out of water
							- 10 seconds if swiming fast
		Air In SCUBA		- drowning damage is done to air in tanks first, then to body
							- 2 minutes in tanks. Need new tank once empty.
		Radiation Syringe	- Each syringe full provides protection vs one radiation dosage
		Antitoxin Syringe	- Each syringe full provides protection vs one poisoning (nervegas or poison).
		Health kit			- Immediate stop to acid/chemical, fire or freeze damage.
		Radiation Shower	- Immediate stop to radiation damage, acid/chemical or fire damage.
		
	
*/

// If player is taking time based damage, continue doing damage to player -
// this simulates the effect of being poisoned, gassed, dosed with radiation etc -
// anything that continues to do damage even after the initial contact stops.
// Update all time based damage counters, and shut off any that are done.

// The m_bitsDamageType bit MUST be set if any damage is to be taken.
// This routine will detect the initial on value of the m_bitsDamageType
// and init the appropriate counter.  Only processes damage every second.

//#define PARALYZE_DURATION	30		// number of 2 second intervals to take damage
//#define PARALYZE_DAMAGE		0.0		// damage to take each 2 second interval

//#define NERVEGAS_DURATION	16
//#define NERVEGAS_DAMAGE		5.0

//#define POISON_DURATION		25
//#define POISON_DAMAGE		2.0

//#define RADIATION_DURATION	50
//#define RADIATION_DAMAGE	1.0

//#define ACID_DURATION		10
//#define ACID_DAMAGE			5.0

//#define SLOWBURN_DURATION	2
//#define SLOWBURN_DAMAGE		1.0

//#define SLOWFREEZE_DURATION	1.0
//#define SLOWFREEZE_DAMAGE	3.0

/* */


void CBasePlayer::CheckTimeBasedDamage() 
{
	int i;
	BYTE bDuration = 0;

	static float gtbdPrev = 0.0;

	if (!(m_bitsDamageType & DMG_TIMEBASED))
		return;

	// only check for time based damage approx. every 2 seconds
	if (fabs(gpGlobals->time - m_tbdPrev) < 2.0)
		return;
	
	m_tbdPrev = gpGlobals->time;

	for (i = 0; i < CDMG_TIMEBASED; i++)
	{
		// make sure bit is set for damage type
		if (m_bitsDamageType & (DMG_PARALYZE << i))
		{
			switch (i)
			{
			case itbd_Paralyze:
				// UNDONE - flag movement as half-speed
				bDuration = PARALYZE_DURATION;
				break;
			case itbd_NerveGas:
//				TakeDamage(pev, pev, NERVEGAS_DAMAGE, DMG_GENERIC);	
				bDuration = NERVEGAS_DURATION;
				break;
			case itbd_Poison:
				TakeDamage(pev, pev, POISON_DAMAGE, DMG_GENERIC);
				bDuration = POISON_DURATION;
				break;
			case itbd_Radiation:
//				TakeDamage(pev, pev, RADIATION_DAMAGE, DMG_GENERIC);
				bDuration = RADIATION_DURATION;
				break;
			case itbd_DrownRecover:
				// NOTE: this hack is actually used to RESTORE health
				// after the player has been drowning and finally takes a breath
				if (m_idrowndmg > m_idrownrestored)
				{
					int idif = min(m_idrowndmg - m_idrownrestored, 10);

					TakeHealth(idif, DMG_GENERIC);
					m_idrownrestored += idif;
				}
				bDuration = 4;	// get up to 5*10 = 50 points back
				break;
			case itbd_Acid:
//				TakeDamage(pev, pev, ACID_DAMAGE, DMG_GENERIC);
				bDuration = ACID_DURATION;
				break;
			case itbd_SlowBurn:
//				TakeDamage(pev, pev, SLOWBURN_DAMAGE, DMG_GENERIC);
				bDuration = SLOWBURN_DURATION;
				break;
			case itbd_SlowFreeze:
//				TakeDamage(pev, pev, SLOWFREEZE_DAMAGE, DMG_GENERIC);
				bDuration = SLOWFREEZE_DURATION;
				break;
			default:
				bDuration = 0;
			}

			if (m_rgbTimeBasedDamage[i])
			{
				// decrement damage duration, detect when done.
				if (!m_rgbTimeBasedDamage[i] || --m_rgbTimeBasedDamage[i] == 0)
				{
					m_rgbTimeBasedDamage[i] = 0;
					// if we're done, clear damage bits
					m_bitsDamageType &= ~(DMG_PARALYZE << i);	
				}
			}
			else
				// first time taking this damage type - init damage duration
				m_rgbTimeBasedDamage[i] = bDuration;
		}
	}
}

/*
THE POWER SUIT

The Suit provides 3 main functions: Protection, Notification and Augmentation. 
Some functions are automatic, some require power. 
The player gets the suit shortly after getting off the train in C1A0 and it stays
with him for the entire game.

Protection

	Heat/Cold
		When the player enters a hot/cold area, the heating/cooling indicator on the suit 
		will come on and the battery will drain while the player stays in the area. 
		After the battery is dead, the player starts to take damage. 
		This feature is built into the suit and is automatically engaged.
	Radiation Syringe
		This will cause the player to be immune from the effects of radiation for N seconds. Single use item.
	Anti-Toxin Syringe
		This will cure the player from being poisoned. Single use item.
	Health
		Small (1st aid kits, food, etc.)
		Large (boxes on walls)
	Armor
		The armor works using energy to create a protective field that deflects a
		percentage of damage projectile and explosive attacks. After the armor has been deployed,
		it will attempt to recharge itself to full capacity with the energy reserves from the battery.
		It takes the armor N seconds to fully charge. 

Notification (via the HUD)

x	Health
x	Ammo  
x	Automatic Health Care
		Notifies the player when automatic healing has been engaged. 
x	Geiger counter
		Classic Geiger counter sound and status bar at top of HUD 
		alerts player to dangerous levels of radiation. This is not visible when radiation levels are normal.
x	Poison
	Armor
		Displays the current level of armor. 

Augmentation 

	Reanimation (w/adrenaline)
		Causes the player to come back to life after he has been dead for 3 seconds. 
		Will not work if player was gibbed. Single use.
	Long Jump
		Used by hitting the ??? key(s). Caused the player to further than normal.
	SCUBA	
		Used automatically after picked up and after player enters the water. 
		Works for N seconds. Single use.	
	
Things powered by the battery

	Armor		
		Uses N watts for every M units of damage.
	Heat/Cool	
		Uses N watts for every second in hot/cold area.
	Long Jump	
		Uses N watts for every jump.
	Alien Cloak	
		Uses N watts for each use. Each use lasts M seconds.
	Alien Shield	
		Augments armor. Reduces Armor drain by one half
 
*/

// if in range of radiation source, ping geiger counter

#define GEIGERDELAY 0.25

void CBasePlayer :: UpdateGeigerCounter( void )
{
	BYTE range;

	// delay per update ie: don't flood net with these msgs
	if (gpGlobals->time < m_flgeigerDelay)
		return;

	m_flgeigerDelay = gpGlobals->time + GEIGERDELAY;

	// SBO 2.0: no geiger counter for observers (waiting players, spectator modes): out of range, which the client
	// plays as silence. trigger_hurt's RadiationThink still sets the range of every client it finds.
	if ( ( m_afPhysicsFlags & PFLAG_OBSERVER ) || IsObserver() )
		m_flgeigerRange = 1000;
		
	// send range to radition source to client

	range = (BYTE) (m_flgeigerRange / 4);

	if (range != m_igeigerRangePrev)
	{
		m_igeigerRangePrev = range;

		MESSAGE_BEGIN( MSG_ONE, gmsgGeigerRange, NULL, pev );
			WRITE_BYTE( range );
		MESSAGE_END();
	}

	// reset counter and semaphore
	if (!RANDOM_LONG(0,3))
		m_flgeigerRange = 1000;

}

/*
================
CheckSuitUpdate

Play suit update if it's time
================
*/

#define SUITUPDATETIME	3.5
#define SUITFIRSTUPDATETIME 0.1

void CBasePlayer::CheckSuitUpdate()
{
	int i;
	int isentence = 0;
	int isearch = m_iSuitPlayNext;
	
	// Ignore suit updates if no suit
	if ( !(pev->weapons & (1<<WEAPON_SUIT)) )
		return;

	// if in range of radiation source, ping geiger counter
	UpdateGeigerCounter();

	if ( g_pGameRules->IsMultiplayer() )
	{
		// don't bother updating HEV voice in multiplayer.
		return;
	}

	if ( gpGlobals->time >= m_flSuitUpdate && m_flSuitUpdate > 0)
	{
		// play a sentence off of the end of the queue
		for (i = 0; i < CSUITPLAYLIST; i++)
			{
			if (isentence = m_rgSuitPlayList[isearch])
				break;
			
			if (++isearch == CSUITPLAYLIST)
				isearch = 0;
			}

		if (isentence)
		{
			m_rgSuitPlayList[isearch] = 0;
			if (isentence > 0)
			{
				// play sentence number

				char sentence[CBSENTENCENAME_MAX+1];
				strcpy(sentence, "!");
				strcat(sentence, gszallsentencenames[isentence]);
				EMIT_SOUND_SUIT(ENT(pev), sentence);
			}
			else
			{
				// play sentence group
				EMIT_GROUPID_SUIT(ENT(pev), -isentence);
			}
		m_flSuitUpdate = gpGlobals->time + SUITUPDATETIME;
		}
		else
			// queue is empty, don't check 
			m_flSuitUpdate = 0;
	}
}
 
// add sentence to suit playlist queue. if fgroup is true, then
// name is a sentence group (HEV_AA), otherwise name is a specific
// sentence name ie: !HEV_AA0.  If iNoRepeat is specified in
// seconds, then we won't repeat playback of this word or sentence
// for at least that number of seconds.

void CBasePlayer::SetSuitUpdate(char *name, int fgroup, int iNoRepeatTime)
{
	int i;
	int isentence;
	int iempty = -1;
	
	
	// Ignore suit updates if no suit
	if ( !(pev->weapons & (1<<WEAPON_SUIT)) )
		return;

	if ( g_pGameRules->IsMultiplayer() )
	{
		// due to static channel design, etc. We don't play HEV sounds in multiplayer right now.
		return;
	}

	// if name == NULL, then clear out the queue

	if (!name)
	{
		for (i = 0; i < CSUITPLAYLIST; i++)
			m_rgSuitPlayList[i] = 0;
		return;
	}
	// get sentence or group number
	if (!fgroup)
	{
		isentence = SENTENCEG_Lookup(name, NULL);
		if (isentence < 0)
			return;
	}
	else
		// mark group number as negative
		isentence = -SENTENCEG_GetIndex(name);

	// check norepeat list - this list lets us cancel
	// the playback of words or sentences that have already
	// been played within a certain time.

	for (i = 0; i < CSUITNOREPEAT; i++)
	{
		if (isentence == m_rgiSuitNoRepeat[i])
			{
			// this sentence or group is already in 
			// the norepeat list

			if (m_rgflSuitNoRepeatTime[i] < gpGlobals->time)
				{
				// norepeat time has expired, clear it out
				m_rgiSuitNoRepeat[i] = 0;
				m_rgflSuitNoRepeatTime[i] = 0.0;
				iempty = i;
				break;
				}
			else
				{
				// don't play, still marked as norepeat
				return;
				}
			}
		// keep track of empty slot
		if (!m_rgiSuitNoRepeat[i])
			iempty = i;
	}

	// sentence is not in norepeat list, save if norepeat time was given

	if (iNoRepeatTime)
	{
		if (iempty < 0)
			iempty = RANDOM_LONG(0, CSUITNOREPEAT-1); // pick random slot to take over
		m_rgiSuitNoRepeat[iempty] = isentence;
		m_rgflSuitNoRepeatTime[iempty] = iNoRepeatTime + gpGlobals->time;
	}

	// find empty spot in queue, or overwrite last spot
	
	m_rgSuitPlayList[m_iSuitPlayNext++] = isentence;
	if (m_iSuitPlayNext == CSUITPLAYLIST)
		m_iSuitPlayNext = 0;

	if (m_flSuitUpdate <= gpGlobals->time)
	{
		if (m_flSuitUpdate == 0)
			// play queue is empty, don't delay too long before playback
			m_flSuitUpdate = gpGlobals->time + SUITFIRSTUPDATETIME;
		else 
			m_flSuitUpdate = gpGlobals->time + SUITUPDATETIME; 
	}

}

/*
================
CheckPowerups

Check for turning off powerups

GLOBALS ASSUMED SET:  g_ulModelIndexPlayer
================
*/
	static void
CheckPowerups(entvars_t *pev)
{
	if (pev->health <= 0)
		return;

	pev->modelindex = g_ulModelIndexPlayer;    // don't use eyes
}


//=========================================================
// UpdatePlayerSound - updates the position of the player's
// reserved sound slot in the sound list.
//=========================================================
void CBasePlayer :: UpdatePlayerSound ( void )
{
	int iBodyVolume;
	int iVolume;
	CSound *pSound;

	pSound = CSoundEnt::SoundPointerForIndex( CSoundEnt :: ClientSoundIndex( edict() ) );

	if ( !pSound )
	{
		ALERT ( at_console, "Client lost reserved sound!\n" );
		return;
	}

	pSound->m_iType = bits_SOUND_NONE;

	// now calculate the best target volume for the sound. If the player's weapon
	// is louder than his body/movement, use the weapon volume, else, use the body volume.
	
	if ( FBitSet ( pev->flags, FL_ONGROUND ) )
	{	
		iBodyVolume = pev->velocity.Length(); 

		// clamp the noise that can be made by the body, in case a push trigger,
		// weapon recoil, or anything shoves the player abnormally fast. 
		if ( iBodyVolume > 512 )
		{
			iBodyVolume = 512;
		}
	}
	else
	{
		iBodyVolume = 0;
	}

	if ( pev->button & IN_JUMP )
	{
		iBodyVolume += 100;
	}

// convert player move speed and actions into sound audible by monsters.
	if ( m_iWeaponVolume > iBodyVolume )
	{
		m_iTargetVolume = m_iWeaponVolume;

		// OR in the bits for COMBAT sound if the weapon is being louder than the player. 
		pSound->m_iType |= bits_SOUND_COMBAT;
	}
	else
	{
		m_iTargetVolume = iBodyVolume;
	}

	// decay weapon volume over time so bits_SOUND_COMBAT stays set for a while
	m_iWeaponVolume -= 250 * gpGlobals->frametime;
	if ( m_iWeaponVolume < 0 )
	{
		iVolume = 0;
	}


	// if target volume is greater than the player sound's current volume, we paste the new volume in 
	// immediately. If target is less than the current volume, current volume is not set immediately to the
	// lower volume, rather works itself towards target volume over time. This gives monsters a much better chance
	// to hear a sound, especially if they don't listen every frame.
	iVolume = pSound->m_iVolume;

	if ( m_iTargetVolume > iVolume )
	{
		iVolume = m_iTargetVolume;
	}
	else if ( iVolume > m_iTargetVolume )
	{
		iVolume -= 250 * gpGlobals->frametime;

		if ( iVolume < m_iTargetVolume )
		{
			iVolume = 0;
		}
	}

	if ( m_fNoPlayerSound )
	{
		// debugging flag, lets players move around and shoot without monsters hearing.
		iVolume = 0;
	}

	if ( gpGlobals->time > m_flStopExtraSoundTime )
	{
		// since the extra sound that a weapon emits only lasts for one client frame, we keep that sound around for a server frame or two 
		// after actual emission to make sure it gets heard.
		m_iExtraSoundTypes = 0;
	}

	if ( pSound )
	{
		pSound->m_vecOrigin = pev->origin;
		pSound->m_iType |= ( bits_SOUND_PLAYER | m_iExtraSoundTypes );
		pSound->m_iVolume = iVolume;
	}

	// keep track of virtual muzzle flash
	m_iWeaponFlash -= 256 * gpGlobals->frametime;
	if (m_iWeaponFlash < 0)
		m_iWeaponFlash = 0;

	//UTIL_MakeVectors ( pev->angles );
	//gpGlobals->v_forward.z = 0;

	// Below are a couple of useful little bits that make it easier to determine just how much noise the 
	// player is making. 
	// UTIL_ParticleEffect ( pev->origin + gpGlobals->v_forward * iVolume, g_vecZero, 255, 25 );
	//ALERT ( at_console, "%d/%d\n", iVolume, m_iTargetVolume );
}


//=========================================================
// SBO 2.0 AFK players (native port of the AMX Mod X plugin afk_status / user_afk_status). A player in play who
// gives no input for mp_afk_time seconds gets the AFK sign above the head (drawn by the clients: "PlayerAfk",
// cl_dll/entity.cpp), and after mp_afk_spectate_time seconds is moved into spectator mode (StartSpectating, as the
// "spectate" command), so an absent player no longer holds up the rounds. Both default to 0 (off).
//
// Input (AfkCheckInput, from CmdStart: every usercmd as the client sent it): a button pressed or released (or held,
// at the controls, see below), a change of the move commands or the view angles, or an impulse. Not usercmd_t::weaponselect: delta.lst's usercmd_t has no such field
// (Valve's neither), so the client's value never arrives and the engine leaves the byte as it finds it (the commands
// are read into an array on its stack, field by field): checked for non-zero it reset the time at random, on some
// clients all the time. A weapon switch arrives as a command (the weapon's name, "lastinv") and counts as one. A key held down is no input,
// as in ReGameDLL_CS (CBasePlayer::PreThink: buttons changed -> m_fLastMovement), except at the controls
// (AfkAtControls): driving a func_vehicle or using a func_tank, a held key counts, as the plugin counted every held
// key (user_afk_status: "if(buttons || impulse)" -> not AFK). Playtest 2026-10-17: drivers holding +forward with a
// steady view were moved to spectator mode (held keys count only there). Any client command
// (chat, menus, binds; client.cpp ClientCommand) counts too.
//
// The time is counted from the clock (gpGlobals->time between two AfkThink), not from gpGlobals->frametime: in
// PreThink that is not this move's time (the engine sets it for PostThink only; PreThink sees the server's frame time
// for the first move of a packet), so the count ran at server fps / client fps of the real speed.
//
// The time only runs for a player in play (AfkInPlay), not while frozen (FL_FROZEN: the player can't act), and only
// input in play or a command resets it: as in the plugin it carries over deaths and rounds, so a player a round
// spawns again and again is found. The dead, players waiting for a round or still in the MOTD / loadout menus
// (mp_loadouttime is for those), spectators, Game Masters, bots and HLTV proxies are never AFK.
//=========================================================
#define AFK_IGNORE_INPUT_TIME	1.0	// after the server turned the player's view (the plugin: until landed after a spawn)
#define AFK_MAX_THINK_TIME		1.0	// the most one AfkThink counts (a client that sent nothing for a while)

// m_bAfkInput: what differed in a usercmd
#define AFK_INPUT_BUTTONS		1
#define AFK_INPUT_MOVE			2
#define AFK_INPUT_ANGLES		4
#define AFK_INPUT_IMPULSE		8

extern int gmsgPlayerAfk;

BOOL CBasePlayer::AfkInPlay( void )
{
	if ( pev->flags & ( FL_FAKECLIENT | FL_PROXY ) )
		return FALSE;

	// SBO's waiting players are observers with full health (PFLAG_OBSERVER, m_bOutOfPlay), a Game Master
	// (m_bGameMaster) runs the game
	return IsAlive() && !( m_afPhysicsFlags & PFLAG_OBSERVER ) && !pev->iuser1 && !m_bOutOfPlay && !m_bSpectating
		&& !m_bGameMaster && !has_disconnected;
}

void CBasePlayer::AfkIgnoreInput( void )
{
	m_flAfkIgnoreInput = gpGlobals->time + AFK_IGNORE_INPUT_TIME;
}

// SBO 2.0 seamless trigger_teleport: the landmark teleport turned this player by flTurn degrees (whole degrees,
// its position and velocity are turned already). See CTriggerTeleport in triggers.cpp.
void CBasePlayer::TeleportTurned( float flTurn )
{
	// the yaw the client's moves carry until the turn reaches it
	pev->vuser1 = Vector( flTurn, floor( UTIL_AngleMod( pev->v_angle.y ) + 0.5f ), 0 );
	m_flTeleportTurnUntil = gpGlobals->time + 1.0;
	m_bTeleportStaleCmd = FALSE;

	pev->v_angle.y = UTIL_AngleMod( pev->v_angle.y + flTurn );

	if ( FBitSet( pev->flags, FL_FAKECLIENT ) )
		return;	// bots take their next move's angles from v_angle

	if ( pev->fixangle == 1 )
		return;	// the view is set this frame anyway (pev->angles, turned by the trigger)

	// fixangle 2 (progdefs.h: "add avelocity"): the engine sends svc_addangle with avelocity yaw, a turn added to
	// the client's view, so the mouse movement the client made meanwhile is kept (svc_setangle would undo it)
	if ( pev->fixangle == 2 && m_bTeleportAddAngle )
		pev->avelocity.y += flTurn;	// two turns in one frame
	else
		pev->avelocity.y = flTurn;
	pev->fixangle = 2;
	m_bTeleportAddAngle = TRUE;
}

// CmdStart: is this move one the client sent before it got the turn?
void CBasePlayer::TeleportCheckCmd( const struct usercmd_s *cmd )
{
	m_bTeleportStaleCmd = FALSE;

	if ( pev->vuser1.x == 0 )
		return;

	if ( gpGlobals->time > m_flTeleportTurnUntil || !PM_TeleportStaleCmd( pev->vuser1, cmd->viewangles[1] ) )
	{
		pev->vuser1 = g_vecZero;	// the client has the turn: its moves carry the new yaw
		return;
	}

	m_bTeleportStaleCmd = TRUE;
	m_flTeleportCmdYaw = UTIL_AngleMod( cmd->viewangles[1] + pev->vuser1.x );
}

// PostThink, before the weapons: aim and face with the turned yaw of an old move; the engine's turn is sent
void CBasePlayer::TeleportPostThink( void )
{
	if ( m_bTeleportStaleCmd )
	{
		pev->v_angle.y = m_flTeleportCmdYaw;
		pev->angles.y = m_flTeleportCmdYaw;
	}

	if ( m_bTeleportAddAngle && pev->fixangle != 2 )
	{
		pev->avelocity.y = 0;
		m_bTeleportAddAngle = FALSE;
	}
}

// driving a func_vehicle (PFLAG_ONTRAIN on a CLASS_VEHICLE ground entity, as CFuncVehicle::GetDriver) or using a
// func_tank (m_pTank, as PostThink's tank control): a key held down there is input (see above)
BOOL CBasePlayer::AfkAtControls( void )
{
	if ( (CBaseEntity *)m_pTank != NULL )
		return TRUE;

	if ( !( m_afPhysicsFlags & PFLAG_ONTRAIN ) || FNullEnt( pev->groundentity ) )
		return FALSE;

	CBaseEntity *pTrain = CBaseEntity::Instance( pev->groundentity );
	return pTrain && pTrain->Classify() == CLASS_VEHICLE;
}

void CBasePlayer::AfkCheckInput( const struct usercmd_s *cmd )
{
	Vector vecMove( cmd->forwardmove, cmd->sidemove, cmd->upmove );
	Vector vecAngles( cmd->viewangles[0], cmd->viewangles[1], cmd->viewangles[2] );

	// a button held is input only at the controls (see above)
	if ( cmd->buttons != m_iAfkButtons || ( cmd->buttons != 0 && AfkAtControls() ) )
		m_bAfkInput |= AFK_INPUT_BUTTONS;
	if ( vecMove != m_vecAfkMove )
		m_bAfkInput |= AFK_INPUT_MOVE;
	if ( vecAngles != m_vecAfkAngles )
		m_bAfkInput |= AFK_INPUT_ANGLES;
	if ( cmd->impulse )
		m_bAfkInput |= AFK_INPUT_IMPULSE;

	m_iAfkButtons = cmd->buttons;
	m_vecAfkMove = vecMove;
	m_vecAfkAngles = vecAngles;
}

// the player did something: a usercmd (iInput: AFK_INPUT_ bits) or a command.
// developer 2 says what it was: always when it takes the sign off, else at most once a second per player.
void CBasePlayer::AfkActivity( int iInput, const char *pszCommand )
{
	if ( ( afk_time.value > 0 || afk_spectate_time.value > 0 )
		&& ( m_bAfkMarked || gpGlobals->time >= m_flAfkNextLog || gpGlobals->time < m_flAfkNextLog - 1.0 ) )
	{
		m_flAfkNextLog = gpGlobals->time + 1.0;

		if ( pszCommand )
			ALERT( at_aiconsole, "AFK: %s %s after %.1f s: command \"%s\"\n", STRING( pev->netname ),
				m_bAfkMarked ? "is back" : "active", m_flAfkTime, pszCommand );
		else
			ALERT( at_aiconsole, "AFK: %s %s after %.1f s: usercmd input %d (1 buttons, 2 move, 4 view angles, 8 impulse)\n",
				STRING( pev->netname ), m_bAfkMarked ? "is back" : "active", m_flAfkTime, iInput );
	}

	m_flAfkTime = 0;
	AfkSetMarked( FALSE );
}

// "PlayerAfk" (byte client, byte on): the clients draw the sign above the player while it is on. Sent when it
// changes; a client entering the game gets the players marked then (CHalfLifeMultiplay::InitHUD).
void CBasePlayer::AfkSetMarked( BOOL bMarked )
{
	if ( m_bAfkMarked == bMarked )
		return;

	m_bAfkMarked = bMarked;

	MESSAGE_BEGIN( MSG_ALL, gmsgPlayerAfk );
		WRITE_BYTE( entindex() );
		WRITE_BYTE( bMarked ? 1 : 0 );
	MESSAGE_END();
}

// every move of the player (PreThink), not during intermission
void CBasePlayer::AfkThink( void )
{
	int bInput = m_bAfkInput;
	m_bAfkInput = FALSE;

	// the time since the last AfkThink, by the clock (see above; not gpGlobals->frametime)
	float flTime = m_flAfkLastThink > 0 ? gpGlobals->time - m_flAfkLastThink : 0;
	m_flAfkLastThink = gpGlobals->time;

	if ( flTime < 0 )
		flTime = 0;
	else if ( flTime > AFK_MAX_THINK_TIME )
		flTime = AFK_MAX_THINK_TIME;

	if ( afk_time.value <= 0 && afk_spectate_time.value <= 0 )
	{
		// off
		m_flAfkTime = 0;
		AfkSetMarked( FALSE );
		return;
	}

	if ( !AfkInPlay() )
	{
		// no sign on the dead and on spectators; the time stands still
		m_bAfkWasInPlay = FALSE;
		AfkSetMarked( FALSE );
		return;
	}

	// back in play (spawned, left the observer or GM mode): the server set the view, and the client's angles
	// follow a moment later
	if ( !m_bAfkWasInPlay )
	{
		m_bAfkWasInPlay = TRUE;
		AfkIgnoreInput();
	}

	if ( bInput && gpGlobals->time >= m_flAfkIgnoreInput )
	{
		AfkActivity( bInput );
		return;
	}

	if ( pev->flags & FL_FROZEN )
		return;

	m_flAfkTime += flTime;

	if ( afk_spectate_time.value > 0 && m_flAfkTime >= afk_spectate_time.value )
	{
		ALERT( at_aiconsole, "AFK: %s moved to spectator mode after %.1f s\n", STRING( pev->netname ), m_flAfkTime );
		m_flAfkTime = 0;
		AfkSetMarked( FALSE );
		Spectate_MoveAfk( this );
		return;
	}

	if ( afk_time.value > 0 && m_flAfkTime >= afk_time.value )
	{
		if ( !m_bAfkMarked )
			ALERT( at_aiconsole, "AFK: %s gets the sign after %.1f s\n", STRING( pev->netname ), m_flAfkTime );
		AfkSetMarked( TRUE );
	}
	else
	{
		AfkSetMarked( FALSE );
	}
}

#define CYBEREYE_LIGHT_INTERVAL	0.1	// SBO 2.0: seconds between the cybereye's lights
#define CYBEREYE_LIGHT_LIFE		3		// their life in 0.1 s (three overlap: a late or lost packet leaves no gap)
#define CYBEREYE_TINT_COLOR		Vector( 64, 192, 128 )	// SBO: the cybereye's screen tint (CybereyeTint)
#define CYBEREYE_TINT_ALPHA		70

void CBasePlayer::PostThink()
{
	UpdateFogZone();	// SBO 2.0 env_fogzone: entered or left a fog volume in this move
	TeleportPostThink();	// SBO 2.0 seamless trigger_teleport
	ObjectHint_PlayerPostThink( this );	// SBO 2.0 object hints (Featureful), every OBJECTHINT_INTERVAL

	// SBO 2.0 AFK: a teleport turned the view (trigger_teleport sets fixangle in this move's touch; the engine
	// clears it when it sends the angles), so the changed angles coming back from the client are no activity
	if ( pev->fixangle )
		AfkIgnoreInput();

	// SBO: cybereye lights up what the player looks at: three red lights 500, 1100 and 1700 units ahead of the view.
	// SBO 2.0: sent unreliably (MSG_ONE_UNRELIABLE) every CYBEREYE_LIGHT_INTERVAL, each living CYBEREYE_LIGHT_LIFE.
	// SBO sent them reliably in every PostThink (every usercmd) with a life of 0.1 s: steady on a listen server,
	// but over the network the reliable channel delivered them in bursts, dark gaps and bright overlaps
	// (playtest 2026-10-17: "cyber eyes flash in multiplayer"). A longer life than the interval keeps a light
	// where one packet is late or lost; the radius, color and decay are SBO's.
	if ( m_iCanCybereye == 1 && m_iCybereye == 1
		&& ( gpGlobals->time >= m_flNextCyberLight || m_flNextCyberLight > gpGlobals->time + CYBEREYE_LIGHT_INTERVAL ) )
	{
		m_flNextCyberLight = gpGlobals->time + CYBEREYE_LIGHT_INTERVAL;

		static const float s_flCyberLightDist[] = { 500, 1100, 1700 };

		UTIL_MakeVectors( pev->v_angle );
		Vector vecSrc = EyePosition( );
		for ( int i = 0; i < (int)ARRAYSIZE( s_flCyberLightDist ); i++ )
		{
			Vector vecEnd = vecSrc + gpGlobals->v_forward * s_flCyberLightDist[i];
			MESSAGE_BEGIN( MSG_ONE_UNRELIABLE, SVC_TEMPENTITY, vecEnd, pev );
				WRITE_BYTE( TE_DLIGHT );
				WRITE_COORD( vecEnd.x );
				WRITE_COORD( vecEnd.y );
				WRITE_COORD( vecEnd.z );
				WRITE_BYTE( 40 );		// radius 400
				WRITE_BYTE( 255 );		// red
				WRITE_BYTE( 0 );
				WRITE_BYTE( 0 );
				WRITE_BYTE( CYBEREYE_LIGHT_LIFE );
				WRITE_BYTE( 1 );		// decay 10 units/s
			MESSAGE_END();
		}
	}

	// SBO 2.0: another fade replaced the cybereye's tint (ScreenFadeSent); it has ended, so the tint comes back
	if ( m_flCyberTintRestore != 0 && gpGlobals->time >= m_flCyberTintRestore )
	{
		m_flCyberTintRestore = 0;
		if ( m_iCanCybereye == 1 && m_iCybereye == 1 && !(m_afPhysicsFlags & PFLAG_OBSERVER) )
			CybereyeTint();
	}

	if ( g_fGameOver )
		goto pt_end;         // intermission or finale

	if (!IsAlive())
		goto pt_end;

	// Handle Tank controlling
	if ( m_pTank != NULL )
	{ // if they've moved too far from the gun,  or selected a weapon, unuse the gun
		if ( m_pTank->OnControls( pev ) && !pev->weaponmodel )
		{  
			m_pTank->Use( this, this, USE_SET, 2 );	// try fire the gun
		}
		else
		{  // they've moved off the platform
			m_pTank->Use( this, this, USE_OFF, 0 );
			m_pTank = NULL;
		}
	}

// do weapon stuff
	ItemPostFrame( );

// check to see if player landed hard enough to make a sound
// falling farther than half of the maximum safe distance, but not as far a max safe distance will
// play a bootscrape sound, and no damage will be inflicted. Fallling a distance shorter than half
// of maximum safe distance will make no sound. Falling farther than max safe distance will play a 
// fallpain sound, and damage will be inflicted based on how far the player fell

	if ( (FBitSet(pev->flags, FL_ONGROUND)) && (pev->health > 0) && m_flFallVelocity >= PLAYER_FALL_PUNCH_THRESHHOLD )
	{
		// ALERT ( at_console, "%f\n", m_flFallVelocity );

		if (pev->watertype == CONTENT_WATER)
		{
			// Did he hit the world or a non-moving entity?
			// BUG - this happens all the time in water, especially when 
			// BUG - water has current force
			// if ( !pev->groundentity || VARS(pev->groundentity)->velocity.z == 0 )
				// EMIT_SOUND(ENT(pev), CHAN_BODY, "player/pl_wade1.wav", 1, ATTN_NORM);
		}
		// SBO 2.0 trigger_safe_fall (Featureful): no damage (nor SBO's broken legs) for a fall through one
		else if ( m_flFallVelocity > PLAYER_MAX_SAFE_FALL_SPEED && !m_bSafeFall )
		{// after this point, we start doing damage
			
			float flFallDamage = g_pGameRules->FlPlayerFallDamage( this );

			// SBO: a bad fall breaks the legs (SBO 2.0: not in godmode)
			if ( flFallDamage > 40 && !FBitSet( pev->flags, FL_GODMODE ) )
			{
				if ( 1 )	// SBO: a conditional ends after the call (pending pop flushed there)
				{
					m_iSboMaxSpeed = 100;
					pev->fov = m_iFOV = 0;	// SBO 2.0: the player's own FOV (default_fov), not 90
					g_engfuncs.pfnSetClientMaxspeed( ENT(pev), 100 );
				}
				ClientPrint( pev, HUD_PRINTCENTER, "Arggg, my legs !" );
				EMIT_SOUND(ENT(pev), CHAN_ITEM, "common/bodysplat.wav", 1, ATTN_NORM);
			}

			if ( flFallDamage > pev->health )
			{//splat
				// note: play on item channel because we play footstep landing on body channel
				EMIT_SOUND(ENT(pev), CHAN_ITEM, "common/bodysplat.wav", 1, ATTN_NORM);
			}

			if ( flFallDamage > 0 )
			{
				TakeDamage(VARS(eoNullEntity), VARS(eoNullEntity), flFallDamage, DMG_FALL ); 
				pev->punchangle.x = 0;
			}
		}

		if ( IsAlive() )
		{
			SetAnimation( PLAYER_WALK );
		}
    }

	if (FBitSet(pev->flags, FL_ONGROUND))
	{		
		if (m_flFallVelocity > 64 && !g_pGameRules->IsMultiplayer())
		{
			CSoundEnt::InsertSound ( bits_SOUND_PLAYER, pev->origin, m_flFallVelocity, 0.2 );
			// ALERT( at_console, "fall %f\n", m_flFallVelocity );
		}
		m_flFallVelocity = 0;
		m_bSafeFall = FALSE;	// SBO 2.0: landed (trigger_safe_fall marks the next fall again)
	}

	// select the proper animation for the player character	
	if ( IsAlive() )
	{
		if (!pev->velocity.x && !pev->velocity.y)
			SetAnimation( PLAYER_IDLE );
		else if ((pev->velocity.x || pev->velocity.y) && (FBitSet(pev->flags, FL_ONGROUND)))
			SetAnimation( PLAYER_WALK );
		else if (pev->waterlevel > 1)
			SetAnimation( PLAYER_WALK );
	}

	StudioFrameAdvance( );
	CheckPowerups(pev);

	UpdatePlayerSound();

	// Track button info so we can detect 'pressed' and 'released' buttons next frame
	m_afButtonLast = pev->button;

pt_end:
#if defined( CLIENT_WEAPONS )
		// Decay timers on weapons
	// go through all of the weapons and make a list of the ones to pack
	for ( int i = 0 ; i < MAX_ITEM_TYPES ; i++ )
	{
		if ( m_rgpPlayerItems[ i ] )
		{
			CBasePlayerItem *pPlayerItem = m_rgpPlayerItems[ i ];

			while ( pPlayerItem )
			{
				CBasePlayerWeapon *gun;

				gun = (CBasePlayerWeapon *)pPlayerItem->GetWeaponPtr();
				
				if ( gun && gun->UseDecrement() )
				{
					gun->m_flNextPrimaryAttack		= max( gun->m_flNextPrimaryAttack - gpGlobals->frametime, -1.0 );
					// halflife #3252: down to -1 s like the primary's, so a secondary shot's lateness is known (FireLateness)
					gun->m_flNextSecondaryAttack	= max( gun->m_flNextSecondaryAttack - gpGlobals->frametime, -1.0 );

					if ( gun->m_flTimeWeaponIdle != 1000 )
					{
						gun->m_flTimeWeaponIdle		= max( gun->m_flTimeWeaponIdle - gpGlobals->frametime, -0.001 );
					}

					if ( gun->pev->fuser1 != 1000 )
					{
						gun->pev->fuser1	= max( gun->pev->fuser1 - gpGlobals->frametime, -0.001 );
					}

					// Only decrement if not flagged as NO_DECREMENT
//					if ( gun->m_flPumpTime != 1000 )
				//	{
				//		gun->m_flPumpTime	= max( gun->m_flPumpTime - gpGlobals->frametime, -0.001 );
				//	}
					
				}

				pPlayerItem = pPlayerItem->m_pNext;
			}
		}
	}

	m_flNextAttack -= gpGlobals->frametime;
	if ( m_flNextAttack < -0.001 )
		m_flNextAttack = -0.001;
	
	if ( m_flNextAmmoBurn != 1000 )
	{
		m_flNextAmmoBurn -= gpGlobals->frametime;
		
		if ( m_flNextAmmoBurn < -0.001 )
			m_flNextAmmoBurn = -0.001;
	}

	if ( m_flAmmoStartCharge != 1000 )
	{
		m_flAmmoStartCharge -= gpGlobals->frametime;
		
		if ( m_flAmmoStartCharge < -0.001 )
			m_flAmmoStartCharge = -0.001;
	}
	

#else
	return;
#endif
}


// checks if the spot is clear of players
BOOL IsSpawnPointValid( CBaseEntity *pPlayer, CBaseEntity *pSpot )
{
	CBaseEntity *ent = NULL;

	if ( !pSpot->IsTriggered( pPlayer ) )
	{
		return FALSE;
	}

	while ( (ent = UTIL_FindEntityInSphere( ent, pSpot->pev->origin, 128 )) != NULL )
	{
		// if ent is a client, don't spawn on 'em
		if ( ent->IsPlayer() && ent != pPlayer )
			return FALSE;
	}

	return TRUE;
}


DLL_GLOBAL CBaseEntity	*g_pLastSpawn;
inline int FNullEnt( CBaseEntity *ent ) { return (ent == NULL) || FNullEnt( ent->edict() ); }

// SBO: the spawn set used by the multispawn rotation (maprules.cpp): 1 (and anything unknown) = info_player_deathmatch,
// 2..5 = info_player_go2..go5.
static const char *SpawnClassForLocate( int iSpawnLocate )
{
	switch ( iSpawnLocate )
	{
	case 2:		return "info_player_go2";
	case 3:		return "info_player_go3";
	case 4:		return "info_player_go4";
	case 5:		return "info_player_go5";
	default:	return "info_player_deathmatch";
	}
}

// SBO 2.1: named spawn sets (multispawn "Spawn set"). A set is every spawn point of the five classes above whose name
// (targetname) is the set's name. While a set is active, players spawn only at its points; while none is, the rotation
// above runs as in SBO 1.38, but a named info_player_deathmatch belongs to its set only (unless every
// info_player_deathmatch has a name).
static BOOL IsSpawnPointClass( CBaseEntity *pEnt )
{
	for ( int i = 1; i <= 5; i++ )
	{
		if ( FClassnameIs( pEnt->pev, SpawnClassForLocate( i ) ) )
			return TRUE;
	}
	return FALSE;
}

static BOOL HasSpawnName( CBaseEntity *pEnt )
{
	return !FStringNull( pEnt->pev->targetname ) && STRING( pEnt->pev->targetname )[0];
}

// what picks the spawn points: a named set, or the rotation's class (skipping named spots or not)
struct SpawnSetFilter
{
	const char	*pszSet;
	const char	*pszClass;
	BOOL		bSkipNamed;
};

static BOOL InSpawnSet( CBaseEntity *pEnt, const SpawnSetFilter &f )
{
	if ( f.pszSet )
		return IsSpawnPointClass( pEnt ) && FStrEq( STRING( pEnt->pev->targetname ), f.pszSet );
	return FClassnameIs( pEnt->pev, f.pszClass ) && !( f.bSkipNamed && HasSpawnName( pEnt ) );
}

// the next spot of the set after pStart (NULL: the first), in entity order as UTIL_FindEntityByClassname; NULL after
// the last one
static CBaseEntity *NextSpawnSpot( CBaseEntity *pStart, const SpawnSetFilter &f )
{
	edict_t *pent = pStart ? pStart->edict() : NULL;
	while ( 1 )
	{
		pent = f.pszSet ? FIND_ENTITY_BY_TARGETNAME( pent, f.pszSet ) : FIND_ENTITY_BY_CLASSNAME( pent, f.pszClass );
		if ( FNullEnt( pent ) )
			return NULL;

		CBaseEntity *pEnt = CBaseEntity::Instance( pent );
		if ( pEnt && InSpawnSet( pEnt, f ) )
			return pEnt;
	}
}

BOOL SpawnSet_HasSpots( const char *pszSet )
{
	SpawnSetFilter f = { pszSet, NULL, FALSE };
	return pszSet && pszSet[0] && NextSpawnSpot( NULL, f ) != NULL;
}

static SpawnSetFilter ActiveSpawnSet( void )
{
	SpawnSetFilter f = { NULL, SpawnClassForLocate( m_SpawnLocate ), FALSE };

	// the named set, if it has spawn points (else the rotation: multispawn printed a developer message)
	if ( !FStringNull( g_iszSpawnSet ) && SpawnSet_HasSpots( STRING( g_iszSpawnSet ) ) )
	{
		f.pszSet = STRING( g_iszSpawnSet );
		return f;
	}

	// a named info_player_deathmatch is skipped, as long as an unnamed one is left
	if ( FStrEq( f.pszClass, "info_player_deathmatch" ) )
	{
		SpawnSetFilter unnamed = { NULL, f.pszClass, TRUE };
		f.bSkipNamed = NextSpawnSpot( NULL, unnamed ) != NULL;
	}
	return f;
}

/*
============
EntSelectSpawnPoint

Returns the entity to spawn at

USES AND SETS GLOBAL g_pLastSpawn
============
*/
edict_t *EntSelectSpawnPoint( CBaseEntity *pPlayer )
{
	CBaseEntity *pSpot;

// choose a info_player_deathmatch point
	if (g_pGameRules->IsCoOp())
	{
		pSpot = UTIL_FindEntityByClassname( g_pLastSpawn, "info_player_coop");
		if ( !FNullEnt(pSpot) )
			goto ReturnSpot;
		pSpot = UTIL_FindEntityByClassname( g_pLastSpawn, "info_player_start");
		if ( !FNullEnt(pSpot) ) 
			goto ReturnSpot;
	}
	else if ( g_pGameRules->IsDeathmatch() )
	{
		// SBO: every game mode (co_, br_, dm) runs here, as gpGlobals->coop is 0. The active spawn set is
		// chosen by m_SpawnLocate (multispawn moves co-op on to info_player_go2..go5), or (SBO 2.1) it is the named
		// set a multispawn with a "Spawn set" made active.
		const SpawnSetFilter set = ActiveSpawnSet();

		// HL25: pick the start spot over the whole spawn set. The first spawn on a map (and, for SBO, the first one
		// after multispawn moved to another set) no longer only uses the first 5 spots of the set; after that, step
		// 1..9 spots on from the last one (was 1..5).
		int nNumRandomSpawnsToTry = 10;

		pSpot = g_pLastSpawn;
		if ( FNullEnt( pSpot ) || !InSpawnSet( pSpot, set ) )
		{
			int nNumSpawnPoints = 0;
			CBaseEntity *pEnt = NextSpawnSpot( NULL, set );
			while ( pEnt != NULL )
			{
				nNumSpawnPoints++;
				pEnt = NextSpawnSpot( pEnt, set );
			}
			// HL25 uses RANDOM_LONG(1, count - 1) here, which never picks the last spot and is invalid for a set
			// of one; RANDOM_LONG(1, count) from the start of the list picks any spot of the set.
			nNumRandomSpawnsToTry = nNumSpawnPoints + 1;
			pSpot = NULL;
		}

		// Randomize the start spot
		if ( nNumRandomSpawnsToTry > 1 )
		{
			for ( int i = RANDOM_LONG( 1, nNumRandomSpawnsToTry - 1 ); i > 0; i-- )
				pSpot = NextSpawnSpot( pSpot, set );
		}
		if ( FNullEnt( pSpot ) )  // skip over the null point
			pSpot = NextSpawnSpot( pSpot, set );

		CBaseEntity *pFirstSpot = pSpot;

		// try every spot of the set, starting at the random one, for one that is clear of players
		do 
		{
			if ( pSpot )
			{
				// check if pSpot is valid
				if ( IsSpawnPointValid( pPlayer, pSpot ) )
				{
					if ( pSpot->pev->origin == Vector( 0, 0, 0 ) )
					{
						pSpot = NextSpawnSpot( pSpot, set );
						continue;
					}

					// if so, go to pSpot
					goto ReturnSpot;
				}
			}
			// increment pSpot
			pSpot = NextSpawnSpot( pSpot, set );
		} while ( pSpot != pFirstSpot ); // loop if we're not back to the start

		// we haven't found a place to spawn yet, so spawn at the first spawn point
		// SBO: no longer shoves the players already standing there (SBO 1.38 pushed them with a stale v_forward,
		// several times at round start; HL kills them instead)
		if ( !FNullEnt( pSpot ) )
			goto ReturnSpot;
	}

	// If startspot is set, (re)spawn there.
	if ( FStringNull( gpGlobals->startspot ) || !strlen(STRING(gpGlobals->startspot)))
	{
		pSpot = UTIL_FindEntityByClassname(NULL, "info_player_start");
		if ( !FNullEnt(pSpot) )
			goto ReturnSpot;
	}
	else
	{
		pSpot = UTIL_FindEntityByTargetname( NULL, STRING(gpGlobals->startspot) );
		if ( !FNullEnt(pSpot) )
			goto ReturnSpot;
	}

ReturnSpot:
	if ( FNullEnt( pSpot ) )
	{
		ALERT(at_error, "PutClientInServer: no info_player_start on level");
		return INDEXENT(0);
	}

	g_pLastSpawn = pSpot;
	return pSpot->edict();
}

void CBasePlayer::Spawn( void )
{
	pev->classname		= MAKE_STRING("player");
	pev->health			= m_iSboHealth;
	pev->armorvalue		= 0;
	pev->takedamage		= DAMAGE_AIM;
	pev->solid			= SOLID_SLIDEBOX;
	pev->movetype		= MOVETYPE_WALK;
	pev->max_health		= 100;
	pev->flags		   &= FL_PROXY | FL_FAKECLIENT;	// keep proxy and fakeclient flags set by engine (halflife-updated, halflife #3256)
	pev->flags		   |= FL_CLIENT;

	// SBO 2.0: a respawned player looks through his own eyes, unfrozen (a trigger_camera still running lets go)
	if ( m_hViewEntity != NULL )
		ResetViewEntity();
	m_bTriggerFrozen	= FALSE;			// SBO 2.0: a trigger_playerfreeze freeze ends with a respawn (Spawn clears FL_FROZEN)
	pev->air_finished	= gpGlobals->time + 12;
	pev->dmg			= 2;				// initial water damage
	pev->effects		= 0;
	pev->deadflag		= DEAD_NO;
	pev->dmg_take		= 0;
	pev->dmg_save		= 0;
	pev->friction		= 1.0;
	pev->gravity		= 1.0;
	m_bitsHUDDamage		= -1;
	m_bitsDamageType	= 0;
	m_afPhysicsFlags	= 0;
	m_fLongJump			= FALSE;// no longjump module. 

	g_engfuncs.pfnSetPhysicsKeyValue( edict(), "slj", "0" );
	g_engfuncs.pfnSetPhysicsKeyValue( edict(), "hl", "1" );
	g_engfuncs.pfnSetPhysicsKeyValue( edict(), "bj", UTIL_dtos1( sv_allowbunnyhopping.value != 0 ? 1 : 0 ) );	// halflife-updated
	g_engfuncs.pfnSetPhysicsKeyValue( edict(), "ia", UTIL_dtos1( InfiniteAmmo() ? 1 : 0 ) );	// sv_infinite_ammo for the client's weapon prediction
	// SBO 2.0: player_capabilities, player_speed and player_flicker end with the life
	m_iSuppressedCaps = -1;
	SetSuppressedCaps( 0 );
	m_flSpeedOverride = 0;
	m_bSpeedOverrideAbsolute = FALSE;
	m_flSpeedApplied = -1;
	m_bFlashlightFlicker = FALSE;
	m_bFlickerDark = FALSE;
	m_bFastMove = FALSE;	// SBO 2.0: the cheats end at respawn (impulse 212, cheat_commands.cpp)
	m_flFastMoveScale = 0;
	m_bCheatUnkillable = FALSE;
	m_bCheatInfiniteAir = FALSE;
	m_bCheatInfiniteArmor = FALSE;
	g_engfuncs.pfnSetClientMaxspeed( edict(), 300 );

	// SBO: drop the morph powers
	if ( m_iCloak == 1 )
		Cloak();
	else
		m_iCloak = 0;

	if ( m_iCybereye == 1 )
		Cybereye();
	else
		m_iCybereye = 0;

	pev->fov = m_iFOV				= 0;// init field of view.
	m_iClientFOV		= -1; // make sure fov reset is sent

	// reset FOV
	pev->fov = m_iFOV = m_iClientFOV = 0;
	MESSAGE_BEGIN( MSG_ONE, gmsgSetFOV, NULL, pev );
		WRITE_BYTE(0);
	MESSAGE_END();

	m_flNextDecalTime	= 0;// let this player decal as soon as he spawns.

	m_flgeigerDelay = gpGlobals->time + 2.0;	// wait a few seconds until user-defined message registrations
												// are recieved by all clients
	
	m_flTimeStepSound	= 0;
	m_iStepLeft = 0;
	m_flFieldOfView		= 0.5;// some monsters use this to determine whether or not the player is looking at them.

	m_bloodColor	= BLOOD_COLOR_RED;
	m_flNextAttack	= UTIL_WeaponTimeBase();
	StartSneaking();

	m_iFlashBattery = 99;
	m_flFlashLightTime = 1; // force first message

// dont let uninitialized value here hurt the player
	m_flFallVelocity = 0;

	g_pGameRules->SetDefaultPlayerTeam( this );
	g_pGameRules->GetPlayerSpawnSpot( this );
	AfkIgnoreInput();	// SBO 2.0 AFK: the spawn turns the view (fixangle), that is no activity

    SET_MODEL(ENT(pev), "models/player.mdl");
    g_ulModelIndexPlayer = pev->modelindex;
	pev->sequence		= LookupActivity( ACT_IDLE );

	if ( FBitSet(pev->flags, FL_DUCKING) ) 
		UTIL_SetSize(pev, VEC_DUCK_HULL_MIN, VEC_DUCK_HULL_MAX);
	else
		UTIL_SetSize(pev, VEC_HULL_MIN, VEC_HULL_MAX);

    pev->view_ofs = VEC_VIEW;
	Precache();
	m_HackedGunPos		= Vector( 0, 32, 0 );

	if ( m_iPlayerSound == SOUNDLIST_EMPTY )
	{
		ALERT ( at_console, "Couldn't alloc player sound slot!\n" );
	}

	m_fNoPlayerSound = FALSE;// normal sound behavior.

	m_pLastItem = NULL;
	m_fInitHUD = TRUE;
	m_iClientHideHUD = -1;  // force this to be recalculated
	m_fWeapon = FALSE;
	m_pClientActiveItem = NULL;
	m_iClientBattery = -1;
	m_iClientSuppressedCaps = -1;	// SBO 2.0 (Featureful): the Capability message after InitHUD
	m_ClientSndRoomtype = -1;	// halflife-updated: resend the room type

	// reset all ammo values to 0
	for ( int i = 0; i < MAX_AMMO_SLOTS; i++ )
	{
		m_rgAmmo[i] = 0;
		m_rgAmmoLast[i] = 0;  // client ammo values also have to be reset  (the death hud clear messages does on the client side)
	}

	m_lastx = m_lasty = 0;
	
	m_iChatFlood = 0;
	m_flNextChatTime = 0;	// not gpGlobals->time: Host_Say uses the engine's real time
	for ( int iHit = 0; iHit < SBO_HITMSG_COUNT; iHit++ )
		m_flSboHitMsgTime[iHit] = 0;	// chat-vgui2: hit messages show again after a (re)spawn

	// ReGameDLL_CS CBasePlayer::Spawn: leave any spectator mode (iuser1-3, target, view entity) before the mode's
	// PlayerSpawn, which may start observing again
	StopObserver();

	// and with it the HUD parts StartObserver hid (ReGameDLL_CS CBasePlayer::Spawn); the round modes' PlayerSpawn set
	// them again for their observers, plain multiplayer left them hidden after the death camera
	m_iHideHUD &= ~( HIDEHUD_WEAPONS | HIDEHUD_FLASHLIGHT | HIDEHUD_HEALTH );

	g_pGameRules->PlayerSpawn( this );

	EnvSky_PlayerSpawn( entindex(), pev->origin + pev->view_ofs );	// SBO 2.3: the 3D sky of the place he spawns at

	SboScoreboard_Update( this );	// chat-vgui2: scoreboard category (in play / observer) after the mode's spawn

	Tutor_PlayerSpawned( this );	// env_tutor "Show on player spawn" (queued: sent once the client ran InitHUD)
	HudHint_PlayerSpawned( this );	// env_hudhint "Show on player spawn" (sent once the client ran InitHUD)

	// SBO: the map's particle emitters, again with every spawn (the client starts its list over)
	SendParticleEmitters();

	// SBO 2.0: meteo_particules (1.38 rain/snow) is now a CS 1.6 weather entity (meteoentity.cpp, WeatherVol_SendAll)
}

/*
=========================================================
SendParticleEmitters

SBO: the map's flame and smoke emitters (Flamme_particules, Fumee_particules), which the client draws itself
(cl_dll hud_flamme.cpp, hud_fumee.cpp, particules.cpp). PlayerSpawn empties the client's lists, then one FlammePos /
FumeePos per emitter fills them.

SBO sent this from CBasePlayer::Spawn only. The Spawn of ClientPutInServer runs while the client is still signing
on (no user message of it shows on the client: the SDK sends a joining client's state from UpdateClientData), so a
client had the emitters from its second spawn on: the respawn ending the loadout menus, a round's spawn. A player
who stays in the menus, or (SBO 2.0) joins the map in spectator mode and is never spawned again, had none. So
UpdateClientData sends it too, with the client's first InitHUD on the map.
=========================================================
*/
void CBasePlayer :: SendParticleEmitters( void )
{
	MESSAGE_BEGIN( MSG_ONE, gmsgPlayerSpawn, NULL, pev );
		WRITE_BYTE( 1 );
	MESSAGE_END();

	// the emitters and their state (on / off), numbered in map order per class (StateFlamme / StateFumee: the id)
	CBaseEntity *pEntity = NULL;
	int iCount = 0;
	int f1, f2, f3, f4, f5, f6, f7, f8, f9, f10;

	while ( (pEntity = UTIL_FindEntityByClassname( pEntity, "Flamme_particules" )) != NULL )
	{
		if ( pEntity )
		{
			pEntity->GetInformation( f1, f2, f3, f4, f5, f6, f7, f8, f9, f10 );
			MESSAGE_BEGIN( MSG_ONE, gmsgFlammePosition, NULL, pev );
				WRITE_COORD( pEntity->GetPosition().x );
				WRITE_COORD( pEntity->GetPosition().y );
				WRITE_COORD( pEntity->GetPosition().z );
				WRITE_SHORT( f1 );
				WRITE_SHORT( f2 );
				WRITE_SHORT( f3 );
				WRITE_SHORT( f4 );
				WRITE_SHORT( f5 );
				WRITE_SHORT( f6 );
				WRITE_SHORT( f7 );
				WRITE_SHORT( f8 );
				WRITE_SHORT( f9 );
				WRITE_SHORT( iCount );
				WRITE_SHORT( f10 );
			MESSAGE_END();
			iCount++;
		}
	}

	pEntity = NULL;
	iCount = 0;
	int s1, s2, s3, s4, s5, s6, s7, s8, s9, s10, s11, s12, s13, s14, s15;

	while ( (pEntity = UTIL_FindEntityByClassname( pEntity, "Fumee_particules" )) != NULL )
	{
		if ( pEntity )
		{
			pEntity->GetInformation( s1, s2, s3, s4, s5, s6, s7, s8, s9, s10, s11, s12, s13, s14, s15 );
			MESSAGE_BEGIN( MSG_ONE, gmsgFumeePosition, NULL, pev );
				WRITE_COORD( pEntity->GetPosition().x );
				WRITE_COORD( pEntity->GetPosition().y );
				WRITE_COORD( pEntity->GetPosition().z );
				WRITE_SHORT( s1 );
				WRITE_SHORT( s2 );
				WRITE_SHORT( s3 );
				WRITE_SHORT( s4 );
				WRITE_SHORT( s5 );
				WRITE_SHORT( s6 );
				WRITE_BYTE( s7 );
				WRITE_BYTE( s8 );
				WRITE_SHORT( s9 );
				WRITE_SHORT( s10 );
				WRITE_SHORT( s11 );
				WRITE_BYTE( s12 );
				WRITE_BYTE( s13 );
				WRITE_BYTE( s14 );
				WRITE_BYTE( iCount );
				WRITE_BYTE( s15 );
			MESSAGE_END();
			iCount++;
		}
	}
}


void CBasePlayer :: Precache( void )
{
	// in the event that the player JUST spawned, and the level node graph
	// was loaded, fix all of the node graph pointers before the game starts.
	
	// !!!BUGBUG - now that we have multiplayer, this needs to be moved!
	if ( WorldGraph.m_fGraphPresent && !WorldGraph.m_fGraphPointersSet )
	{
		if ( !WorldGraph.FSetGraphPointers() )
		{
			ALERT ( at_console, "**Graph pointers were not set!\n");
		}
		else
		{
			ALERT ( at_console, "**Graph Pointers Set!\n" );
		} 
	}

	// SOUNDS / MODELS ARE PRECACHED in ClientPrecache() (game specific)
	// because they need to precache before any clients have connected

	// init geiger counter vars during spawn and each time
	// we cross a level transition

	m_flgeigerRange = 1000;
	m_igeigerRangePrev = 1000;

	m_bitsDamageType = 0;
	m_bitsHUDDamage = -1;

	m_iClientBattery = -1;
	m_iClientSuppressedCaps = -1;	// SBO 2.0 (Featureful): the Capability message again
	m_iClientCheats = -1;	// SBO 2.1: the Cheats message again

	m_iTrain |= TRAIN_NEW;	// halflife-updated (halflife #3064): keep the train state so the train HUD is restored

	// Make sure any necessary user messages have been registered
	LinkUserMessages();

	m_iUpdateTime = 5;  // won't update for 1/2 a second

	if ( gInitHUD )
		m_fInitHUD = TRUE;
}


int CBasePlayer::Save( CSave &save )
{
	if ( !CBaseMonster::Save(save) )
		return 0;

	return save.WriteFields( "PLAYER", this, m_playerSaveData, ARRAYSIZE(m_playerSaveData) );
}


//
// Marks everything as new so the player will resend this to the hud.
//
void CBasePlayer::RenewItems(void)
{

}


int CBasePlayer::Restore( CRestore &restore )
{
	if ( !CBaseMonster::Restore(restore) )
		return 0;

	int status = restore.ReadFields( "PLAYER", this, m_playerSaveData, ARRAYSIZE(m_playerSaveData) );

	SAVERESTOREDATA *pSaveData = (SAVERESTOREDATA *)gpGlobals->pSaveData;
	// landmark isn't present.
	if ( !pSaveData->fUseLandmark )
	{
		ALERT( at_console, "No Landmark:%s\n", pSaveData->szLandmarkName );

		// default to normal spawn
		edict_t* pentSpawnSpot = EntSelectSpawnPoint( this );
		pev->origin = VARS(pentSpawnSpot)->origin + Vector(0,0,1);
		pev->angles = VARS(pentSpawnSpot)->angles;
	}
	pev->v_angle.z = 0;	// Clear out roll
	pev->angles = pev->v_angle;

	pev->fixangle = TRUE;           // turn this way immediately

	// halflife-updated: resend the room type, and reset it on a level change
	m_ClientSndRoomtype = -1;

	if ( !FStrEq( pSaveData->szCurrentMapName, STRING( gpGlobals->mapname ) ) )
	{
		m_SndRoomtype = 0;
	}

// Copied from spawn() for now
	m_bloodColor	= BLOOD_COLOR_RED;

    g_ulModelIndexPlayer = pev->modelindex;

	if ( FBitSet(pev->flags, FL_DUCKING) ) 
	{
		// Use the crouch HACK
		//FixPlayerCrouchStuck( edict() );
		// Don't need to do this with new player prediction code.
		UTIL_SetSize(pev, VEC_DUCK_HULL_MIN, VEC_DUCK_HULL_MAX);
	}
	else
	{
		UTIL_SetSize(pev, VEC_HULL_MIN, VEC_HULL_MAX);
	}

	g_engfuncs.pfnSetPhysicsKeyValue( edict(), "hl", "1" );

	if ( m_fLongJump )
	{
		g_engfuncs.pfnSetPhysicsKeyValue( edict(), "slj", "1" );
	}
	else
	{
		g_engfuncs.pfnSetPhysicsKeyValue( edict(), "slj", "0" );
	}

	RenewItems();

	// HL25: Resync ammo data so you can reload - Solokiller
	TabulateAmmo();

#if defined( CLIENT_WEAPONS )
	// HACK:	This variable is saved/restored in CBaseMonster as a time variable, but we're using it
	//			as just a counter.  Ideally, this needs its own variable that's saved as a plain float.
	//			Barring that, we clear it out here instead of using the incorrect restored time value.
	m_flNextAttack = UTIL_WeaponTimeBase();
#endif

	return status;
}



void CBasePlayer::SelectNextItem( int iItem )
{
	CBasePlayerItem *pItem;

	pItem = m_rgpPlayerItems[ iItem ];
	
	if (!pItem)
		return;

	if (pItem == m_pActiveItem)
	{
		// select the next one in the chain
		pItem = m_pActiveItem->m_pNext; 
		if (! pItem)
		{
			return;
		}

		CBasePlayerItem *pLast;
		pLast = pItem;
		while (pLast->m_pNext)
			pLast = pLast->m_pNext;

		// relink chain
		pLast->m_pNext = m_pActiveItem;
		m_pActiveItem->m_pNext = NULL;
		m_rgpPlayerItems[ iItem ] = pItem;
	}

	ResetAutoaim( );

	// FIX, this needs to queue them up and delay
	if (m_pActiveItem)
	{
		m_pActiveItem->Holster( );
	}
	
	m_pActiveItem = pItem;

	if (m_pActiveItem)
	{
		m_pActiveItem->Deploy( );
		m_pActiveItem->UpdateItemInfo( );
	}
}

void CBasePlayer::SelectItem(const char *pstr)
{
	if (!pstr)
		return;

	CBasePlayerItem *pItem = NULL;

	for (int i = 0; i < MAX_ITEM_TYPES; i++)
	{
		if (m_rgpPlayerItems[i])
		{
			pItem = m_rgpPlayerItems[i];
	
			while (pItem)
			{
				if (FClassnameIs(pItem->pev, pstr))
					break;
				pItem = pItem->m_pNext;
			}
		}

		if (pItem)
			break;
	}

	if (!pItem)
		return;

	
	if (pItem == m_pActiveItem)
		return;

	ResetAutoaim( );

	// FIX, this needs to queue them up and delay
	if (m_pActiveItem)
		m_pActiveItem->Holster( );
	
	m_pLastItem = m_pActiveItem;
	m_pActiveItem = pItem;

	if (m_pActiveItem)
	{
		m_pActiveItem->Deploy( );
		m_pActiveItem->UpdateItemInfo( );
	}
}


void CBasePlayer::SelectLastItem(void)
{
	if (!m_pLastItem)
	{
		return;
	}

	if ( m_pActiveItem && !m_pActiveItem->CanHolster() )
	{
		return;
	}

	ResetAutoaim( );

	// FIX, this needs to queue them up and delay
	if (m_pActiveItem)
		m_pActiveItem->Holster( );
	
	CBasePlayerItem *pTemp = m_pActiveItem;
	m_pActiveItem = m_pLastItem;
	m_pLastItem = pTemp;
	m_pActiveItem->m_ForceSendAnimations = TRUE;	// halflife-updated: lastinv isn't predicted, send the draw animation
	m_pActiveItem->Deploy( );
	m_pActiveItem->m_ForceSendAnimations = FALSE;
	m_pActiveItem->UpdateItemInfo( );
}

//==============================================
// EquipWeapon - halflife-updated (HLU #134): bring the active weapon back after
// using a func_tank; if it can't be deployed (e.g. empty), switch to the next best one
//==============================================
void CBasePlayer::EquipWeapon( void )
{
	if ( !m_pActiveItem )
		return;

	if ( !FStringNull( pev->viewmodel ) || !FStringNull( pev->weaponmodel ) )
	{
		// Already have a weapon equipped and deployed.
		return;
	}

	// Have a weapon equipped, but not deployed.
	if ( m_pActiveItem->CanDeploy() && m_pActiveItem->Deploy() )
	{
		return;
	}

	// Couldn't deploy it, find a suitable alternative.
	g_pGameRules->GetNextBestWeapon( this, m_pActiveItem );
}

//==============================================
// HasWeapons - do I have any weapons at all?
//==============================================
BOOL CBasePlayer::HasWeapons( void )
{
	int i;

	for ( i = 0 ; i < MAX_ITEM_TYPES ; i++ )
	{
		if ( m_rgpPlayerItems[ i ] )
		{
			return TRUE;
		}
	}

	return FALSE;
}

void CBasePlayer::SelectPrevItem( int iItem )
{
}


const char *CBasePlayer::TeamID( void )
{
	if ( pev == NULL )		// Not fully connected yet
		return "";

	// return their team name
	return m_szTeamName;
}


//==============================================
// !!!UNDONE:ultra temporary SprayCan entity to apply
// decal frame at a time. For PreAlpha CD
//==============================================
class CSprayCan : public CBaseEntity
{
public:
	void	Spawn ( entvars_t *pevOwner );
	void	Think( void );

	virtual int	ObjectCaps( void ) { return FCAP_DONT_SAVE; }
};

void CSprayCan::Spawn ( entvars_t *pevOwner )
{
	pev->origin = pevOwner->origin + Vector ( 0 , 0 , 32 );
	pev->angles = pevOwner->v_angle;
	pev->owner = ENT(pevOwner);
	pev->frame = 0;

	pev->nextthink = gpGlobals->time + 0.1;
	EMIT_SOUND(ENT(pev), CHAN_VOICE, "player/sprayer.wav", 1, ATTN_NORM);
}

void CSprayCan::Think( void )
{
	TraceResult	tr;	
	int playernum;
	int nFrames;
	CBasePlayer *pPlayer;
	
	pPlayer = (CBasePlayer *)GET_PRIVATE(pev->owner);

	if (pPlayer)
		nFrames = pPlayer->GetCustomDecalFrames();
	else
		nFrames = -1;

	playernum = ENTINDEX(pev->owner);
	
	// ALERT(at_console, "Spray by player %i, %i of %i\n", playernum, (int)(pev->frame + 1), nFrames);

	UTIL_MakeVectors(pev->angles);
	UTIL_TraceLine ( pev->origin, pev->origin + gpGlobals->v_forward * 128, ignore_monsters, pev->owner, & tr);

	// No customization present.
	if (nFrames == -1)
	{
		UTIL_DecalTrace( &tr, DECAL_LAMBDA6 );
		UTIL_Remove( this );
	}
	else
	{
		UTIL_PlayerDecalTrace( &tr, playernum, pev->frame, TRUE );
		// Just painted last custom frame.
		if ( pev->frame++ >= (nFrames - 1))
			UTIL_Remove( this );
	}

	pev->nextthink = gpGlobals->time + 0.1;
}

class	CBloodSplat : public CBaseEntity
{
public:
	void	Spawn ( entvars_t *pevOwner );
	void	Spray ( void );
};

void CBloodSplat::Spawn ( entvars_t *pevOwner )
{
	pev->origin = pevOwner->origin + Vector ( 0 , 0 , 32 );
	pev->angles = pevOwner->v_angle;
	pev->owner = ENT(pevOwner);

	SetThink ( &CBloodSplat::Spray );
	pev->nextthink = gpGlobals->time + 0.1;
}

void CBloodSplat::Spray ( void )
{
	TraceResult	tr;	
	
	if ( g_Language != LANGUAGE_GERMAN )
	{
		UTIL_MakeVectors(pev->angles);
		UTIL_TraceLine ( pev->origin, pev->origin + gpGlobals->v_forward * 128, ignore_monsters, pev->owner, & tr);

		UTIL_BloodDecalTrace( &tr, BLOOD_COLOR_RED );
	}
	SetThink ( &CBloodSplat::SUB_Remove );
	pev->nextthink = gpGlobals->time + 0.1;
}

//==============================================



void CBasePlayer::GiveNamedItem( const char *pszName )
{
	edict_t	*pent;

	// fix: observers get no items; check before creating the entity, else every call left an unspawned entity behind
	if ( m_afPhysicsFlags & PFLAG_OBSERVER )
		return;

	int istr = MAKE_STRING(pszName);

	pent = CREATE_NAMED_ENTITY(istr);
	if ( FNullEnt( pent ) )
	{
		ALERT ( at_console, "NULL Ent in GiveNamedItem!\n" );
		return;
	}

	// halflife-updated PR #231: not drawn, so the item doesn't flash in the player's view for a frame before it's picked up
	VARS( pent )->effects |= EF_NODRAW;
	VARS( pent )->origin = pev->origin;
	pent->v.spawnflags |= SF_NORESPAWN;

	DispatchSpawn( pent );
	DispatchTouch( pent, ENT( pev ) );
}



CBaseEntity *FindEntityForward( CBaseEntity *pMe )
{
	TraceResult tr;

	UTIL_MakeVectors(pMe->pev->v_angle);
	UTIL_TraceLine(pMe->pev->origin + pMe->pev->view_ofs,pMe->pev->origin + pMe->pev->view_ofs + gpGlobals->v_forward * 8192,dont_ignore_monsters, pMe->edict(), &tr );
	if ( tr.flFraction != 1.0 && !FNullEnt( tr.pHit) )
	{
		CBaseEntity *pHit = CBaseEntity::Instance( tr.pHit );
		return pHit;
	}
	return NULL;
}


BOOL CBasePlayer :: FlashlightIsOn( void )
{
	// SBO 2.0: a flickering flashlight (player_flicker) is on while its light is off for a moment
	return FBitSet(pev->effects, EF_DIMLIGHT) || m_bFlickerDark;
}


void CBasePlayer :: FlashlightTurnOn( void )
{
	if ( !g_pGameRules->FAllowFlashlight() )
	{
		return;
	}

	if ( (pev->weapons & (1<<WEAPON_SUIT)) )
	{
		// SBO 2.0: the click plays on CHAN_ITEM (ReGameDLL), so it never replaces the held weapon's CHAN_WEAPON
		// sound (the chainsaw's running loop, which a toggle on CHAN_WEAPON stopped for good)
		EMIT_SOUND_DYN( ENT(pev), CHAN_ITEM, SOUND_FLASHLIGHT_ON, 1.0, ATTN_NORM, 0, PITCH_NORM );
		SetBits(pev->effects, EF_DIMLIGHT);
		MESSAGE_BEGIN( MSG_ONE, gmsgFlashlight, NULL, pev );
		WRITE_BYTE(1);
		WRITE_BYTE(m_iFlashBattery);
		MESSAGE_END();

		m_flFlashLightTime = FLASH_DRAIN_TIME + gpGlobals->time;

	}
}


void CBasePlayer :: FlashlightTurnOff( void )
{
	EMIT_SOUND_DYN( ENT(pev), CHAN_ITEM, SOUND_FLASHLIGHT_OFF, 1.0, ATTN_NORM, 0, PITCH_NORM );	// SBO 2.0: CHAN_ITEM, as in FlashlightTurnOn
    ClearBits(pev->effects, EF_DIMLIGHT);
	m_bFlickerDark = FALSE;	// SBO 2.0: player_flicker
	MESSAGE_BEGIN( MSG_ONE, gmsgFlashlight, NULL, pev );
	WRITE_BYTE(0);
	WRITE_BYTE(m_iFlashBattery);
	MESSAGE_END();

	m_flFlashLightTime = FLASH_CHARGE_TIME + gpGlobals->time;

}

static BOOL s_fForcedClientUpdate = FALSE;	// UpdateClientData runs for ForceClientDllUpdate ("fullupdate")

/*
===============
ForceClientDllUpdate

When recording a demo, we need to have the server tell us the entire client state
so that the client side .dll can behave correctly.
Reset stuff so that the state is transmitted.
===============
*/
void CBasePlayer :: ForceClientDllUpdate( void )
{
	m_iClientHealth  = -1;
	m_iClientBattery = -1;
	m_iClientSuppressedCaps = -1;	// SBO 2.0 (Featureful): the Capability message again
	m_iClientCheats = -1;	// SBO 2.1: the Cheats message again
	// halflife-updated (HLU #147): the client's ResetHUD clears the hidden HUD parts and the ammo counts,
	// resend them too (fullupdate used to leave the HUD hidden or the ammo at 0)
	m_iClientHideHUD = -1;
	m_iClientFOV = -1;
	m_iSpecInfoTarget = -1;	// SBO 2.0: resend the watched player's state (Observer_SendTargetInfo)
	for ( int i = 0; i < MAX_AMMO_SLOTS; i++ )
		m_rgAmmoLast[i] = 0;
	m_ClientSndRoomtype = -1;	// halflife-updated: resend the room type
	m_iTrain |= TRAIN_NEW;  // Force new train message.
	m_fWeapon = FALSE;          // Force weapon send
	m_fKnownItem = FALSE;    // Force weaponinit messages.
	m_fInitHUD = TRUE;		// Force HUD gmsgResetHUD message

	// SBO 2.0: in the game already (else UpdateClientData runs the game rules' InitHUD below, which sends all of it)
	const BOOL fResendGameHUD = m_fGameHUDInitialized;

	// Now force all the necessary messages
	//  to be sent.
	s_fForcedClientUpdate = fResendGameHUD;
	UpdateClientData();
	s_fForcedClientUpdate = FALSE;

	// SBO 2.0: what a client gets once when it enters the game, again (messages only): the scoreboard, the round
	// line, the spectator timer, who spectates / is AFK (the game rules' ResendHUD), the map's particle
	// emitters and world screens. The fog, the weather and the game_timer state went out with the ResetHUD above.
	if ( fResendGameHUD )
	{
		g_pGameRules->ResendHUD( this );
		SendParticleEmitters();
		SendQueue_StartAll( this );	// SBO 2.0: the env_particle systems, env_static props, point_worldtext texts, world screens (a demo started mid-map gets them)
		MoveWith_ClientHUDInit();	// SBO 2.0 movewith: looping sounds of moving ambient_generics
		MsgBox_SendAll( this );	// game_messagebox: the open boxes (the client replaces a box it has)
		Overlay_SendAll( this );	// SBO 2.0: env_overlay: what the player's channels show (the client replaces a channel)
	}
}

/*
=========================================================
SendFog

The Fog message (ReGameDLL_CS CBasePlayer::UpdateClientData, cs16-client MsgFunc_Fog): the fog of the env_fogzone the
player is in, else that of the map's first env_fog that is on, else none (density 0). Sent with the HUD, when the zone
changes and when an env_fog is switched (CClientFog::Use).
=========================================================
*/
void CBasePlayer :: SendFog( void )
{
	CClientFog *pFog = static_cast<CClientFog *>( (CBaseEntity *)m_hFogZone );

	m_bInFogZone = ( pFog != NULL );

	// PROTOTYPE (docs/WEATHER.md "env_fogzone prototype"): the client has the zones (FogZone) and makes their fog
	// itself, by how deep the view is inside; this message only carries the map's env_fog. 0: the zone's fog is
	// sent here again when the player enters it (the client's FogZone drawing must be off as well: tri.cpp).
#define FOGZONE_CLIENT_SIDE	1
#if FOGZONE_CLIENT_SIDE
	pFog = NULL;
#endif

	// SBO 2.0: the first env_fog that is on (Spirit of Half-Life: env_fog is switched on and off, triggers.cpp)
	if ( !pFog )
	{
		CBaseEntity *pEntity = NULL;
		while ( ( pEntity = UTIL_FindEntityByClassname( pEntity, "env_fog" ) ) != NULL )
		{
			if ( FBitSet( pEntity->pev->spawnflags, SF_FOG_ACTIVE ) )
			{
				pFog = static_cast<CClientFog *>( pEntity );
				break;
			}
		}
	}

	int r = 0, g = 0, b = 0;

	union
	{
		float f;
		char b[4];
	} density;

	density.f = 0;

	if ( pFog )
	{
		auto ClampColor = []( float flValue ) { int i = (int)flValue; return i < 0 ? 0 : ( i > 255 ? 255 : i ); };
		r = ClampColor( pFog->pev->rendercolor[0] );
		g = ClampColor( pFog->pev->rendercolor[1] );
		b = ClampColor( pFog->pev->rendercolor[2] );

		density.f = pFog->m_fDensity;
	}

	MESSAGE_BEGIN( MSG_ONE, gmsgFog, NULL, pev );
		WRITE_BYTE( r );
		WRITE_BYTE( g );
		WRITE_BYTE( b );
		WRITE_BYTE( density.b[0] );
		WRITE_BYTE( density.b[1] );
		WRITE_BYTE( density.b[2] );
		WRITE_BYTE( density.b[3] );
	MESSAGE_END();
}

/*
=========================================================
UpdateFogZone

env_fogzone (XDM environment.cpp CEnvFogZone::Touch: "update fog params once when the player enters the zone"). Runs
once per move of the player (PostThink). The engine has no end of touch: a zone that did not touch the player since
the last run was left, and the map's fog comes back. m_hFogZoneTouch is read and cleared here only (as ReGameDLL_CS
CUnifiedSignals::Update), and every move has one pass of touches, so it does not matter where in the move they run.
=========================================================
*/
#define FOGZONE_CHECK_INTERVAL	0.25	// free observers: seconds between two searches (the client fades the fog over 1 s)

void CBasePlayer :: UpdateFogZone( void )
{
	CBaseEntity *pZone = m_hFogZoneTouch;

	m_hFogZoneTouch = NULL;

	if ( IsObserver() && ( pev->iuser1 == OBS_IN_EYE || pev->iuser1 == OBS_CHASE_LOCKED || pev->iuser1 == OBS_CHASE_FREE ) )
	{
		// spectator modes attached to a player: what that player has
		CBaseEntity *pTarget = m_hObserverTarget;

		pZone = NULL;

		if ( pTarget && pTarget != this && pTarget->IsPlayer() )
			pZone = ((CBasePlayer *)pTarget)->m_hFogZone;
	}
	else if ( IsObserver() && pev->iuser1 != OBS_ROAMING )
	{
		pZone = NULL;	// the map modes (a view of the whole map from above): the map's fog
	}
	else if ( IsObserver() || ( m_afPhysicsFlags & PFLAG_OBSERVER ) )
	{
		// free cameras, roaming observers and SBO's waiting players: observers are not solid and touch no trigger, so
		// look for the zone the view is in, a few times per second and only on maps that have one
		if ( !g_fFogZones )
		{
			pZone = NULL;
		}
		else
		{
			if ( m_flNextFogZoneCheck > gpGlobals->time && m_flNextFogZoneCheck <= gpGlobals->time + FOGZONE_CHECK_INTERVAL )
				return;

			m_flNextFogZoneCheck = gpGlobals->time + FOGZONE_CHECK_INTERVAL;

			Vector vecView = pev->origin + pev->view_ofs;

			// overlapping zones, as for players: the one the view is in already stays
			pZone = m_hFogZone;

			if ( !pZone || !((CEnvFogZone *)pZone)->IsPointInside( vecView ) )
			{
				pZone = NULL;

				CBaseEntity *pEntity = NULL;
				while ( ( pEntity = UTIL_FindEntityByClassname( pEntity, "env_fogzone" ) ) != NULL )
				{
					if ( ((CEnvFogZone *)pEntity)->IsPointInside( vecView ) )
					{
						pZone = pEntity;
						break;
					}
				}
			}
		}
	}
	else if ( !IsAlive() )
	{
		return;		// dead, the view stays where the player died: keep the fog until the respawn or StartObserver
	}

	if ( pZone == (CBaseEntity *)m_hFogZone && m_bInFogZone == ( pZone != NULL ) )
		return;

	m_hFogZone = pZone;
	SendFog();
}

/*
=========================================================
SendWeatherInfo

ReGameDLL_CS (regamedll/dlls/player.cpp): the map's weather, drawn by the client (cs16-client environment.cpp) around
the view. Sent with every HUD (re)initialisation (UpdateClientData).

SBO 2.0: ReceiveW 0 (none), which drops the whole-map weather the client has (the previous map's too: playtest
2026-10-17, the showcase's rain stayed on co_aemos). The map's env_rain / env_snow follow right after it, each with
its keys, in the WeatherVol message the rain and snow volumes use (triggers.cpp WeatherVol_SendAll). ReGameDLL sends
ReceiveW 1 (rain) or 2 (snow) with CS's settings; the client still reads that.
=========================================================
*/
void CBasePlayer :: SendWeatherInfo( void )
{
	MESSAGE_BEGIN( MSG_ONE, gmsgReceiveW, NULL, pev );
		WRITE_BYTE( 0 );
	MESSAGE_END();
}

/*
============
ImpulseCommands
============
*/

void CBasePlayer::ImpulseCommands( )
{
	TraceResult	tr;// UNDONE: kill me! This is temporary for PreAlpha CDs

	if ( m_afPhysicsFlags & PFLAG_OBSERVER )
	{
		pev->impulse = 0;
		return;
	}

	// Handle use events
	PlayerUse();
		
	int iImpulse = (int)pev->impulse;
	switch (iImpulse)
	{
	case 99:
		{

		int iOn;

		if (!gmsgLogo)
		{
			iOn = 1;
			gmsgLogo = REG_USER_MSG("Logo", 1);
		} 
		else 
		{
			iOn = 0;
		}
		
		ASSERT( gmsgLogo > 0 );
		// send "health" update message
		MESSAGE_BEGIN( MSG_ONE, gmsgLogo, NULL, pev );
			WRITE_BYTE(iOn);
		MESSAGE_END();

		if(!iOn)
			gmsgLogo = 0;
		break;
		}
	case 100:
        // temporary flashlight for level designers
        if ( FlashlightIsOn() )
		{
			FlashlightTurnOff();
		}
        else 
		{
			FlashlightTurnOn();
		}
		break;

	case	201:// paint decal
		
		if ( gpGlobals->time < m_flNextDecalTime )
		{
			// too early!
			break;
		}

		UTIL_MakeVectors(pev->v_angle);
		UTIL_TraceLine ( pev->origin + pev->view_ofs, pev->origin + pev->view_ofs + gpGlobals->v_forward * 128, ignore_monsters, ENT(pev), & tr);

		if ( tr.flFraction != 1.0 )
		{// line hit something, so paint a decal
			m_flNextDecalTime = gpGlobals->time + decalfrequency.value;
			CSprayCan *pCan = GetClassPtr((CSprayCan *)NULL);
			pCan->Spawn( pev );
		}

		break;

	default:
		// check all of the cheat impulse commands now (HL SDK; SBO 1.38 had no default)
		CheatImpulseCommands( iImpulse );
		break;
	}
	
	pev->impulse = 0;
}

// sv_infinite_ammo: every carried weapon with a clip stays fully loaded. Firing takes its rounds from the clip as
// usual and they are put back right away, so no weapon runs dry, reloads or needs reserve ammo, and a weapon
// that was empty when the cvar was turned on can be drawn and fired. Weapons without a clip (grenades, satchels,
// trip mines, snarks) skip their ammo decrement themselves.
static void FillClips( CBasePlayer *pPlayer )
{
	for ( int iSlot = 0; iSlot < MAX_ITEM_TYPES; iSlot++ )
	{
		for ( CBasePlayerItem *pItem = pPlayer->m_rgpPlayerItems[ iSlot ]; pItem; pItem = pItem->m_pNext )
		{
			CBasePlayerWeapon *pWeapon = (CBasePlayerWeapon *)pItem->GetWeaponPtr();

			if ( pWeapon && pWeapon->iMaxClip() != WEAPON_NOCLIP )
				pWeapon->m_iClip = pWeapon->iMaxClip();
		}
	}
}

//=========================================================
//=========================================================
void CBasePlayer::CheatImpulseCommands( int iImpulse )
{
	// most commands of a player carry no impulse: no need to ask for the cvar
	if ( !iImpulse )
		return;

	// sv_cheats is read on demand (HL25, halflife-updated).
	if ( CVAR_GET_FLOAT( "sv_cheats" ) == 0 )
		return;

	switch ( iImpulse )
	{
	case 101:
		{
			// HL SDK: every weapon and its ammo, for SBO's weapon set (all of them are precached by W_Precache).
			// Listed in HUD slot order.
			static const char *s_rgpszWeapons[] =
			{
				"weapon_wong", "weapon_warhammer", "weapon_chainsaw", "weapon_sword",
				"weapon_rc28", "weapon_k444", "weapon_canon", "weapon_pm66",
				"weapon_fa18", "weapon_federal", "weapon_sw", "weapon_nm33", "weapon_spa",
				"weapon_ben", "weapon_glauncher", "weapon_chaingun", "weapon_rpg",
				"weapon_handgrenade", "weapon_tripmine", "weapon_satchel", "weapon_snark", "weapon_medikit",
			};

			gEvilImpulse101 = TRUE;
			for ( int iWeapon = 0; iWeapon < ARRAYSIZE( s_rgpszWeapons ); iWeapon++ )
				GiveNamedItem( s_rgpszWeapons[ iWeapon ] );
			gEvilImpulse101 = FALSE;

			// SBO has no ammo item for most of its ammo types (the ammo_reserve box and item_battery are only
			// precached on maps that have one), so the ammo is set directly: full clips and the maximum carried
			// ammo of every weapon, and a full battery.
			FillClips( this );

			for ( int iSlot = 0; iSlot < MAX_ITEM_TYPES; iSlot++ )
			{
				for ( CBasePlayerItem *pItem = m_rgpPlayerItems[ iSlot ]; pItem; pItem = pItem->m_pNext )
				{
					int iAmmo = pItem->PrimaryAmmoIndex();

					if ( pItem->pszAmmo1() && iAmmo > 0 && iAmmo < MAX_AMMO_SLOTS && m_rgAmmo[ iAmmo ] < pItem->iMaxAmmo1() )
						m_rgAmmo[ iAmmo ] = pItem->iMaxAmmo1();
				}
			}
			TabulateAmmo();

			if ( pev->armorvalue < MAX_NORMAL_BATTERY )
				pev->armorvalue = MAX_NORMAL_BATTERY;
		}
		break;

	case 200:
		// ReGameDLL_CS (REGAMEDLL_ADD): noclip that works in multiplayer. Valve's engine "noclip" (and "god")
		// does nothing while deathmatch is set, and every SBO mode runs with deathmatch 1.
		// Only toggles walk <-> noclip, so observers (MOVETYPE_NONE) and other movetypes are left alone.
		if ( pev->movetype == MOVETYPE_WALK )
		{
			pev->movetype = MOVETYPE_NOCLIP;
			CLIENT_PRINTF( edict(), print_console, "noclip ON\n" );
		}
		else if ( pev->movetype == MOVETYPE_NOCLIP )
		{
			pev->movetype = MOVETYPE_WALK;
			CLIENT_PRINTF( edict(), print_console, "noclip OFF\n" );
		}
		break;

	// SBO: god and notarget for the same reason as impulse 200: Valve's engine "god"/"notarget" do nothing while
	// deathmatch is set. Same toggle and console text as the engine's Host_God_f / Host_Notarget_f. Impulses only
	// get here for live, non-observer players (PostThink IsAlive check, ImpulseCommands observer skip), and Spawn
	// clears both flags, like the engine commands.
	case 210:
		pev->flags ^= FL_GODMODE;
		CLIENT_PRINTF( edict(), print_console, ( pev->flags & FL_GODMODE ) ? "godmode ON\n" : "godmode OFF\n" );
		break;

	case 211:
		pev->flags ^= FL_NOTARGET;
		CLIENT_PRINTF( edict(), print_console, ( pev->flags & FL_NOTARGET ) ? "notarget ON\n" : "notarget OFF\n" );
		break;

	// SBO 2.0: max speed 2000 toggle, for getting around a map quickly. On: ApplySpeedOverride holds the player at
	// 2000 (it replaces a cheat_speed multiplier). Off: the normal speed is back, i.e. the speed the game's own code
	// has set last (a weapon switch, zoom or leg hit while fast counts). Ends on its own at death and when
	// spectating (ApplySpeedOverride), and Spawn clears it like godmode / notarget / noclip.
	case 212:
		if ( m_bFastMove && m_flFastMoveScale <= 0 )
		{
			m_bFastMove = FALSE;
			ApplySpeedOverride();
			CLIENT_PRINTF( edict(), print_console, "speed 2000 OFF\n" );
		}
		else
		{
			m_bFastMove = TRUE;
			m_flFastMoveScale = 0;
			ApplySpeedOverride();
			CLIENT_PRINTF( edict(), print_console, "speed 2000 ON\n" );
		}
		break;
	}
}

//
// Add a weapon to the player (Item == Weapon == Selectable Object)
//
int CBasePlayer::AddPlayerItem( CBasePlayerItem *pItem )
{
	CBasePlayerItem *pInsert;
	
	pInsert = m_rgpPlayerItems[pItem->iItemSlot()];

	while (pInsert)
	{
		if (FClassnameIs( pInsert->pev, STRING( pItem->pev->classname) ))
		{
			if (pItem->AddDuplicate( pInsert ))
			{
				g_pGameRules->PlayerGotWeapon ( this, pItem );
				pItem->CheckRespawn();

				// ugly hack to update clip w/o an update clip message
				pInsert->UpdateItemInfo( );
				if (m_pActiveItem)
					m_pActiveItem->UpdateItemInfo( );

				pItem->Kill( );
			}
			else if (gEvilImpulse101)
			{
				// FIXME: remove anyway for deathmatch testing
				pItem->Kill( );
			}
			return FALSE;
		}
		pInsert = pInsert->m_pNext;
	}


	if (pItem->AddToPlayer( this ))
	{
		g_pGameRules->PlayerGotWeapon ( this, pItem );
		pItem->CheckRespawn();

		pItem->m_pNext = m_rgpPlayerItems[pItem->iItemSlot()];
		m_rgpPlayerItems[pItem->iItemSlot()] = pItem;

		// should we switch to this item?
		if ( g_pGameRules->FShouldSwitchWeapon( this, pItem ) )
		{
			SwitchWeapon( pItem );
		}

		return TRUE;
	}
	else if (gEvilImpulse101)
	{
		// FIXME: remove anyway for deathmatch testing
		pItem->Kill( );
	}
	return FALSE;
}



int CBasePlayer::RemovePlayerItem( CBasePlayerItem *pItem )
{
	if (m_pActiveItem == pItem)
	{
		ResetAutoaim( );
		pItem->Holster( );
		pItem->pev->nextthink = 0;// crowbar may be trying to swing again, etc.
		pItem->SetThink( NULL );
		m_pActiveItem = NULL;
		pev->viewmodel = 0;
		pev->weaponmodel = 0;
	}

	// HL25 / halflife-updated (halflife #1815): also clear the last item when it is the active one,
	// otherwise "lastinv" switches to a removed weapon (crash)
	if ( m_pLastItem == pItem )
		m_pLastItem = NULL;

	CBasePlayerItem *pPrev = m_rgpPlayerItems[pItem->iItemSlot()];

	if (pPrev == pItem)
	{
		m_rgpPlayerItems[pItem->iItemSlot()] = pItem->m_pNext;
		return TRUE;
	}
	else
	{
		while (pPrev && pPrev->m_pNext != pItem)
		{
			pPrev = pPrev->m_pNext;
		}
		if (pPrev)
		{
			pPrev->m_pNext = pItem->m_pNext;
			return TRUE;
		}
	}
	return FALSE;
}


//
// Returns the unique ID for the ammo, or -1 if error
//
int CBasePlayer :: GiveAmmo( int iCount, char *szName, int iMax )
{
	if ( !szName )
	{
		// no ammo.
		return -1;
	}

	if ( !g_pGameRules->CanHaveAmmo( this, szName, iMax ) )
	{
		// game rules say I can't have any more of this ammo type.
		return -1;
	}

	int i = 0;

	i = GetAmmoIndex( szName );

	if ( i < 0 || i >= MAX_AMMO_SLOTS )
		return -1;

	int iAdd = min( iCount, iMax - m_rgAmmo[i] );
	if ( iAdd < 1 )
		return i;

	m_rgAmmo[ i ] += iAdd;


	if ( gmsgAmmoPickup )  // make sure the ammo messages have been linked first
	{
		// Send the message that ammo has been picked up
		MESSAGE_BEGIN( MSG_ONE, gmsgAmmoPickup, NULL, pev );
			WRITE_BYTE( GetAmmoIndex(szName) );		// ammo ID
			WRITE_SHORT( min( iAdd, 32767 ) );		// amount. SBO: was a byte, 600 showed as 88
		MESSAGE_END();
	}

	TabulateAmmo();

	return i;
}


/*
============
ItemPreFrame

Called every frame by the player PreThink
============
*/
void CBasePlayer::ItemPreFrame()
{
#if defined( CLIENT_WEAPONS )
    if ( m_flNextAttack > 0 )
#else
    if ( gpGlobals->time < m_flNextAttack )
#endif
	{
		return;
	}

	if (!m_pActiveItem)
		return;

	m_pActiveItem->ItemPreFrame( );
}


/*
============
ItemPostFrame

Called every frame by the player PostThink
============
*/
void CBasePlayer::ItemPostFrame()
{
	static int fInSelect = FALSE;

	if ( InfiniteAmmo() )
		FillClips( this );

	// check if the player is using a tank
	if ( m_pTank != NULL )
		return;

#if defined( CLIENT_WEAPONS )
    if ( m_flNextAttack > 0 )
#else
    if ( gpGlobals->time < m_flNextAttack )
#endif
	{
		return;
	}

	ImpulseCommands();

	// halflife-updated (halflife #3345): check again if the player started using a tank in PlayerUse
	if ( m_pTank != NULL )
		return;

	if (!m_pActiveItem)
		return;

	m_pActiveItem->ItemPostFrame( );

	// refill what was just fired before the clip is sent to the client (the weapon may be gone by now)
	if ( InfiniteAmmo() )
		FillClips( this );
}

int CBasePlayer::AmmoInventory( int iAmmoIndex )
{
	if (iAmmoIndex == -1)
	{
		return -1;
	}

	return m_rgAmmo[ iAmmoIndex ];
}

int CBasePlayer::GetAmmoIndex(const char *psz)
{
	int i;

	if (!psz)
		return -1;

	for (i = 1; i < MAX_AMMO_SLOTS; i++)
	{
		if ( !CBasePlayerItem::AmmoInfoArray[i].pszName )
			continue;

		if (stricmp( psz, CBasePlayerItem::AmmoInfoArray[i].pszName ) == 0)
			return i;
	}

	return -1;
}

// Called from UpdateClientData
// makes sure the client has all the necessary ammo info,  if values have changed
void CBasePlayer::SendAmmoUpdate(void)
{
	for (int i=0; i < MAX_AMMO_SLOTS;i++)
	{
		if (m_rgAmmo[i] != m_rgAmmoLast[i])
		{
			m_rgAmmoLast[i] = m_rgAmmo[i];

			ASSERT( m_rgAmmo[i] >= 0 );
			ASSERT( m_rgAmmo[i] < 255 );

			// send "Ammo" update message
			MESSAGE_BEGIN( MSG_ONE, gmsgAmmoX, NULL, pev );
				WRITE_BYTE( i );
				WRITE_SHORT( max( min( m_rgAmmo[i], 999 ), 0 ) );  // SBO: short, clamped to 999
			MESSAGE_END();
		}
	}
}

/*
=========================================================
	UpdateClientData

resends any changed player HUD info to the client.
Called every frame by PlayerPreThink
Also called at start of demo recording and playback by
ForceClientDllUpdate to ensure the demo gets messages
reflecting all of the HUD state info.
=========================================================
*/
void CBasePlayer :: UpdateClientData( void )
{
	const BOOL fullHUDInitRequired = m_fInitHUD;	// halflife-updated (halflife #3063)

	if (m_fInitHUD)
	{
		m_fInitHUD = FALSE;
		gInitHUD = FALSE;

		MESSAGE_BEGIN( MSG_ONE, gmsgResetHUD, NULL, pev );
			WRITE_BYTE( 0 );
		MESSAGE_END();

		// the client's ResetHUD shows all HUD parts again (CHudAmmo::Reset), so send the hidden ones after every
		// ResetHUD: StartObserver asks for one without a respawn, and an observer who already had the same parts
		// hidden (a waiting player starting to spectate) got its HUD back
		m_iClientHideHUD = -1;
		m_iClientWeaponBitsHigh = 0;	// SBO 2.1: the client's ResetHUD clears its weapon ids 32..63 too

		if ( !m_fGameHUDInitialized )
		{
			MESSAGE_BEGIN( MSG_ONE, gmsgInitHUD, NULL, pev );
			MESSAGE_END();

			g_pGameRules->InitHUD( this );
			m_fGameHUDInitialized = TRUE;

			// SBO 2.0: the map's materials file, which the client reads as the server did (docs/MATERIALS.md)
			MESSAGE_BEGIN( MSG_ONE, gmsgMatFile, NULL, pev );
				WRITE_STRING( TEXTURETYPE_MapFile() );
			MESSAGE_END();

			// and its grass (after MatFile: the client looks for grass textures with the map's materials)
			TEXTURETYPE_SendGrassInfo( edict() );

			// game_messagebox: the client cleared its boxes on InitHUD; the open ones (also any triggered while the
			// player was loading) again
			MsgBox_SendAll( this );

			// SBO 2.0: env_overlay: the client cleared its overlays on InitHUD; the player's channels again
			Overlay_SendAll( this );

			// SBO 2.0: the map's particle emitters for a client that joined: the ones Spawn sent from ClientPutInServer
			// didn't reach it, and a spectator or a player waiting in the menus isn't spawned again
			SendParticleEmitters();

			// SBO 2.0: and its env_particle systems, env_static props, point_worldtext texts and world screens
			// (vgui_screen, with their control changes so far; the client cleared its own at this InitHUD), a few at
			// a time (client_sendqueue.h)
			SendQueue_StartAll( this );

			// SBO 2.0 movewith: and the looping sounds of ambient_generics that move with a parent (movewith.cpp)
			MoveWith_ClientHUDInit();

			if ( g_pGameRules->IsMultiplayer() )
			{
				FireTargets( "game_playerjoin", this, this, USE_TOGGLE, 0 );
			}

			// SBO 2.0: spectator mode kept from the last map or connection (client.cpp ClientPutInServer): spectate
			// again, now that the mode's InitHUD has put the player in the game
			if ( m_bSpectating )
			{
				StartSpectating();
				ClientPrint( pev, HUD_PRINTTALK, "You are spectating. Say /spectate to join the game.\n" );
			}
		}

		// SBO 2.0: not for "fullupdate" (ForceClientDllUpdate), which only sends state again: the SDK fires the
		// targets there too, so a client could trigger the map's game_playerspawn entities at will
		if ( !s_fForcedClientUpdate )
			FireTargets( "game_playerspawn", this, this, USE_TOGGLE, 0 );

		InitStatusBar();

		// SBO 2.0: the "ViewModel" state set by the game (the client keeps it over a fullupdate; this is for demos).
		// A spectator gets the watched player's again from Observer_CheckViewModelRender.
		if ( m_iViewModelRenderFrom )
			m_iViewModelRenderFromSerial = -1;
		else if ( m_bViewModelRender )
			SendViewModelRender( this );

		// HL25: Update initial flashlight state
		MESSAGE_BEGIN( MSG_ONE, gmsgFlashlight, NULL, pev );
			WRITE_BYTE( FlashlightIsOn() ? 1 : 0 );
			WRITE_BYTE( m_iFlashBattery );
		MESSAGE_END();

		// ReGameDLL_CS: env_fog. ReGameDLL sends it with the first InitHUD only; SBO sends it with every HUD
		// (re)initialisation like ReceiveW, so demos started mid-game (ForceClientDllUpdate) get the fog too. The client
		// clears the fog on InitHUD (new server or map) only, so it survives respawns either way.
		// SBO 2.0: the fog of the env_fogzone the player is in comes first.
		SendFog();
		FogZone_Send( this );	// PROTOTYPE: the env_fogzone list (the client draws the zones)
		ColorCorr_SendAll( this );	// SBO 2.0: color_correction / color_correction_volume (the client forgets its list)

		SendWeatherInfo();	// ReGameDLL_CS: ReceiveW 0, then the map's weather:
		WeatherVol_SendAll( this );	// SBO 2.0: env_rain / env_snow and func_rainvolume / func_snowvolume

		GameTimer_SendAll( this );	// SBO 2.0: the map's game_timer entities shown in the HUD

		// SoHL env_sky: the 3D sky. SoHL sent it once a second after the map started, and the client's InitHUD (sent
		// above on a client's first HUD of the map) cleared it: sent here, a player who joins later has it too.
		EnvSky_SendState( this );
		Mirror_SendAll( this );	// SBO 2.0: the map's active env_mirror entities (env_mirror.cpp)
		EntityGlow_SendAll( this );	// SBO 2.1: the map's env_entity_glow entities that are on (env_entity_glow.cpp)
	}

	// SBO 2.0: the map's chapter title (worldspawn "chaptertitle", world.cpp), once per player and map, when the
	// player first enters the game: spawned in play, spectating or as Game Master. Not before (a player still in the
	// menus is an observer, and the ResetHUD of the spawn would clear it); after this frame's ResetHUD, if any.
	if ( g_iszChapterTitle && !m_bChapterTitleShown && m_fGameHUDInitialized
		&& ( m_bSpectating || m_bGameMaster || Logic_IsPlayerInPlay( this ) ) )
	{
		m_bChapterTitleShown = TRUE;
		UTIL_ShowMessage( STRING( g_iszChapterTitle ), this );
	}

	// SBO 2.0: env_particle systems, env_static props, point_worldtext texts, world screens still to send to this
	// client (client_sendqueue.h)
	SendQueue_Run( this );

	// SBO 2.0 spectator mode: a reconnecting spectator whose Steam id wasn't validated yet at ClientPutInServer
	if ( m_bSpectateIdPending )
		Spectate_CheckPendingId( this );

	// SBO 2.0 spectator mode: the selection menu's "Go !" leaves the mode, once all its commands are in
	if ( m_bSpectateMenuExit )
		Spectate_MenuConfirmed( this );

	// SBO 2.0: a dead or waiting player's loadout menu "Go !" joins, once all its commands are in
	if ( m_bLoadoutJoinPending )
		LoadoutJoin();

	// SBO 2.0: a trigger_camera with "Hide HUD and crosshair" (SF_CAMERA_HIDE_HUD) that has the view hides the whole
	// HUD while it has it. Worked out here from the view entity, so every way the view comes back (the camera's end,
	// death, observing, a respawn, the round end, the camera removed) gives the HUD back; m_iHideHUD is the game rules'
	const int iHideHUD = m_iHideHUD | ( CameraWithFlag( SF_CAMERA_HIDE_HUD ) ? HIDEHUD_ALL : 0 );
	if ( iHideHUD != m_iClientHideHUD )
	{
		MESSAGE_BEGIN( MSG_ONE, gmsgHideWeapon, NULL, pev );
			WRITE_BYTE( iHideHUD );
		MESSAGE_END();

		m_iClientHideHUD = iHideHUD;
	}

	if ( m_iFOV != m_iClientFOV )
	{
		MESSAGE_BEGIN( MSG_ONE, gmsgSetFOV, NULL, pev );
			WRITE_BYTE( m_iFOV );
		MESSAGE_END();

		// cache FOV change at end of function, so weapon updates can see that FOV has changed
	}

	// HACKHACK -- send the message to display the game title
	if (gDisplayTitle)
	{
		MESSAGE_BEGIN( MSG_ONE, gmsgShowGameTitle, NULL, pev );
		WRITE_BYTE( 0 );
		MESSAGE_END();
		gDisplayTitle = 0;
	}

	if (pev->health != m_iClientHealth)
	{
		// halflife-updated (halflife#2149): Health is a short; clamp to [0, 32767] (no negative values,
		// no wrap-around) and show 1 instead of 0 while the player is still alive with less than 1 hp
		int iHealth = (int)( pev->health < 0.0f ? 0.0f : ( pev->health > 32767.0f ? 32767.0f : pev->health ) );
		if ( pev->health > 0.0f && pev->health <= 1.0f )
			iHealth = 1;

		// send "health" update message
		MESSAGE_BEGIN( MSG_ONE, gmsgHealth, NULL, pev );
			WRITE_SHORT( iHealth );
		MESSAGE_END();

		m_iClientHealth = pev->health;
	}


	// SBO 2.0 (Featureful player_capabilities): the client's movement prediction and weapons read these
	if ( gmsgCapability && m_iSuppressedCaps >= 0 && m_iSuppressedCaps != m_iClientSuppressedCaps )
	{
		m_iClientSuppressedCaps = m_iSuppressedCaps;
		MESSAGE_BEGIN( MSG_ONE, gmsgCapability, NULL, pev );
			WRITE_LONG( m_iSuppressedCaps );
		MESSAGE_END();
	}

	// SBO 2.1: the server's sv_cheats value as it is. The engine's own svc_sendextrainfo tells the client only whether
	// it is 0, and the client's in-game editors need 2 (SboToolsAllowed, sbo_tool_window.cpp)
	static cvar_t *s_pSvCheats = NULL;
	if ( !s_pSvCheats )
		s_pSvCheats = CVAR_GET_POINTER( "sv_cheats" );
	if ( gmsgCheats && s_pSvCheats )
	{
		const int iCheats = s_pSvCheats->value <= 0 ? 0 : ( s_pSvCheats->value >= 255 ? 255 : (int)s_pSvCheats->value );
		if ( iCheats != m_iClientCheats )
		{
			m_iClientCheats = iCheats;
			MESSAGE_BEGIN( MSG_ONE, gmsgCheats, NULL, pev );
				WRITE_BYTE( iCheats );
			MESSAGE_END();
		}
	}

	// SBO 2.1 (Half-Life Unified SDK, HLU #98): weapon ids 32..63; ids 0..31 reach the client in the client data
	// (clientdata_t weapons). Sent after ResetHUD above, which clears them on the client
	if ( m_iWeaponBitsHigh != m_iClientWeaponBitsHigh )
	{
		m_iClientWeaponBitsHigh = m_iWeaponBitsHigh;

		MESSAGE_BEGIN( MSG_ONE, gmsgWeaponsHigh, NULL, pev );
			WRITE_LONG( m_iWeaponBitsHigh );
		MESSAGE_END();
	}

	if (pev->armorvalue != m_iClientBattery)
	{
		m_iClientBattery = pev->armorvalue;

		ASSERT( gmsgBattery > 0 );
		// send "health" update message
		MESSAGE_BEGIN( MSG_ONE, gmsgBattery, NULL, pev );
			WRITE_SHORT( (int)pev->armorvalue);
		MESSAGE_END();
	}

	if (pev->dmg_take || pev->dmg_save || m_bitsHUDDamage != m_bitsDamageType)
	{
		// Comes from inside me if not set
		Vector damageOrigin = pev->origin;
		// send "damage" message
		// causes screen to flash, and pain compass to show direction of damage
		edict_t *other = pev->dmg_inflictor;
		if ( other )
		{
			CBaseEntity *pEntity = CBaseEntity::Instance(other);
			if ( pEntity )
				damageOrigin = pEntity->Center();
		}

		// only send down damage type that have hud art
		int visibleDamageBits = m_bitsDamageType & DMG_SHOWNHUD;

		MESSAGE_BEGIN( MSG_ONE, gmsgDamage, NULL, pev );
			WRITE_BYTE( pev->dmg_save );
			WRITE_BYTE( pev->dmg_take );
			WRITE_LONG( visibleDamageBits );
			WRITE_COORD( damageOrigin.x );
			WRITE_COORD( damageOrigin.y );
			WRITE_COORD( damageOrigin.z );
		MESSAGE_END();
	
		pev->dmg_take = 0;
		pev->dmg_save = 0;
		m_bitsHUDDamage = m_bitsDamageType;
		
		// Clear off non-time-based damage indicators
		m_bitsDamageType &= DMG_TIMEBASED;
	}

	// Update Flashlight
	if ((m_flFlashLightTime) && (m_flFlashLightTime <= gpGlobals->time))
	{
		if (FlashlightIsOn())
		{
			if (m_iFlashBattery)
			{
				m_flFlashLightTime = FLASH_DRAIN_TIME + gpGlobals->time;
				m_iFlashBattery--;
				
				if (!m_iFlashBattery)
					FlashlightTurnOff();
			}
		}
		else
		{
			if (m_iFlashBattery < 100)
			{
				m_flFlashLightTime = FLASH_CHARGE_TIME + gpGlobals->time;
				m_iFlashBattery++;
			}
			else
				m_flFlashLightTime = 0;
		}

		MESSAGE_BEGIN( MSG_ONE, gmsgFlashBattery, NULL, pev );
		WRITE_BYTE(m_iFlashBattery);
		MESSAGE_END();
	}


	if (m_iTrain & TRAIN_NEW)
	{
		ASSERT( gmsgTrain > 0 );
		// send "health" update message
		MESSAGE_BEGIN( MSG_ONE, gmsgTrain, NULL, pev );
			WRITE_BYTE(m_iTrain & 0xF);
		MESSAGE_END();

		m_iTrain &= ~TRAIN_NEW;
	}

	//
	// New Weapon?
	//
	if (!m_fKnownItem)
	{
		m_fKnownItem = TRUE;

	// WeaponInit Message
	// byte  = # of weapons
	//
	// for each weapon:
	// byte		name str length (not including null)
	// bytes... name
	// byte		Ammo Type
	// byte		Ammo2 Type
	// byte		bucket
	// byte		bucket pos
	// byte		flags	
	// ????		Icons
		
		// Send ALL the weapon info now
		int i;

		for (i = 0; i < MAX_WEAPONS; i++)
		{
			ItemInfo& II = CBasePlayerItem::ItemInfoArray[i];

			if ( !II.iId )
				continue;

			const char *pszName;
			if (!II.pszName)
				pszName = "Empty";
			else
				pszName = II.pszName;

			MESSAGE_BEGIN( MSG_ONE, gmsgWeaponList, NULL, pev );  
				WRITE_STRING(pszName);			// string	weapon name
				WRITE_BYTE(GetAmmoIndex(II.pszAmmo1));	// byte		Ammo Type
				WRITE_BYTE(II.iMaxAmmo1);				// byte     Max Ammo 1
				WRITE_BYTE(GetAmmoIndex(II.pszAmmo2));	// byte		Ammo2 Type
				WRITE_BYTE(II.iMaxAmmo2);				// byte     Max Ammo 2
				WRITE_BYTE(II.iSlot);					// byte		bucket
				WRITE_BYTE(II.iPosition);				// byte		bucket pos
				WRITE_BYTE(II.iId);						// byte		id (bit index into pev->weapons)
				WRITE_BYTE(II.iFlags);					// byte		Flags
			MESSAGE_END();
		}
	}


	SendAmmoUpdate();

	// Update all the items
	for ( int i = 0; i < MAX_ITEM_TYPES; i++ )
	{
		if ( m_rgpPlayerItems[i] )  // each item updates it's successors
			m_rgpPlayerItems[i]->UpdateClientData( this );
	}

	// halflife-updated (halflife #3063): the active item became NULL, or the whole HUD is being sent: tell the
	// ammo HUD there is no weapon (not while observing, the observer code sends the target's weapon)
	if ( pev->iuser1 == OBS_NONE && !m_pActiveItem && ( m_pClientActiveItem != m_pActiveItem || fullHUDInitRequired ) )
	{
		MESSAGE_BEGIN( MSG_ONE, gmsgCurWeapon, NULL, pev );
			WRITE_BYTE( 0 );	// state
			WRITE_BYTE( 0 );	// id 0 = no weapon
			WRITE_SHORT( 0 );	// SBO: clip sent as a short
		MESSAGE_END();
	}

	// Cache and client weapon change
	m_pClientActiveItem = m_pActiveItem;
	m_iClientFOV = m_iFOV;

	// Update Status Bar
	if ( m_flNextSBarUpdateTime < gpGlobals->time )
	{
		UpdateStatusBar();
		m_flNextSBarUpdateTime = gpGlobals->time + 0.2;
	}

	// halflife-updated: Send new room type to client.
	if ( m_ClientSndRoomtype != m_SndRoomtype )
	{
		m_ClientSndRoomtype = m_SndRoomtype;

		MESSAGE_BEGIN( MSG_ONE, SVC_ROOMTYPE, NULL, edict() );
			WRITE_SHORT( (short)m_SndRoomtype );	// sequence number
		MESSAGE_END();
	}
}


//=========================================================
// FBecomeProne - Overridden for the player to set the proper
// physics flags when a barnacle grabs player.
//=========================================================
BOOL CBasePlayer :: FBecomeProne ( void )
{
	m_afPhysicsFlags |= PFLAG_ONBARNACLE;
	return TRUE;
}

//=========================================================
// BarnacleVictimBitten - bad name for a function that is called
// by Barnacle victims when the barnacle pulls their head
// into its mouth. For the player, just die.
//=========================================================
void CBasePlayer :: BarnacleVictimBitten ( entvars_t *pevBarnacle )
{
	TakeDamage ( pevBarnacle, pevBarnacle, pev->health + pev->armorvalue, DMG_SLASH | DMG_ALWAYSGIB );
}

//=========================================================
// BarnacleVictimReleased - overridden for player who has
// physics flags concerns. 
//=========================================================
void CBasePlayer :: BarnacleVictimReleased ( void )
{
	m_afPhysicsFlags &= ~PFLAG_ONBARNACLE;
}


//=========================================================
// Illumination 
// return player light level plus virtual muzzle flash
//=========================================================
int CBasePlayer :: Illumination( void )
{
	int iIllum = CBaseEntity::Illumination( );

	iIllum += m_iWeaponFlash;
	if (iIllum > 255)
		return 255;
	return iIllum;
}


void CBasePlayer :: EnableControl(BOOL fControl)
{
	if (!fControl)
		pev->flags |= FL_FROZEN;
	else
		pev->flags &= ~FL_FROZEN;

}


#define DOT_1DEGREE   0.9998476951564
#define DOT_2DEGREE   0.9993908270191
#define DOT_3DEGREE   0.9986295347546
#define DOT_4DEGREE   0.9975640502598
#define DOT_5DEGREE   0.9961946980917
#define DOT_6DEGREE   0.9945218953683
#define DOT_7DEGREE   0.9925461516413
#define DOT_8DEGREE   0.9902680687416
#define DOT_9DEGREE   0.9876883405951
#define DOT_10DEGREE  0.9848077530122
#define DOT_15DEGREE  0.9659258262891
#define DOT_20DEGREE  0.9396926207859
#define DOT_25DEGREE  0.9063077870367

//=========================================================
// Autoaim
// set crosshair position to point to enemey
//=========================================================
Vector CBasePlayer :: GetAutoaimVector( float flDelta )
{
	if (g_iSkillLevel == SKILL_HARD)
	{
		UTIL_MakeVectors( pev->v_angle + pev->punchangle );
		return gpGlobals->v_forward;
	}

	Vector vecSrc = GetGunPosition( );
	float flDist = 8192;

	// always use non-sticky autoaim
	// UNDONE: use sever variable to chose!
	if (1 || g_iSkillLevel == SKILL_MEDIUM)
	{
		m_vecAutoAim = Vector( 0, 0, 0 );
		// flDelta *= 0.5;
	}

	BOOL m_fOldTargeting = m_fOnTarget;
	Vector angles = AutoaimDeflection(vecSrc, flDist, flDelta );

	// update ontarget if changed
	if ( !g_pGameRules->AllowAutoTargetCrosshair() )
		m_fOnTarget = 0;
	else if (m_fOldTargeting != m_fOnTarget)
	{
		m_pActiveItem->UpdateItemInfo( );
	}

	if (angles.x > 180)
		angles.x -= 360;
	if (angles.x < -180)
		angles.x += 360;
	if (angles.y > 180)
		angles.y -= 360;
	if (angles.y < -180)
		angles.y += 360;

	if (angles.x > 25)
		angles.x = 25;
	if (angles.x < -25)
		angles.x = -25;
	if (angles.y > 12)
		angles.y = 12;
	if (angles.y < -12)
		angles.y = -12;


	// always use non-sticky autoaim
	// UNDONE: use sever variable to chose!
	if (0 || g_iSkillLevel == SKILL_EASY)
	{
		m_vecAutoAim = m_vecAutoAim * 0.67 + angles * 0.33;
	}
	else
	{
		m_vecAutoAim = angles * 0.9;
	}

	// m_vecAutoAim = m_vecAutoAim * 0.99;

	// Don't send across network if sv_aim is 0 (HL25: or sv_allow_autoaim is 0)
	if ( UTIL_AutoaimAllowed() )
	{
		if ( m_vecAutoAim.x != m_lastx ||
			 m_vecAutoAim.y != m_lasty )
		{
			SET_CROSSHAIRANGLE( edict(), -m_vecAutoAim.x, m_vecAutoAim.y );
			
			m_lastx = m_vecAutoAim.x;
			m_lasty = m_vecAutoAim.y;
		}
	}
	else
	{
		// halflife-updated (halflife #966): reset the angles if autoaim got disabled while aiming at a target
		ResetAutoaim();
	}

	// ALERT( at_console, "%f %f\n", angles.x, angles.y );

	UTIL_MakeVectors( pev->v_angle + pev->punchangle + m_vecAutoAim );
	return gpGlobals->v_forward;
}


Vector CBasePlayer :: AutoaimDeflection( Vector &vecSrc, float flDist, float flDelta  )
{
	// halflife-updated (halflife #3307): start from the world edict, slot 1 may be unused
	edict_t		*pEdict = g_engfuncs.pfnPEntityOfEntOffset( 0 ) + 1;
	CBaseEntity	*pEntity;
	float		bestdot;
	Vector		bestdir;
	edict_t		*bestent;
	TraceResult tr;

	if ( !UTIL_AutoaimAllowed() )	// HL25: sv_allow_autoaim
	{
		m_fOnTarget = FALSE;
		return g_vecZero;
	}

	UTIL_MakeVectors( pev->v_angle + pev->punchangle + m_vecAutoAim );

	// try all possible entities
	bestdir = gpGlobals->v_forward;
	bestdot = flDelta; // +- 10 degrees
	bestent = NULL;

	m_fOnTarget = FALSE;

	UTIL_TraceLine( vecSrc, vecSrc + bestdir * flDist, dont_ignore_monsters, edict(), &tr );


	if ( tr.pHit && tr.pHit->v.takedamage != DAMAGE_NO)
	{
		// don't look through water
		if (!((pev->waterlevel != 3 && tr.pHit->v.waterlevel == 3) 
			|| (pev->waterlevel == 3 && tr.pHit->v.waterlevel == 0)))
		{
			if (tr.pHit->v.takedamage == DAMAGE_AIM)
				m_fOnTarget = TRUE;

			return m_vecAutoAim;
		}
	}

	for ( int i = 1; i < gpGlobals->maxEntities; i++, pEdict++ )
	{
		Vector center;
		Vector dir;
		float dot;

		if ( pEdict->free )	// Not in use
			continue;
		
		if (pEdict->v.takedamage != DAMAGE_AIM)
			continue;
		if (pEdict == edict())
			continue;
//		if (pev->team > 0 && pEdict->v.team == pev->team)
//			continue;	// don't aim at teammate
		if ( !g_pGameRules->ShouldAutoAim( this, pEdict ) )
			continue;

		pEntity = Instance( pEdict );
		if (pEntity == NULL)
			continue;

		if (!pEntity->IsAlive())
			continue;

		// don't look through water
		if ((pev->waterlevel != 3 && pEntity->pev->waterlevel == 3) 
			|| (pev->waterlevel == 3 && pEntity->pev->waterlevel == 0))
			continue;

		center = pEntity->BodyTarget( vecSrc );

		dir = (center - vecSrc).Normalize( );

		// make sure it's in front of the player
		if (DotProduct (dir, gpGlobals->v_forward ) < 0)
			continue;

		dot = fabs( DotProduct (dir, gpGlobals->v_right ) ) 
			+ fabs( DotProduct (dir, gpGlobals->v_up ) ) * 0.5;

		// tweek for distance
		dot *= 1.0 + 0.2 * ((center - vecSrc).Length() / flDist);

		if (dot > bestdot)
			continue;	// to far to turn

		UTIL_TraceLine( vecSrc, center, dont_ignore_monsters, edict(), &tr );
		if (tr.flFraction != 1.0 && tr.pHit != pEdict)
		{
			// ALERT( at_console, "hit %s, can't see %s\n", STRING( tr.pHit->v.classname ), STRING( pEdict->v.classname ) );
			continue;
		}

		// don't shoot at friends
		if (IRelationship( pEntity ) < 0)
		{
			if ( !pEntity->IsPlayer() && !g_pGameRules->IsDeathmatch())
				// ALERT( at_console, "friend\n");
				continue;
		}

		// can shoot at this one
		bestdot = dot;
		bestent = pEdict;
		bestdir = dir;
	}

	if (bestent)
	{
		bestdir = UTIL_VecToAngles (bestdir);
		bestdir.x = -bestdir.x;
		bestdir = bestdir - pev->v_angle - pev->punchangle;

		if (bestent->v.takedamage == DAMAGE_AIM)
			m_fOnTarget = TRUE;

		return bestdir;
	}

	return Vector( 0, 0, 0 );
}


void CBasePlayer :: ResetAutoaim( )
{
	if (m_vecAutoAim.x != 0 || m_vecAutoAim.y != 0)
	{
		m_vecAutoAim = Vector( 0, 0, 0 );
		SET_CROSSHAIRANGLE( edict(), 0, 0 );
	}
	m_fOnTarget = FALSE;
}

/*
=============
SetCustomDecalFrames

  UNDONE:  Determine real frame limit, 8 is a placeholder.
  Note:  -1 means no custom frames present.
=============
*/
void CBasePlayer :: SetCustomDecalFrames( int nFrames )
{
	if (nFrames > 0 &&
		nFrames < 8)
		m_nCustomSprayFrames = nFrames;
	else
		m_nCustomSprayFrames = -1;
}

/*
=============
GetCustomDecalFrames

  Returns the # of custom frames this player's custom clan logo contains.
=============
*/
int CBasePlayer :: GetCustomDecalFrames( void )
{
	return m_nCustomSprayFrames;
}


//=========================================================
// DropPlayerItem - drop the named item, or if no name,
// the active item. 
//=========================================================
void CBasePlayer::DropPlayerItem ( char *pszItemName )
{
	if ( !g_pGameRules->IsMultiplayer() || (weaponstay.value > 0) )
	{
		// no dropping in single player.
		return;
	}

	if ( !strlen( pszItemName ) )
	{
		// if this string has no length, the client didn't type a name!
		// assume player wants to drop the active item.
		// make the string null to make future operations in this function easier
		pszItemName = NULL;
	} 

	CBasePlayerItem *pWeapon;
	int i;

	for ( i = 0 ; i < MAX_ITEM_TYPES ; i++ )
	{
		pWeapon = m_rgpPlayerItems[ i ];

		while ( pWeapon )
		{
			if ( pszItemName )
			{
				// try to match by name. 
				if ( !strcmp( pszItemName, STRING( pWeapon->pev->classname ) ) )
				{
					// match! 
					break;
				}
			}
			else
			{
				// trying to drop active item
				if ( pWeapon == m_pActiveItem )
				{
					// active item!
					break;
				}
			}

			pWeapon = pWeapon->m_pNext; 
		}

		
		// if we land here with a valid pWeapon pointer, that's because we found the 
		// item we want to drop and hit a BREAK;  pWeapon is the item.
		if ( pWeapon )
		{
			g_pGameRules->GetNextBestWeapon( this, pWeapon );

			UTIL_MakeVectors ( pev->angles ); 

			ClearWeaponBit( pWeapon->m_iId );// take item off hud (SBO 2.1: ids 32..63 too)

			CWeaponBox *pWeaponBox = (CWeaponBox *)CBaseEntity::Create( "weaponbox", pev->origin + gpGlobals->v_forward * 10, pev->angles, edict() );
			pWeaponBox->pev->angles.x = 0;
			pWeaponBox->pev->angles.z = 0;
			pWeaponBox->PackWeapon( pWeapon );
			pWeaponBox->pev->velocity = gpGlobals->v_forward * 300 + gpGlobals->v_forward * 100;
			
			// drop half of the ammo for this weapon.
			int	iAmmoIndex;

			iAmmoIndex = GetAmmoIndex ( pWeapon->pszAmmo1() ); // ???
			
			if ( iAmmoIndex != -1 )
			{
				// this weapon weapon uses ammo, so pack an appropriate amount.
				if ( pWeapon->iFlags() & ITEM_FLAG_EXHAUSTIBLE )
				{
					// pack up all the ammo, this weapon is its own ammo type
					pWeaponBox->PackAmmo( MAKE_STRING(pWeapon->pszAmmo1()), m_rgAmmo[ iAmmoIndex ] );
					m_rgAmmo[ iAmmoIndex ] = 0; 

				}
				else
				{
					// pack half of the ammo
					pWeaponBox->PackAmmo( MAKE_STRING(pWeapon->pszAmmo1()), m_rgAmmo[ iAmmoIndex ] / 2 );
					m_rgAmmo[ iAmmoIndex ] /= 2; 
				}

			}

			return;// we're done, so stop searching with the FOR loop.
		}
	}
}

//=========================================================
// HasPlayerItem Does the player already have this item?
//=========================================================
BOOL CBasePlayer::HasPlayerItem( CBasePlayerItem *pCheckItem )
{
	CBasePlayerItem *pItem = m_rgpPlayerItems[pCheckItem->iItemSlot()];

	while (pItem)
	{
		if (FClassnameIs( pItem->pev, STRING( pCheckItem->pev->classname) ))
		{
			return TRUE;
		}
		pItem = pItem->m_pNext;
	}

	return FALSE;
}

//=========================================================
// HasNamedPlayerItem Does the player already have this item?
//=========================================================
BOOL CBasePlayer::HasNamedPlayerItem( const char *pszItemName )
{
	CBasePlayerItem *pItem;
	int i;
 
	for ( i = 0 ; i < MAX_ITEM_TYPES ; i++ )
	{
		pItem = m_rgpPlayerItems[ i ];
		
		while (pItem)
		{
			if ( !strcmp( pszItemName, STRING( pItem->pev->classname ) ) )
			{
				return TRUE;
			}
			pItem = pItem->m_pNext;
		}
	}

	return FALSE;
}

//=========================================================
// 
//=========================================================
BOOL CBasePlayer :: SwitchWeapon( CBasePlayerItem *pWeapon ) 
{
	if ( !pWeapon->CanDeploy() )
	{
		return FALSE;
	}
	
	ResetAutoaim( );
	
	if (m_pActiveItem)
	{
		m_pActiveItem->Holster( );
	}

	m_pActiveItem = pWeapon;
	pWeapon->m_ForceSendAnimations = TRUE;	// halflife-updated: auto-switches aren't predicted, send the draw animation
	pWeapon->Deploy( );
	pWeapon->m_ForceSendAnimations = FALSE;

	return TRUE;
}

//=========================================================
// halflife-updated: read the client's preferences from its userinfo (ClientPutInServer, ClientUserInfoChanged)
//=========================================================
void CBasePlayer::SetPrefsFromUserinfo( char *infobuffer )
{
	const char *value = g_engfuncs.pfnInfoKeyValue( infobuffer, "cl_autowepswitch" );

	// missing (old client) or invalid: 1 = always switch, as before cl_autowepswitch existed
	char *end = NULL;
	long autoWepSwitch = ( value && *value ) ? strtol( value, &end, 10 ) : 1;
	if ( end == value || ( end && *end != '\0' ) || autoWepSwitch < 0 || autoWepSwitch > 2 )
		autoWepSwitch = 1;

	m_iAutoWepSwitch = (int)autoWepSwitch;

	// SBO 2.0: weapon hand: the client's cl_righthand (FCVAR_USERINFO), > 0 = the weapon in the left hand (the
	// client mirrors its view model); missing or invalid: the right hand
	const char *hand = g_engfuncs.pfnInfoKeyValue( infobuffer, "cl_righthand" );
	m_fLeftHanded = ( hand && *hand && atof( hand ) > 0.0 ) ? TRUE : FALSE;
}

//=========================================================
// SBO: cloak / cybereye class powers
//=========================================================
// SBO 2.0: applies the player's current max speed to the engine (pev->maxspeed, which UpdateClientData sends
// to the client's prediction). SBO keeps the effective speed in m_iSboMaxSpeed (the spawn loadout builds it from
// m_iSboSpeed, armor, cyberware and weapon weights; leg hits and long falls lower it; a level-up adds 10) but
// only handed it to the engine on a weapon deploy, sniper unzoom/reload or medikit self-heal, so a level-up was
// not felt until the next weapon switch. Same value those sites apply; the zoomed sniper rifles' slowdown is
// kept (a leg hit resets the FOV to 0, the player's own, and applies m_iSboMaxSpeed even while zoomed: follow it). The dead and
// observers are left alone: their speed is not the alive speed, and the next spawn's loadout rebuilds it.
#define SBO_ZOOM_MAXSPEED	80

// SBO 2.0 (Featureful player_capabilities): the suppressed capabilities; UpdateClientData sends them to the client
// ("Capability") when they change
void CBasePlayer::SetSuppressedCaps( int bits )
{
	m_iSuppressedCaps = bits;
}

// SBO 2.0 (Featureful PM_GetSuppressedCapabilities, player.cpp): the movement code's capabilities of the player being
// moved (pmove->player_index: the entity index - 1)
extern "C" int PM_GetSuppressedCapabilities( int playerIndex )
{
	CBaseEntity *pEntity = UTIL_PlayerByIndex( playerIndex + 1 );
	if ( pEntity && pEntity->IsPlayer() )
	{
		const int bits = ( (CBasePlayer *)pEntity )->m_iSuppressedCaps;
		return bits > 0 ? bits : 0;
	}
	return 0;
}

// SBO 2.0 (Featureful player_speed): value 0 ends the override; else a fraction of the player's own speed
// (m_iSboMaxSpeed: class, level, legs) or, absolute, a speed in units per second. Weapon speeds (a zoom) scale with
// it, as in Featureful.
void CBasePlayer::SetSpeedOverride( float value, BOOL absolute )
{
	m_flSpeedOverride = value > 0 ? value : 0;
	m_bSpeedOverrideAbsolute = absolute;
	ApplySpeedOverride();
}

// As Featureful does, the override is applied to pev->maxspeed in PreThink (the engine sends it to the client as
// its max speed; both movement codes cap it by sv_maxspeed). The game sets pev->maxspeed in many places (weapons,
// zooms, level-ups, leg hits): a value other than the last one applied here is the game's new speed, kept as the
// base the override is applied to. Not for the dead and observers (their speed is not the alive speed).
// The cheat speeds (impulse 212, cheat_speed) come last, on top of player_speed, capped at FASTMOVE_MAXSPEED. Runs
// in PreThink (before the server's movement) and UpdateClientData (before pev->maxspeed is sent to the client's
// prediction), so neither side moves a frame at a speed the game wrote in between.
#define FASTMOVE_MAXSPEED	2000

void CBasePlayer::ApplySpeedOverride( void )
{
	if ( pev->maxspeed != m_flSpeedApplied )
		m_flSpeedBase = pev->maxspeed;

	// a cheat speed is over at death and when spectating (the dead don't move, observers have sv_spectatormaxspeed)
	if ( m_bFastMove && ( !IsAlive() || IsObserver() || ( m_afPhysicsFlags & PFLAG_OBSERVER ) ) )
		m_bFastMove = FALSE;

	float flSpeed = m_flSpeedBase;
	if ( m_flSpeedOverride > 0 && flSpeed > 0 && IsAlive() && !IsObserver() )
	{
		float factor = m_flSpeedOverride;
		if ( m_bSpeedOverrideAbsolute )
			factor = m_iSboMaxSpeed > 0 ? m_flSpeedOverride / m_iSboMaxSpeed : 1.0f;
		flSpeed *= factor;
		if ( flSpeed < 1.0f )
			flSpeed = 1.0f;	// 0 would be the engine's "no limit" (Featureful keeps 1 too)
	}
	if ( m_bFastMove )
	{
		if ( m_flFastMoveScale <= 0 )
			flSpeed = FASTMOVE_MAXSPEED;	// impulse 212
		else if ( flSpeed > 0 )
		{
			flSpeed *= m_flFastMoveScale;	// cheat_speed
			if ( flSpeed > FASTMOVE_MAXSPEED )
				flSpeed = FASTMOVE_MAXSPEED;
			if ( flSpeed < 1.0f )
				flSpeed = 1.0f;
		}
	}
	if ( flSpeed != pev->maxspeed )
		g_engfuncs.pfnSetClientMaxspeed( edict(), flSpeed );
	m_flSpeedApplied = pev->maxspeed;
}

// SBO 2.0 cheat_speed <n> (cheat_commands.cpp, sv_cheats): n times the normal speed; 1 ends it and impulse 212
void CBasePlayer::CheatSpeed( float flScale )
{
	m_bFastMove = flScale != 1.0f;
	m_flFastMoveScale = flScale;
	ApplySpeedOverride();
}

// SBO 2.0 (Featureful player_flicker)
void CBasePlayer::SetFlashlightFlicker( BOOL flicker )
{
	m_bFlashlightFlicker = flicker;
	if ( flicker && FlashlightIsOn() )
		m_flNextFlashlightFlick = gpGlobals->time + 0.2;
	if ( !flicker && m_bFlickerDark )
	{
		// the light comes back on for good
		m_bFlickerDark = FALSE;
		SetBits( pev->effects, EF_DIMLIGHT );
	}
}

void CBasePlayer::ResetMaxSpeed( void )
{
	if ( !IsAlive() || IsObserver() || ( m_afPhysicsFlags & PFLAG_OBSERVER ) )
		return;

	int iMaxSpeed = m_iSboMaxSpeed;

	if ( m_pActiveItem && m_pActiveItem->IsZoomSlowed() && m_iFOV != 0 && m_iFOV != 90 )
		iMaxSpeed = SBO_ZOOM_MAXSPEED;

	if ( pev->maxspeed != iMaxSpeed )
		g_engfuncs.pfnSetClientMaxspeed( edict(), iMaxSpeed );
}

// SBO 2.0: the speed a co-op level gives (player.h SBO_LEVEL_SPEED_MIN): the level speed m_iSboSpeed, but never
// below level -40's.
int SboLevelSpeed( int iSboSpeed )
{
	return iSboSpeed < SBO_LEVEL_SPEED_MIN ? SBO_LEVEL_SPEED_MIN : iSboSpeed;
}

// SBO 2.0: a level-up (the monsters' and the medikit's XP): level speed +5 and spawn health +2, as in 1.38, and the
// current max speed +10 at once (two per point of level speed, as the level-up always added) for the level speed it
// gains: nothing while the level stays at -40 or below.
void CBasePlayer::SboLevelUp( void )
{
	int iOldLevelSpeed = SboLevelSpeed( m_iSboSpeed );

	m_iSboSpeed += 5;
	m_iSboHealth += 2;
	m_iSboMaxSpeed += ( SboLevelSpeed( m_iSboSpeed ) - iOldLevelSpeed ) * 2;
	ResetMaxSpeed();
}

// SBO 2.0: the co-op teamkill / suicide penalty (CCoop::PlayerKilled): five levels down, with no lower limit. The speed it costs applies at once, the same amount the next spawn's loadout takes
// (the level speed lost above -40, SboLevelSpeed), never below SBO_MIN_MAXSPEED. A Game Master keeps his speed
// (1000 from the spawn). The dead are left to the next spawn (ResetMaxSpeed). The spawn health penalty is the
// caller's.
void CBasePlayer::SboLevelPenalty( void )
{
	int iOldLevelSpeed = SboLevelSpeed( m_iSboSpeed );

	m_iSboSpeed -= SBO_LEVEL_PENALTY_SPEED;

	if ( m_bGameMaster == 1 )
		return;

	m_iSboMaxSpeed -= iOldLevelSpeed - SboLevelSpeed( m_iSboSpeed );
	if ( m_iSboMaxSpeed < SBO_MIN_MAXSPEED )
		m_iSboMaxSpeed = SBO_MIN_MAXSPEED;
	ResetMaxSpeed();
}

void CBasePlayer::Cloak( void )
{
	m_iSpriteTexture = PRECACHE_MODEL( "sprites/white.spr" );
	m_iGlow = PRECACHE_MODEL( "sprites/glow04.spr" );

	if ( !(m_afPhysicsFlags & PFLAG_OBSERVER) && m_iCanCloak == 1 )
	{
		if ( m_iCloak == 1 )
		{
			if ( m_iCloakSoundTime < gpGlobals->time )
			{
				EMIT_SOUND( ENT(pev), CHAN_ITEM, "weapons/cloak.wav", 1, 0.8 );
				m_iCloakSoundTime = gpGlobals->time + 1;
			}
			ClientPrint( pev, HUD_PRINTCENTER, "Not Cloak" );
			pev->renderamt = 255;
			pev->renderfx = kRenderFxNone;
			pev->rendermode = kRenderNormal;
			m_iCloak = 0;
		}
		else if ( IsAlive() )	// SBO 2.0: a dead or dying player can't cloak (turning it off always works)
		{
			if ( m_iCloakSoundTime < gpGlobals->time )
			{
				EMIT_SOUND( ENT(pev), CHAN_ITEM, "weapons/cloak.wav", 1, 0.8 );

				MESSAGE_BEGIN( MSG_PVS, SVC_TEMPENTITY, pev->origin );
					WRITE_BYTE( TE_GLOWSPRITE );
					WRITE_COORD( pev->origin.x );
					WRITE_COORD( pev->origin.y );
					WRITE_COORD( pev->origin.z );
					WRITE_SHORT( m_iGlow );
					WRITE_BYTE( 1 );
					WRITE_BYTE( 128 );
					WRITE_BYTE( 250 );
				MESSAGE_END();

				MESSAGE_BEGIN( MSG_BROADCAST, SVC_TEMPENTITY );
					WRITE_BYTE( TE_DLIGHT );
					WRITE_COORD( pev->origin.x );
					WRITE_COORD( pev->origin.y );
					WRITE_COORD( pev->origin.z );
					WRITE_BYTE( 40 );
					WRITE_BYTE( 180 );
					WRITE_BYTE( 250 );
					WRITE_BYTE( 166 );
					WRITE_BYTE( 2 );
					WRITE_BYTE( 0 );
				MESSAGE_END();

				m_iCloakSoundTime = gpGlobals->time + 1;
			}
			ClientPrint( pev, HUD_PRINTCENTER, "Cloak" );
			pev->rendermode = kRenderTransAlpha;
			m_iCloak = 1;
			m_flCloakHurtTime = 0;
			m_flCloakStrikeTime = 0;
			CloakUpdate( TRUE );	// SBO 2.1: the render amount of what the player is doing (1.38: always 90)
		}
	}
}

//=========================================================
// SBO 2.1 cloak stealth. While cloaked, the render amount (what everybody sees, and what the monsters go by) follows
// what the player does: crouched CLOAK_AMT_CROUCH, standing still CLOAK_AMT_STILL, walking (up to half his max
// speed) CLOAK_AMT_WALK, running CLOAK_AMT_RUN (1.38's fixed 90), in the air CLOAK_AMT_AIR, CLOAK_AMT_HURT for
// CLOAK_HURT_TIME after a hit, and firing 60 + the weapon's sound volume / 5 (m_iWeaponVolume, the stock HL sound
// the monsters hear, which fades by 250 a second: a silenced shot shows less and for less long than a loud one).
// The amount rises at once and falls by CLOAK_FALL_RATE a second. Bounty Killer: never below CLOAK_AMT_MIN_BK, so
// a still Assassin stays a faint shape to the other players. Battle Royale has no cloak.
// Monsters, turrets and func_tank see a cloaked player only within CLOAK_SIGHT_RANGE * ( renderamt / 255 ) ^ 1.5
// (standing still or crouched: only CLOAK_SIGHT_MIN, walking about 150, running about 430, in the air or hurt about
// 1000, a normal shot about 1200, a loud one 2048), always within CLOAK_SIGHT_MIN, and a monster that saw him as
// its enemy less than CLOAK_LOSE_TIME ago at twice that (Cloak_HidesFrom). A monster that spotted him keeps him, at
// any range, while it has him in view and he stays within CLOAK_TRACK_MOVE of where it last saw him in range
// (tracking, Cloak_HidesFrom); freezing in plain view doesn't shake it off. A cloaked enemy it has not seen for
// CLOAK_FORGET_TIME is forgotten (Cloak_AfterLook): no enemy, back to alert. He is never remembered in the old-enemy
// list (PopEnemy) nor tracked unseen up close (CheckEnemy's 256-unit rule). In the dark that
// range shrinks, down to half: the player's light (Illumination: GETENTITYILLUM, for a player the light his client
// reports at his view in each move, pev->light_level, from the map's lightmaps; plus his muzzle flash) at
// CLOAK_LIGHT_BRIGHT or more counts in full, at CLOAK_LIGHT_DARK or less half, in between linearly. A flashlight that
// is on gives him away (no darkness bonus): the lightmap value doesn't include it. Typical values: an unlit corner
// 0-10, a dim corridor 15-40, a lit room 60-120, daylight 150-255.
// A strike (a melee weapon hitting a body, CloakStrike) shows him for CLOAK_STRIKE_TIME to every monster, turret and
// func_tank that has him in view, as an uncloaked player: in its view cone (monsters) and line of sight, within the
// range of a fully visible cloaked player (CLOAK_SIGHT_RANGE, down to half in the dark) (Cloak_SeesStrike). The
// others go by the range above; tracking then keeps him for the monsters that saw the strike.
//=========================================================
#define CLOAK_AMT_CROUCH	15
#define CLOAK_AMT_STILL		30
#define CLOAK_AMT_WALK		45
#define CLOAK_AMT_RUN		90
#define CLOAK_AMT_AIR		160
#define CLOAK_AMT_HURT		160
#define CLOAK_AMT_FIRE_BASE	60		// + m_iWeaponVolume / CLOAK_FIRE_VOLUME_DIV while the shot's sound lasts
#define CLOAK_FIRE_VOLUME_DIV	5
#define CLOAK_AMT_MIN_BK	50
#define CLOAK_FALL_RATE		150.0f	// render amount per second
#define CLOAK_STILL_SPEED	10.0f	// below this (units per second) the player stands still
#define CLOAK_SIGHT_RANGE	2048.0f	// the HL look distance (SBO's monsters look up to 16000 or 12000)
#define CLOAK_SIGHT_MIN		96.0f
#define CLOAK_LIGHT_BRIGHT	64		// this light or more: the full sight range
#define CLOAK_LIGHT_DARK	16		// this light or less: half the sight range
#define CLOAK_DARK_FACTOR	0.5f
#define CLOAK_LOSE_TIME		3.0f	// a chasing monster sees him at twice the range until this long without sight
#define CLOAK_FORGET_TIME	8.0f	// then it forgets him after this long without sight
#define CLOAK_TRACK_GAP		0.5f	// a monster that saw him this recently (each Look) still has him in view
#define CLOAK_TRACK_MOVE	256.0f	// tracking ends when he is this far from where it last saw him within range

void CBasePlayer::CloakUpdate( BOOL bSnap )
{
	const float flSpeed = pev->velocity.Length2D();
	const BOOL bOnGround = FBitSet( pev->flags, FL_ONGROUND ) || pev->movetype == MOVETYPE_FLY || pev->waterlevel >= 2;

	int iTarget;
	if ( !bOnGround )
		iTarget = CLOAK_AMT_AIR;
	else if ( FBitSet( pev->flags, FL_DUCKING ) || ( pev->button & IN_DUCK ) )	// crouched, moving or not (also while ducking)
		iTarget = CLOAK_AMT_CROUCH;
	else if ( flSpeed < CLOAK_STILL_SPEED )
		iTarget = CLOAK_AMT_STILL;
	else if ( pev->maxspeed > 0 && flSpeed <= pev->maxspeed * 0.5f )
		iTarget = CLOAK_AMT_WALK;
	else
		iTarget = CLOAK_AMT_RUN;

	if ( gpGlobals->time < m_flCloakHurtTime && iTarget < CLOAK_AMT_HURT )
		iTarget = CLOAK_AMT_HURT;

	if ( m_iWeaponVolume > 0 )
	{
		const int iFire = CLOAK_AMT_FIRE_BASE + m_iWeaponVolume / CLOAK_FIRE_VOLUME_DIV;
		if ( iFire > iTarget )
			iTarget = iFire;
	}

	if ( m_Mode == MODE_DM && iTarget < CLOAK_AMT_MIN_BK )	// Bounty Killer
		iTarget = CLOAK_AMT_MIN_BK;
	if ( iTarget > 255 )
		iTarget = 255;

	float flDelta = gpGlobals->time - m_flCloakLastUpdate;
	if ( flDelta < 0 || flDelta > 1.0f )
		flDelta = 0;	// a new map or a long gap: no fall this frame
	m_flCloakLastUpdate = gpGlobals->time;

	float flAmount = pev->renderamt;
	if ( bSnap || iTarget >= flAmount )
		flAmount = iTarget;
	else
	{
		flAmount -= CLOAK_FALL_RATE * flDelta;
		if ( flAmount < iTarget )
			flAmount = iTarget;
	}
	pev->renderamt = flAmount;
}

// The range at which pLooker sees the cloaked player pPlayer (the table, darkness, x 2 for a monster after him);
// bFull: as if fully visible (a strike)
static float Cloak_SightRange( CBaseEntity *pLooker, CBasePlayer *pPlayer, BOOL bFull = FALSE )
{
	const float flAmount = bFull ? 1.0f : pPlayer->pev->renderamt / 255.0f;
	float flRange = CLOAK_SIGHT_RANGE * flAmount * sqrtf( flAmount );

	// in the dark, down to half (not with the flashlight on)
	if ( !pPlayer->FlashlightIsOn() )
	{
		const int iLight = pPlayer->Illumination();
		if ( iLight <= CLOAK_LIGHT_DARK )
			flRange *= CLOAK_DARK_FACTOR;
		else if ( iLight < CLOAK_LIGHT_BRIGHT )
			flRange *= CLOAK_DARK_FACTOR + ( 1.0f - CLOAK_DARK_FACTOR ) * ( iLight - CLOAK_LIGHT_DARK ) / (float)( CLOAK_LIGHT_BRIGHT - CLOAK_LIGHT_DARK );
	}

	// a monster that is after him and saw him lately keeps track of him better
	CBaseMonster *pMonster = pLooker->MyMonsterPointer();
	if ( pMonster && (CBaseEntity *)pMonster->m_hEnemy == pPlayer
		&& gpGlobals->time - pMonster->m_flCloakEnemySeen < CLOAK_LOSE_TIME )
		flRange *= 2.0f;

	if ( flRange < CLOAK_SIGHT_MIN )
		flRange = CLOAK_SIGHT_MIN;
	return flRange;
}

static BOOL Cloak_InRange( CBaseEntity *pLooker, CBasePlayer *pPlayer )
{
	return ( pPlayer->pev->origin - pLooker->pev->origin ).Length() <= Cloak_SightRange( pLooker, pPlayer );
}

// A melee weapon hit a body (the BODYHIT sound of crowbar, sword, warhammer, chainsaw, Wong fists): for
// CLOAK_STRIKE_TIME the monsters that have the cloaked player in view see him (Cloak_SeesStrike)
void CBasePlayer::CloakStrike( void )
{
	if ( m_iCloak == 1 )
		m_flCloakStrikeTime = gpGlobals->time + CLOAK_STRIKE_TIME;
}

// During a strike, pLooker sees the cloaked player as it sees an uncloaked one: within the range of a fully visible
// cloaked player (less in the dark), in its view cone (a monster) and with a clear line of sight. The SBO Looks that
// see through walls and all around them still need both here.
static BOOL Cloak_SeesStrike( CBaseEntity *pLooker, CBasePlayer *pPlayer )
{
	if ( gpGlobals->time >= pPlayer->m_flCloakStrikeTime )
		return FALSE;
	if ( ( pPlayer->pev->origin - pLooker->pev->origin ).Length() > Cloak_SightRange( pLooker, pPlayer, TRUE ) )
		return FALSE;
	CBaseMonster *pMonster = pLooker->MyMonsterPointer();
	if ( pMonster && !pMonster->FInViewCone( pPlayer ) )
		return FALSE;
	return pLooker->FVisible( pPlayer );
}

// Tracking: a monster that spotted its cloaked enemy keeps seeing him, whatever the range, while it keeps him in view
// (it saw him at its last Look; Look still needs the view cone and a clear line of sight) and he stays within
// CLOAK_TRACK_MOVE of where it last saw him within range. Breaking the line of sight, or moving that far away while
// out of range, starts the 3 s / 8 s losing rules. Standing still in plain view does not shake a monster off.
BOOL Cloak_HidesFrom( CBaseEntity *pLooker, CBaseEntity *pTarget )
{
	if ( !pLooker || !pTarget || !pTarget->IsPlayer() )
		return FALSE;

	CBasePlayer *pPlayer = (CBasePlayer *)pTarget;
	if ( pPlayer->m_iCloak != 1 )
		return FALSE;

	CBaseMonster *pMonster = pLooker->MyMonsterPointer();
	if ( pMonster && (CBaseEntity *)pMonster->m_hEnemy == pTarget
		&& gpGlobals->time - pMonster->m_flCloakEnemySeen <= CLOAK_TRACK_GAP
		&& ( pTarget->pev->origin - pMonster->m_vecCloakSeenPos ).Length() < CLOAK_TRACK_MOVE
		&& pLooker->FVisible( pTarget ) )	// also for the SBO Looks that see through walls: a wall breaks it
		return FALSE;

	return !Cloak_InRange( pLooker, pPlayer ) && !Cloak_SeesStrike( pLooker, pPlayer );
}

// CheckEnemy: its enemy is a cloaked player that Look did not see this think: out of sight (ENEMY_OCCLUDED) and not
// attacked. Monsters whose FCanCheckAttacks doesn't ask for sight (the grunts: line of fire only) would otherwise
// shoot at an enemy a squad mate shared or that they still remember wherever he is.
BOOL Cloak_EnemyHidden( CBaseMonster *pMonster )
{
	return Cloak_IsCloaked( pMonster->m_hEnemy ) && !pMonster->HasConditions( bits_COND_SEE_ENEMY );
}

// SquadMakeEnemy: a squad mate made a cloaked player this member's enemy: it knows where he was, has not seen him
// itself (no twice the range), and forgets him like any lost cloaked enemy
void Cloak_EnemyShared( CBaseMonster *pMember )
{
	if ( Cloak_IsCloaked( pMember->m_hEnemy ) )
		pMember->m_flCloakEnemySeen = gpGlobals->time - CLOAK_LOSE_TIME;
}

// CBaseMonster::TakeDamage: hurt by a cloaked player while it has no enemy: he becomes its enemy, unseen, at the place
// of the shot (TakeDamage set m_vecEnemyLKP): the monster turns to it and searches there (combat with the enemy out of
// sight), attacks only when it sees him (the shot and the hit make him visible far: CloakUpdate), and forgets him
// after CLOAK_FORGET_TIME without sight. 1.38's alert monsters only took cover from a hit they did not see.
void Cloak_HurtBy( CBaseMonster *pMonster, CBaseEntity *pAttacker )
{
	if ( !Cloak_IsCloaked( pAttacker ) || pMonster->m_hEnemy != NULL || !pMonster->IsAlive()
		|| pMonster->IRelationship( pAttacker ) <= R_NO )
		return;

	pMonster->m_hEnemy = pAttacker;
	pMonster->m_flCloakEnemySeen = gpGlobals->time - CLOAK_LOSE_TIME;
	pMonster->SetConditions( bits_COND_NEW_ENEMY );
}

BOOL Cloak_IsCloaked( CBaseEntity *pEntity )
{
	return pEntity && pEntity->IsPlayer() && ( (CBasePlayer *)pEntity )->m_iCloak == 1;
}

// The end of every Look (CBaseMonster's and the SBO monsters' own): the time the monster last saw its enemy, then
// Cloak_ForgetCheck
void Cloak_AfterLook( CBaseMonster *pMonster )
{
	CBaseEntity *pEnemy = pMonster->m_hEnemy;
	if ( !pEnemy || pMonster->HasConditions( bits_COND_SEE_ENEMY ) || !Cloak_IsCloaked( pEnemy ) )
	{
		pMonster->m_flCloakEnemySeen = gpGlobals->time;
		// where it saw him within range: the place tracking measures his moves from (Cloak_HidesFrom)
		if ( pEnemy && Cloak_IsCloaked( pEnemy )
			&& ( Cloak_InRange( pMonster, (CBasePlayer *)pEnemy ) || Cloak_SeesStrike( pMonster, (CBasePlayer *)pEnemy ) ) )
			pMonster->m_vecCloakSeenPos = pEnemy->pev->origin;
	}
	else
		Cloak_ForgetCheck( pMonster );
}

// A cloaked enemy the monster has not seen for CLOAK_FORGET_TIME is forgotten: no enemy, combat over (MaintainSchedule
// picks an alert schedule: GetIdealState goes from combat without an enemy to alert). Also from RunAI, which skips
// Look while no client is in the monster's PVS outside combat.
void Cloak_ForgetCheck( CBaseMonster *pMonster )
{
	CBaseEntity *pEnemy = pMonster->m_hEnemy;
	if ( !pEnemy || !Cloak_IsCloaked( pEnemy ) || gpGlobals->time - pMonster->m_flCloakEnemySeen < CLOAK_FORGET_TIME )
		return;

	pMonster->m_hEnemy = NULL;
	pMonster->ClearConditions( bits_COND_SEE_ENEMY | bits_COND_ENEMY_OCCLUDED | bits_COND_ENEMY_TOOFAR | bits_COND_ENEMY_FACING_ME
		| bits_COND_CAN_RANGE_ATTACK1 | bits_COND_CAN_RANGE_ATTACK2 | bits_COND_CAN_MELEE_ATTACK1 | bits_COND_CAN_MELEE_ATTACK2 );
	if ( pMonster->m_MonsterState == MONSTERSTATE_COMBAT )
		pMonster->m_IdealMonsterState = MONSTERSTATE_ALERT;
	pMonster->m_flCloakEnemySeen = gpGlobals->time;
}

void CBasePlayer::Cybereye( void )
{
	if ( !(m_afPhysicsFlags & PFLAG_OBSERVER) && m_iCanCybereye == 1 )
	{
		if ( m_iCybereye == 1 )
		{
			UTIL_ScreenFade( this, CYBEREYE_TINT_COLOR, 0.01, 0.5, CYBEREYE_TINT_ALPHA, 0 );
			m_iCybereye = 0;
		}
		else
		{
			CybereyeTint();
			m_iCybereye = 1;
		}
		m_flCyberTintRestore = 0;
	}
}

// SBO: the cybereye's green tint, a fade that stays out until the next fade
void CBasePlayer::CybereyeTint( void )
{
	UTIL_ScreenFade( this, CYBEREYE_TINT_COLOR, 0.5, 0.5, CYBEREYE_TINT_ALPHA, FFADE_OUT | FFADE_STAYOUT );
}

// SBO 2.0: UTIL_ScreenFadeWrite sent this player a fade lasting flTime seconds (fade + hold). It replaced the
// cybereye's tint on the client (one fade at a time), so PostThink sends the tint again when it ends. A stay-out
// fade (the tint itself, or a map's) holds the screen until the next fade: nothing to restore.
void CBasePlayer::ScreenFadeSent( float flTime, int flags )
{
	if ( m_iCybereye != 1 || ( flags & FFADE_STAYOUT ) )
		m_flCyberTintRestore = 0;
	else
		m_flCyberTintRestore = gpGlobals->time + flTime;
}

//=========================================================
// Dead HEV suit prop
//=========================================================
class CDeadHEV : public CBaseMonster
{
public:
	void Spawn( void );
	int	Classify ( void ) { return	CLASS_HUMAN_MILITARY; }

	void KeyValue( KeyValueData *pkvd );

	int	m_iPose;// which sequence to display	-- temporary, don't need to save
	static char *m_szPoses[4];
};

char *CDeadHEV::m_szPoses[] = { "deadback", "deadsitting", "deadstomach", "deadtable" };

void CDeadHEV::KeyValue( KeyValueData *pkvd )
{
	if (FStrEq(pkvd->szKeyName, "pose"))
	{
		m_iPose = atoi(pkvd->szValue);
		pkvd->fHandled = TRUE;
	}
	else 
		CBaseMonster::KeyValue( pkvd );
}

LINK_ENTITY_TO_CLASS( monster_hevsuit_dead, CDeadHEV );

//=========================================================
// ********** DeadHEV SPAWN **********
//=========================================================
void CDeadHEV :: Spawn( void )
{
	PRECACHE_MODEL("models/player.mdl");
	SET_MODEL(ENT(pev), "models/player.mdl");

	pev->effects		&= EF_INVLIGHT;	// SBO 2.0 (Featureful 509a3a01): the map's "effects" 16 (light from the ceiling) is kept
	pev->yaw_speed		= 8;
	pev->sequence		= 0;
	pev->body			= 1;
	m_bloodColor		= BLOOD_COLOR_RED;

	// SBO 2.0: the map's pose is clamped to the list (SevenKewp CBarney / CScientist); an out-of-range value
	// read past m_szPoses and crashed at map load
	if ( m_iPose < 0 )
		m_iPose = 0;
	else if ( m_iPose >= (int)ARRAYSIZE( m_szPoses ) )
		m_iPose = (int)ARRAYSIZE( m_szPoses ) - 1;
	pev->sequence = LookupSequence( m_szPoses[m_iPose] );

	if (pev->sequence == -1)
	{
		ALERT ( at_console, "Dead hevsuit with bad pose\n" );
		pev->sequence = 0;
		pev->effects = EF_BRIGHTFIELD;
	}

	// Corpses have less health
	pev->health			= 8;

	MonsterInitDead();
}


class CStripWeapons : public CPointEntity
{
public:
	void	Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value );

private:
};

LINK_ENTITY_TO_CLASS( player_weaponstrip, CStripWeapons );

void CStripWeapons :: Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value )
{
	CBasePlayer *pPlayer = NULL;

	if ( pActivator && pActivator->IsPlayer() )
	{
		pPlayer = (CBasePlayer *)pActivator;
	}
	else if ( !g_pGameRules->IsDeathmatch() )
	{
		pPlayer = (CBasePlayer *)CBaseEntity::Instance( g_engfuncs.pfnPEntityOfEntIndex( 1 ) );
	}

	if ( pPlayer )
		pPlayer->RemoveAllItems( FALSE );
}


class CRevertSaved : public CPointEntity
{
public:
	void	Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value );
	void	EXPORT MessageThink( void );
	void	EXPORT LoadThink( void );
	void	KeyValue( KeyValueData *pkvd );

	virtual int		Save( CSave &save );
	virtual int		Restore( CRestore &restore );
	static	TYPEDESCRIPTION m_SaveData[];

	inline	float	Duration( void ) { return pev->dmg_take; }
	inline	float	HoldTime( void ) { return pev->dmg_save; }
	inline	float	MessageTime( void ) { return m_messageTime; }
	inline	float	LoadTime( void ) { return m_loadTime; }

	inline	void	SetDuration( float duration ) { pev->dmg_take = duration; }
	inline	void	SetHoldTime( float hold ) { pev->dmg_save = hold; }
	inline	void	SetMessageTime( float time ) { m_messageTime = time; }
	inline	void	SetLoadTime( float time ) { m_loadTime = time; }

private:
	float	m_messageTime;
	float	m_loadTime;
};

LINK_ENTITY_TO_CLASS( player_loadsaved, CRevertSaved );

TYPEDESCRIPTION	CRevertSaved::m_SaveData[] = 
{
	DEFINE_FIELD( CRevertSaved, m_messageTime, FIELD_FLOAT ),	// These are not actual times, but durations, so save as floats
	DEFINE_FIELD( CRevertSaved, m_loadTime, FIELD_FLOAT ),
};

IMPLEMENT_SAVERESTORE( CRevertSaved, CPointEntity );

void CRevertSaved :: KeyValue( KeyValueData *pkvd )
{
	if (FStrEq(pkvd->szKeyName, "duration"))
	{
		SetDuration( atof(pkvd->szValue) );
		pkvd->fHandled = TRUE;
	}
	else if (FStrEq(pkvd->szKeyName, "holdtime"))
	{
		SetHoldTime( atof(pkvd->szValue) );
		pkvd->fHandled = TRUE;
	}
	else if (FStrEq(pkvd->szKeyName, "messagetime"))
	{
		SetMessageTime( atof(pkvd->szValue) );
		pkvd->fHandled = TRUE;
	}
	else if (FStrEq(pkvd->szKeyName, "loadtime"))
	{
		SetLoadTime( atof(pkvd->szValue) );
		pkvd->fHandled = TRUE;
	}
	else 
		CPointEntity::KeyValue( pkvd );
}

void CRevertSaved :: Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value )
{
	UTIL_ScreenFadeAll( pev->rendercolor, Duration(), HoldTime(), pev->renderamt, FFADE_OUT );
	pev->nextthink = gpGlobals->time + MessageTime();
	SetThink( &CRevertSaved::MessageThink );
}


void CRevertSaved :: MessageThink( void )
{
	UTIL_ShowMessageAll( STRING(pev->message) );
	float nextThink = LoadTime() - MessageTime();
	if ( nextThink > 0 ) 
	{
		pev->nextthink = gpGlobals->time + nextThink;
		SetThink( &CRevertSaved::LoadThink );
	}
	else
		LoadThink();
}


void CRevertSaved :: LoadThink( void )
{
	// SBO: the rules decide, not the engine's deathmatch flag (0 in a one-player session): player_loadsaved does
	// nothing in SBO's modes, as on any server
	if ( !g_pGameRules->IsMultiplayer() )
	{
		SERVER_COMMAND("reload\n");
	}
}


//=========================================================
// Multiplayer intermission spots.
//=========================================================
class CInfoIntermission:public CPointEntity
{
	void Spawn( void );
	void Think( void );
};

void CInfoIntermission::Spawn( void )
{
	UTIL_SetOrigin( pev, pev->origin );
	pev->solid = SOLID_NOT;
	pev->effects = EF_NODRAW;
	pev->v_angle = g_vecZero;

	pev->nextthink = gpGlobals->time + 2;// let targets spawn!

}

void CInfoIntermission::Think ( void )
{
	edict_t *pTarget;

	// find my target
	pTarget = FIND_ENTITY_BY_TARGETNAME( NULL, STRING(pev->target) );

	if ( !FNullEnt(pTarget) )
	{
		pev->v_angle = UTIL_VecToAngles( (pTarget->v.origin - pev->origin).Normalize() );
		pev->v_angle.x = -pev->v_angle.x;
	}
}

LINK_ENTITY_TO_CLASS( info_intermission, CInfoIntermission );


//=========================================================
// chat-vgui2 branch: TraceAttack's hit messages (native port of the user's sbo_spam_throttle.sma). Each message type
// is shown to the hit player at most once per SBO_HITMSG_INTERVAL (10) seconds; the throttle is always on (the
// plugin's enable / interval cvars are gone). The times reset on (re)spawn (Spawn) and with the player object on
// connect / map change.
//=========================================================
void SboHitMessage( CBasePlayer *pPlayer, int iType, const char *pszMsg )
{
	if ( !pPlayer )
		return;

	if ( iType >= 0 && iType < SBO_HITMSG_COUNT )
	{
		float flLast = pPlayer->m_flSboHitMsgTime[iType];
		float flNow = gpGlobals->time;

		// 0: never shown; flNow < flLast: the clock went back (new map), show it
		if ( flLast > 0 && flNow >= flLast && flNow - flLast < SBO_HITMSG_INTERVAL )
			return;

		pPlayer->m_flSboHitMsgTime[iType] = flNow > 0 ? flNow : 0.001f;
	}

	ClientPrint( pPlayer->pev, HUD_PRINTTALK, pszMsg );
}
