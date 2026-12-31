//=========================================================
// Camera feeds: what a camera in the map sees, live on a screen in the map (camera_feed.cpp). The picture is a view of its
// own (V_CalcRefdef, ref_params_t::nextView), drawn before the player's into a texture (worldscreen_gl.h BeginView).
//=========================================================

#if !defined( CAMERA_FEED_H )
#define CAMERA_FEED_H

#define CAMERA_FEEDS	8	// == wsgl::FEED_MAX, WSCREEN_MAX_CAMERAS

void CameraFeed_Init( void );
void CameraFeed_Reset( void );		// VidInit: a new map

// the server's cameras (worldscreen.cpp, WSCREEN_OP_CAMERA), 0 .. CAMERA_FEEDS - 1. fov: degrees across a 4:3 picture;
// framerate: pictures a second; parent: 0, or what the camera is on (MoveWith_PlaceOnParent), with its place there
void CameraFeed_Define( int camera, bool on, const float *origin, const float *angles, float fov, float framerate,
	int parent, const float *localOrigin, const float *localAngles );
// a screen that shows the camera is in the player's view, so many pixels high, of this shape (width / height): it gets new
// pictures
void CameraFeed_Want( int camera, float tall, float aspect );
// the part of the camera's picture that a screen of this shape shows, u and v of its top left and of its bottom right
// corner. false: it is off, or has no picture yet
bool CameraFeed_Picture( int camera, float aspect, float *uv );

// entity.cpp. AddEntity: HUD_AddEntity: false: only a camera sees it and none gets a picture in this frame.
// CreateEntities: the frame's entities are known. NeedsBody (mirror.cpp): the player whose eyes the view is belongs into
// this frame's picture.
bool CameraFeed_AddEntity( int type, struct cl_entity_s *ent );
void CameraFeed_CreateEntities( void );
bool CameraFeed_AddChild( const struct cl_entity_s *owner, struct cl_entity_s *ent );	// the client's own, at that one's place
bool CameraFeed_NeedsBody( void );
// a model that only a camera sees, in another view
bool CameraFeed_IsHidden( const struct cl_entity_s *ent );

// hud_update.cpp HUD_UpdateClientData, before each frame: the field of view the engine draws all views of the frame with:
// the player's, or a wider one while a screen in view shows a camera that needs it. SetWindow (view.cpp V_CalcRefdef): the
// player's view then gets a viewport larger than the window. WindowPart: of the engine's viewport, what the window, or in a
// camera's view its picture, shows.
float CameraFeed_FrameFOV( float fov );
void CameraFeed_SetWindow( struct ref_params_s *pparams );
void CameraFeed_WindowPart( int viewport[4] );
// the triangle API's WorldToScreen and ScreenToWorld for the window, in such a frame too
int View_WorldToScreen( float *world, float *screen );
void View_ScreenToWorld( const float *screen, float *world );
bool CameraFeed_InView( void );		// a camera's view is being drawn
float CameraFeed_SinceLast( void );	// in a camera's view: seconds since its last picture, at most 0.2
float CameraFeed_ViewFOV( int &tall );	// in a camera's view: what its picture shows, degrees across 4:3, so many pixels high

// view.cpp V_CalcRefdef, the first call of a frame. ViewStart: true: pparams is a camera's view now, drawn first. ViewDone,
// at the next call: true: pparams is again what the engine passed at first, for the player's view.
bool CameraFeed_ViewStart( struct ref_params_s *pparams );
bool CameraFeed_ViewDone( struct ref_params_s *pparams );
void CameraFeed_ViewDrawing( void );	// tri.cpp HUD_DrawNormalTriangles, in a camera's view (not its sky room)
#ifdef SBO_TEST_COMMANDS
void CameraFeed_DrawTestScreens( void );	// tri.cpp HUD_DrawNormalTriangles, every view of the world
#endif
// what only a camera sees is out of sight in the other views: view.cpp, before each of them, and tri.cpp
// HUD_DrawTransparentTriangles, when the engine has drawn its entities
void CameraFeed_HideEntities( const struct ref_params_s *pparams );
void CameraFeed_ShowEntities( void );

// GameStudioModelRenderer.cpp, in a camera's view: the attachments the model gets there are put back after the view
void CameraFeed_KeepAttachments( struct cl_entity_s *ent );

#ifdef SBO_TEST_COMMANDS
void CameraFeed_TestMark( int part );	// how long the parts of a camera's view take
void CameraFeed_TestEvent( void );	// HUD_StudioEvent
#endif

#endif // CAMERA_FEED_H
