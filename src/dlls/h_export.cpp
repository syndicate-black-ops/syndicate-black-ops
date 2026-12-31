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

===== h_export.cpp ========================================================

  Entity classes exported by Halflife.

*/

#include "extdll.h"
#include "util.h"

#include "cbase.h"
#include "sbo_test.h"	// SBO_TEST_COMMANDS builds: the test layer (docs/dev/ENTITY_TESTS.md)
#include "cheat_commands.h"
#include "client.h"

// Holds engine functionality callbacks
enginefuncs_t g_engfuncs;
globalvars_t  *gpGlobals;

// Entity numbers and offsets are places in the engine's entity list, and the game asks for them all the time: several
// times for each entity in each player's packet. It works them out itself while a map runs instead of going through the
// engine and Metamod. The engine gives the list to ServerActivate; before that, after ServerDeactivate, and for
// everything that is not in the list, the engine is asked as always.
static edict_t *s_pEntityList;
static unsigned int s_cbEntityList;	// 0: no list
static int ( *s_pfnIndexOfEdict )( const edict_t *pEdict );
static int ( *s_pfnEntOffsetOfPEntity )( const edict_t *pEdict );
static edict_t *( *s_pfnPEntityOfEntOffset )( int iEntOffset );

static int EntityList_IndexOfEdict( const edict_t *pEdict )
{
	unsigned int offset = (const char *)pEdict - (const char *)s_pEntityList;
	return offset < s_cbEntityList ? offset / sizeof( edict_t ) : s_pfnIndexOfEdict( pEdict );
}

static int EntityList_EntOffsetOfPEntity( const edict_t *pEdict )
{
	unsigned int offset = (const char *)pEdict - (const char *)s_pEntityList;
	return offset < s_cbEntityList ? offset : s_pfnEntOffsetOfPEntity( pEdict );
}

static edict_t *EntityList_PEntityOfEntOffset( int iEntOffset )
{
	return (unsigned int)iEntOffset < s_cbEntityList ? (edict_t *)( (char *)s_pEntityList + iEntOffset ) : s_pfnPEntityOfEntOffset( iEntOffset );
}

static void EntityList_HookEngine( enginefuncs_t *pFuncs )
{
	s_pfnIndexOfEdict = pFuncs->pfnIndexOfEdict;
	s_pfnEntOffsetOfPEntity = pFuncs->pfnEntOffsetOfPEntity;
	s_pfnPEntityOfEntOffset = pFuncs->pfnPEntityOfEntOffset;
	pFuncs->pfnIndexOfEdict = EntityList_IndexOfEdict;
	pFuncs->pfnEntOffsetOfPEntity = EntityList_EntOffsetOfPEntity;
	pFuncs->pfnPEntityOfEntOffset = EntityList_PEntityOfEntOffset;
}

void EntityList_Set( edict_t *pEdictList )
{
	s_pEntityList = pEdictList;
	s_cbEntityList = pEdictList ? gpGlobals->maxEntities * sizeof( edict_t ) : 0;
}

#ifdef _WIN32

// Required DLL entry point
BOOL WINAPI DllMain(
   HINSTANCE hinstDLL,
   DWORD fdwReason,
   LPVOID lpvReserved)
{
	if      (fdwReason == DLL_PROCESS_ATTACH)
    {
    }
	else if (fdwReason == DLL_PROCESS_DETACH)
    {
    }
	return TRUE;
}

void DLLEXPORT GiveFnptrsToDll(	enginefuncs_t* pengfuncsFromEngine, globalvars_t *pGlobals )
{
	memcpy(&g_engfuncs, pengfuncsFromEngine, sizeof(enginefuncs_t));
	EntityList_HookEngine( &g_engfuncs );
	SBO_TEST_CALL( Test_HookEngine( &g_engfuncs ) );	// test builds: trace and seed wrappers (sbo_test.cpp)
	Cheat_HookEngine( &g_engfuncs );	// SBO 2.0: notes the map's precaches for ent_create / npc_create (cheat_commands.cpp)
	gpGlobals = pGlobals;
}


#else

extern "C" {

void GiveFnptrsToDll(	enginefuncs_t* pengfuncsFromEngine, globalvars_t *pGlobals )
{
	memcpy(&g_engfuncs, pengfuncsFromEngine, sizeof(enginefuncs_t));
	EntityList_HookEngine( &g_engfuncs );
	SBO_TEST_CALL( Test_HookEngine( &g_engfuncs ) );	// test builds: trace and seed wrappers (sbo_test.cpp)
	Cheat_HookEngine( &g_engfuncs );	// SBO 2.0: notes the map's precaches for ent_create / npc_create (cheat_commands.cpp)
	gpGlobals = pGlobals;
}

}

#endif
