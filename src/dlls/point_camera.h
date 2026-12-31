//=========================================================
// point_camera: a camera in the map, shown live on a vgui_screen with the key "camera" (point_camera.cpp).
//=========================================================

#ifndef POINT_CAMERA_H
#define POINT_CAMERA_H

class CBasePlayer;

// the number the clients know the point_camera with this name by (1 .. WSCREEN_MAX_CAMERAS); 0: none
int PointCamera_Find( const char *name );

// the size in bytes of the message with a camera's state, and the message; pPlayer NULL: to everybody. Camera 0: nothing
int PointCamera_MessageSize( int camera );
void WScreen_WriteExact( const Vector &v );	// 12 bytes of a WScreen message: the floats, for a place that a coord can't hold
void PointCamera_Send( int camera, CBasePlayer *pPlayer );

// A vgui_screen that shows cameras: from now on the players who can see it get what its camera sees
void PointCamera_AddScreen( CBaseEntity *pScreen );
// vgui_screen.cpp: where the screen is, its front side and what it shows: the camera's number, 0 while it is off
int PointCamera_ScreenPlace( CBaseEntity *pScreen, Vector &mins, Vector &maxs, Vector &front, float &dist );

extern int g_iCameraScreens;		// of this map, since its start; 0: client.cpp has nothing to ask of the functions below

void PointCamera_StartFrame( void );	// a camera that moves in a way the clients don't know

// client.cpp. CreateBaseline: what an entity is like at the map's start. SetupVisibility, before the player's own sets are
// made: which cameras he watches. AddToFullPack: an entity that he does not get for himself: one of those cameras sees it.
// EntitySent: every other one he gets.
void PointCamera_Baseline( int e, const struct entity_state_s *pBaseline );
void PointCamera_SetView( edict_t *pClient, const Vector &vecEye );
void PointCamera_SetRoom( edict_t *pClient, unsigned char *pPVS );	// when his own set is made
BOOL PointCamera_SendsTo( int e, const edict_t *ent, edict_t *pHost );
void PointCamera_EntitySent( int e, edict_t *pHost, bool bMarked );	// bMarked: a bit in its renderfx
void PointCamera_ClientPutInServer( edict_t *pClient );	// what the last client in this slot had is forgotten
void PointCamera_ServerDeactivate( void );

#endif // POINT_CAMERA_H
