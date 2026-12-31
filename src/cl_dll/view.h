//========= Copyright © 1996-2002, Valve LLC, All rights reserved. ============
//
// Purpose: 
//
// $NoKeywords: $
//=============================================================================

#if !defined ( VIEWH )
#define VIEWH 
#pragma once

void V_StartPitchDrift( void );
void V_StopPitchDrift( void );

void V_NewMap( void );		// a new map or server (CHud::VidInit): the player has not been in the game yet
bool V_PlayerWaits( float &flSince );	// waits in the menus or stopped a moment ago; flSince: the time he was first drawn waiting

// SBO 2.4: the eye height of the player watched in first person, as received (HUD_TxferLocalOverrides); player 0: nobody
void V_WatchedEyeHeight( int player, float time, float height );

// SoHL 1.9 env_sky: the entities in the 3D sky's sky room, drawn in the sky pass only (view.cpp)
struct cl_entity_s;
void EnvSky_AddEntity( int type, struct cl_entity_s *ent );	// HUD_AddEntity
void EnvSky_CreateEntities( void );						// HUD_CreateEntities
bool EnvSky_IsSkyEntity( const struct cl_entity_s *ent );	// the studio model renderer
void EnvSky_ShowEntities( void );						// the end of a view (HUD_DrawTransparentTriangles)
void EnvSky_Reset( void );								// a new map (HUD_VidInit)
bool EnvSky_HasPass( void );							// SBO 2.3: a sky room is drawn before each view of the world
bool EnvSky_RoomEye( float *eye, bool &inRoom );		// SBO 2.4: the sky camera's eye in the sky pass being drawn

// SBO 2.3: the play area's sprites, brush entities, beams and temp entities are moved out of the sky pass (view.cpp)
struct tempent_s;
void EnvSky_SetTempEnts( struct tempent_s **ppTempEntActive );	// HUD_TempEntUpdate
void EnvSky_ShowPlayArea( void );						// the end of the sky pass (HUD_DrawTransparentTriangles)

#endif // !VIEWH