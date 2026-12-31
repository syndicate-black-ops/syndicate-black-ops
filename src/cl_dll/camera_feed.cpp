//=========================================================
// Camera feeds: what a camera in the map sees, live on a screen in the map.
//
// The engine draws a further view while V_CalcRefdef leaves nextView set, and binds no framebuffer of its own between two
// views. A camera whose screen was in the player's view at the last frame, and whose picture is due, gets the first view of
// the frame, into a texture; then the player's view is worked out from what the engine passed, as in a frame without one.
// At most one camera in a frame.
// The normal view stays as it is: a camera's view starts no animation event, moves no player's legs, places no HUD marker,
// draws the client's effects without moving them, and leaves the framebuffer, the fog, the screen fade and the engine's
// particles as they were.
// The engine has one field of view in a frame. A camera with a narrower one gets a viewport larger than its picture, so that
// the picture is the middle of what the engine draws. While a camera's is wider (the player zooms, or the camera has a wide
// lens), the frame gets the camera's, and the player's view a viewport larger than the window, in whose middle the window
// shows what his own field of view does (CameraFeed_FrameFOV).
// Limits: no new picture while the player is under water (the engine draws every view of the frame in his water fog) or a
// demo is recorded or played.
//=========================================================

// before cl_util.h with its min and max
#include <string.h>
#include <math.h>
#include <vector>
#ifdef SBO_TEST_COMMANDS
#include <algorithm>
#include <chrono>
#endif
#include "hud.h"
#include "cl_util.h"
#include "const.h"
#include "cl_entity.h"
#include "entity_types.h"
#include "ref_params.h"
#include "triangleapi.h"
#include "screenfade.h"
#include "shake.h"
#include "demo_api.h"
#include "com_model.h"
#include "r_efx.h"
#include "camera_feed.h"
#include "camera_feed_pace.h"
#include "static_props.h"
#include "view.h"
#include "pm_shared.h"
#include "worldscreen/worldscreen_gl.h"
#include "vgui_screen_shared.h"
#include "movewith_client.h"
#include "vgui2/vgui2_api.h"

extern vec3_t v_origin, v_angles, v_cl_angles, v_sim_org, v_lastAngles;
void Fog_SetFeedView( bool sky );	// tri.cpp
bool Fog_ViewHasFog( void );

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define FEED_HEIGHT		512		// pixels of a picture; its width goes with the window
#define FEED_SLOW_FRAME	0.02f	// seconds: after a frame that took longer, the one after a picture has none
#define FEED_WANTED		0.25	// seconds: a screen that was in view so long ago still gets pictures
#define FEED_MIN_FOV	10.0f	// the engine's own limits (SCR_CalcRefdef)
#define FEED_MAX_FOV	150.0f

static_assert( CAMERA_FEEDS == wsgl::FEED_MAX && CAMERA_FEEDS == WSCREEN_MAX_CAMERAS, "a texture for each camera" );

struct feed_camera_t
{
	bool	used;				// known and on
	vec3_t	origin, angles;		// angles: as a view's
	feed_move_t	move;			// on nothing: the way to the last place that the server sent
	float	fov;				// degrees across a 4:3 picture
	float	framerate;			// pictures a second
	int		parent;				// what it is on (MoveWith_PlaceOnParent), 0: nothing
	vec3_t	localOrigin, localAngles;
	bool	picture;			// it has one since it was switched on
	double	wanted;				// when a screen that shows it was last in the player's view
	float	tall;				// how many pixels high the largest one was then
	float	aspect;				// and the width / height of the widest one
	double	next;				// when its next picture is due
	double	drawn;				// when it got its last one
	float	across, up;			// half the picture's size / tan of half the field of view that it shows
	float	middle[ 2 ];		// where the view's middle is in the picture, u and v
};
static feed_camera_t s_Cameras[ CAMERA_FEEDS ];

static bool s_bPending = false;			// a camera's view is being drawn: the next call is the player's
static int s_iDrawn = -1;				// the camera
static ref_params_t s_Params;			// what the engine passed for the player's
static vec3_t s_vecView[ 5 ];			// v_origin, v_angles, v_cl_angles, v_sim_org, v_lastAngles
static screenfade_t s_Fade;
static bool s_bOverviewPass, s_bInsetPass;

// Entities that the server sends for a camera's picture only (kRenderFxCameraEntityBit; dlls/point_camera.cpp): in the
// engine's list in the frames with a picture, and in the other views of such a frame out of sight. Beams in every
// frame: at developer 1 the engine prints a line for each beam that HUD_AddEntity leaves out
#define FEED_MAX_ENTITIES	( 256 + 32 )	// of an update, and a sign above each player (CameraFeed_AddChild)
#define FEED_ENGINE_BEAMS	64	// the engine draws so many beam entities at most

struct feed_hidden_t
{
	cl_entity_t	*ent;
	vec3_t		origin, angles, attachment[ 4 ];
};
static bool s_bCameraEntity[ MAX_EDICTS ];	// by entity index: its last state from the server had the bit
static int s_iCameraEntityMsg[ MAX_EDICTS ];	// that state (messagenum)
static feed_hidden_t s_Hidden[ FEED_MAX_ENTITIES ];
static int s_iEntities = 0;				// of this frame, in s_Hidden
static int s_iBeams = 0, s_iLastBeams = 0;	// beam entities, the player's own too: of this frame, of the last one
static bool s_bHidden = false;
static bool s_bNewFrame = true;			// the next entity is a new frame's first
static bool s_bChosen = false;			// s_iChosen is this frame's
static int s_iChosen = -1;				// the camera that gets a picture in this frame, -1: none
static bool s_bPossible = false;		// at the last frame (CameraFeed_Possible)
static float s_flFrameTime = 0;			// of the last frame
static float s_flSinceLast = 0;			// seconds from the camera's last picture to the one being drawn

// The frame's field of view (CameraFeed_FrameFOV)
static float s_flFrameFOV = 90.0f;
static int s_iWindow[2] = { 0, 0 };		// the player's viewport while it is larger than the window, else 0
static float s_flWindow = 1.0f;			// its size in windows
static int s_iPicture[2] = { 0, 0 };	// the size of the picture that is being drawn

// The engine's particles and tracers, which it moves on in every view it draws
struct feed_particle_t
{
	particle_t	*particle;
	vec3_t		org, vel;
	short		color, packedColor;
	float		ramp, die;
};
static std::vector<feed_particle_t> s_Particles, s_Tracers;

static int s_iHeight = FEED_HEIGHT;
static float s_flRate = 0;		// test_cl_feed rate: of all cameras; 0: each one's own

struct feed_attachments_t
{
	cl_entity_t	*ent;
	vec3_t		attachment[ 4 ];
};
static std::vector<feed_attachments_t> s_Attachments;

#ifdef SBO_TEST_COMMANDS
struct test_screen_t
{
	bool	used;
	int		camera;
	float	corners[ 4 ][ 3 ];	// top-left, top-right, bottom-right, bottom-left
};
static test_screen_t s_TestScreens[ 16 ];
static bool s_bTestForce = false;	// a picture of camera 0 in every frame, also while the game is paused and no screen is in view
static float s_flTestWide = 0;	// the frame's field of view, at least
static particle_t *s_pTestParticle = NULL;	// test_cl_feed particle: where it started, and when
static float s_flTestParticle[2];
static int s_iTestViews = 0;	// drawn since the last report
static std::vector<float> s_TestGaps[ CAMERA_FEEDS ];	// milliseconds from one picture to the next
static int s_iTestEvents[2];	// animation events of models: of all views, and in a camera's view
static int s_iTestViewport[4];
static int s_iTestEntities[2], s_iTestLastEntities[2];	// of a frame, from the server: all, and for a camera only
// milliseconds from one frame's start to the next, of the frames with a camera's view and of those without
static std::vector<float> s_TestTimes[2];
static bool s_bTestTimes = false, s_bTestLast = false;
static std::chrono::steady_clock::time_point s_TestStart;

static void CameraFeed_TestFrame( void )
{
	const auto now = std::chrono::steady_clock::now();
	if ( s_bTestTimes && s_TestTimes[ s_bTestLast ].size() < 200000 )
		s_TestTimes[ s_bTestLast ].push_back( std::chrono::duration<float, std::milli>( now - s_TestStart ).count() );
	s_TestStart = now;
	s_bTestTimes = true;
	s_bTestLast = false;
}

#define TEST_PARTS	6
static double s_flTestParts[ TEST_PARTS ];
static std::chrono::steady_clock::time_point s_TestPart;

// the part that ends now; 0 starts the first one
void CameraFeed_TestMark( int part )
{
	const auto now = std::chrono::steady_clock::now();
	if ( part > 0 && part <= TEST_PARTS )
		s_flTestParts[ part - 1 ] += std::chrono::duration<double, std::milli>( now - s_TestPart ).count();
	s_TestPart = now;
}

void CameraFeed_TestEvent( void )
{
	s_iTestEvents[0]++;
	s_iTestEvents[1] += gHUD.m_bFeedDrawPass;
}
#endif

void CameraFeed_Define( int camera, bool on, const float *origin, const float *angles, float fov, float framerate,
	int parent, const float *localOrigin, const float *localAngles )
{
	if ( camera < 0 || camera >= CAMERA_FEEDS )
		return;
	feed_camera_t *c = &s_Cameras[ camera ];
	if ( !on )
		c->picture = false;	// black until it has a new one
	c->used = on;
	const double now = gEngfuncs.GetClientTime();
	const bool drawn = c->picture && now >= c->drawn && now - c->drawn < 0.5;
	if ( !c->parent )
		CameraFeed_MovePlace( c->move, now, c->origin, c->angles );
	CameraFeed_MoveTo( c->move, now, origin, angles, parent || !drawn, c->origin, c->angles );
	c->fov = fov;
	c->framerate = framerate;
	c->parent = parent;
	VectorCopy( localOrigin, c->localOrigin );
	VectorCopy( localAngles, c->localAngles );
}

static double CameraFeed_Step( const feed_camera_t *c )
{
	return CameraFeed_Interval( s_flRate > 0 ? s_flRate : c->framerate, c->tall );
}

void CameraFeed_Want( int camera, float tall, float aspect )
{
	if ( camera < 0 || camera >= CAMERA_FEEDS )
		return;
	feed_camera_t *c = &s_Cameras[ camera ];
	const double now = gEngfuncs.GetClientTime();
	if ( c->wanted != now )
		c->tall = c->aspect = 0;
	c->tall = max( c->tall, tall );
	c->aspect = max( c->aspect, aspect );
	c->wanted = now;
	c->next = CameraFeed_Latest( c->next, now, CameraFeed_Step( c ), s_flFrameTime );
}

static int CameraFeed_Choose( void );

static void CameraFeed_NewFrame( void )
{
	CameraFeed_ShowEntities();	// in case a view did not get to its end
	s_iEntities = 0;
	s_bChosen = false;
	s_bNewFrame = false;
}

bool CameraFeed_AddEntity( int type, struct cl_entity_s *ent )
{
	const int index = ent->index;
	if ( ( type != ET_NORMAL && type != ET_PLAYER && type != ET_BEAM ) || index <= 0 || index >= MAX_EDICTS )
		return true;
	if ( type == ET_BEAM )
		s_iBeams++;
#ifdef SBO_TEST_COMMANDS
	s_iTestEntities[0]++;
#endif

	// the bit comes with each state from the server; between two of them curstate keeps it taken off
	if ( ent->curstate.renderfx & kRenderFxCameraEntityBit )
	{
		ent->curstate.renderfx &= ~kRenderFxCameraEntityBit;
		s_bCameraEntity[ index ] = true;
		s_iCameraEntityMsg[ index ] = ent->curstate.messagenum;
	}
	else if ( ent->curstate.messagenum != s_iCameraEntityMsg[ index ] )
		s_bCameraEntity[ index ] = false;

	if ( !s_bCameraEntity[ index ] )
		return true;
#ifdef SBO_TEST_COMMANDS
	s_iTestEntities[1]++;
#endif
	if ( s_bNewFrame )
		CameraFeed_NewFrame();
	// with more beams than the engine has room for, the player's own come first
	const bool listed = type == ET_BEAM && s_iLastBeams <= FEED_ENGINE_BEAMS;
	if ( ( CameraFeed_Choose() < 0 && !listed ) || s_iEntities >= FEED_MAX_ENTITIES )
		return false;
	s_Hidden[ s_iEntities++ ].ent = ent;
	return true;
}

void CameraFeed_CreateEntities( void )
{
	if ( s_bNewFrame )
		CameraFeed_NewFrame();
	s_bNewFrame = true;
	s_iLastBeams = s_iBeams;
	s_iBeams = 0;
#ifdef SBO_TEST_COMMANDS
	memcpy( s_iTestLastEntities, s_iTestEntities, sizeof( s_iTestLastEntities ) );
	memset( s_iTestEntities, 0, sizeof( s_iTestEntities ) );
#endif
}

bool CameraFeed_AddChild( const struct cl_entity_s *owner, struct cl_entity_s *ent )
{
	if ( owner->index <= 0 || owner->index >= MAX_EDICTS || !s_bCameraEntity[ owner->index ] )
		return true;
	if ( CameraFeed_Choose() < 0 || s_iEntities >= FEED_MAX_ENTITIES )
		return false;
	s_Hidden[ s_iEntities++ ].ent = ent;
	return true;
}

bool CameraFeed_NeedsBody( void )
{
	if ( s_bNewFrame )
		CameraFeed_NewFrame();
	return CameraFeed_Choose() >= 0;
}

bool CameraFeed_IsHidden( const struct cl_entity_s *ent )
{
	const int index = ent->index;
	return !gHUD.m_bFeedDrawPass && index > 0 && index < MAX_EDICTS && s_bCameraEntity[ index ] &&
		ent == gEngfuncs.GetEntityByIndex( index );
}

static bool CameraFeed_AtHidden( const float *v, const float *hidden )
{
	return v[0] == hidden[0] && v[1] == hidden[1] && v[2] == hidden[2];
}

static vec3_t s_vecHidden;	// where they are while they are hidden

void CameraFeed_ShowEntities( void )
{
	if ( !s_bHidden || gHUD.m_bSkyDrawPass )
		return;
	s_bHidden = false;
	for ( int i = 0; i < s_iEntities; i++ )
	{
		const feed_hidden_t &h = s_Hidden[i];
		// unless the engine has set it again for a new frame
		if ( CameraFeed_AtHidden( h.ent->origin, s_vecHidden ) )
			VectorCopy( h.origin, h.ent->origin );
		if ( CameraFeed_AtHidden( h.ent->angles, s_vecHidden ) )
			VectorCopy( h.angles, h.ent->angles );
		for ( int j = 0; j < 4; j++ )
		{
			if ( CameraFeed_AtHidden( h.ent->attachment[j], s_vecHidden ) )
				VectorCopy( h.attachment[j], h.ent->attachment[j] );
		}
	}
}

// Far behind the view's camera, for the player's views. The engine draws brush entities, sprites and beams itself from one
// list for all views; models are left out by the renderer (CameraFeed_IsHidden), only what is on their attachments moves.
void CameraFeed_HideEntities( const struct ref_params_s *pparams )
{
	CameraFeed_ShowEntities();	// in case the last view did not get to its end
	if ( !s_iEntities )
		return;

	vec3_t forward;
	AngleVectors( pparams->viewangles, forward, NULL, NULL );
	VectorMA( pparams->vieworg, -65536.0f, forward, s_vecHidden );
	for ( int i = 0; i < s_iEntities; i++ )
	{
		feed_hidden_t &h = s_Hidden[i];
		VectorCopy( h.ent->origin, h.origin );
		VectorCopy( h.ent->angles, h.angles );
		memcpy( h.attachment, h.ent->attachment, sizeof( h.attachment ) );
		VectorCopy( s_vecHidden, h.ent->origin );
		VectorCopy( s_vecHidden, h.ent->angles );	// a beam's other end
		for ( int j = 0; j < 4; j++ )
			VectorCopy( s_vecHidden, h.ent->attachment[j] );
	}
	s_bHidden = true;
}

static bool CameraFeed_Possible( const ref_params_t *pparams )
{
	if ( !HUD_IsHardware() || pparams->paused || pparams->intermission || pparams->onlyClientDraw )
		return false;
	if ( gEngfuncs.pDemoAPI->IsRecording() || gEngfuncs.pDemoAPI->IsPlayingback() )
		return false;	// the engine writes and reads one view in a frame, the first
	if ( pparams->waterlevel > 2 )
		return false;
	return g_iUser1 != OBS_MAP_FREE && g_iUser1 != OBS_MAP_CHASE;
}

static bool CameraFeed_Wanted( const feed_camera_t *c, double now )
{
	return c->used && c->wanted <= now + 1.0 && now - c->wanted <= FEED_WANTED;
}

static int CameraFeed_Divisor( int a, int b )
{
	while ( b )
	{
		const int rest = a % b;
		a = b;
		b = rest;
	}
	return a;
}

float CameraFeed_FrameFOV( float fov )
{
	s_flFrameFOV = fov;
	s_flWindow = 1.0f;
	s_iWindow[0] = s_iWindow[1] = 0;

	const double now = gEngfuncs.GetClientTime();
	float need = 0;
	for ( int i = 0; i < CAMERA_FEEDS; i++ )
	{
		if ( s_Cameras[i].fov > need && CameraFeed_Wanted( &s_Cameras[i], now ) )
			need = s_Cameras[i].fov;
	}
#ifdef SBO_TEST_COMMANDS
	if ( s_flTestWide > 0 )
		need = s_flTestWide;
#endif
	const float own = min( max( fov, FEED_MIN_FOV ), FEED_MAX_FOV );
	int pip[5];
	if ( need <= own || !s_bPossible || ( g_iUser1 && gHUD.m_Spectator.InsetMode() != INSET_OFF ) ||
		VGui2_GmPip( pip[0], pip[1], pip[2], pip[3], pip[4] ) )
		return fov;		// the view of an inset, or of a Game Master's players window, has a viewport of its own

	// whole pixels on each side, in the window's shape
	int most[2];
	if ( !wsgl::Init() || !wsgl::GetMaxViewport( most ) )
		return fov;
	const double half = tan( own * ( M_PI / 360.0 ) );
	const double more = ( tan( need * ( M_PI / 360.0 ) ) / half - 1.0 ) * 0.5;	// windows on each side
	const int unit = CameraFeed_Divisor( ScreenWidth, ScreenHeight );
	int side, top;
	if ( unit >= 8 )
	{
		const int steps = max( 1, (int)ceil( more * unit - 0.001 ) );
		side = steps * ( ScreenWidth / unit );
		top = steps * ( ScreenHeight / unit );
	}
	else
	{
		// 1366 x 768: steps of half a window. Of the next sizes the first one that has its shape within a fiftieth of a
		// pixel, or the nearest one to it
		const int least = max( 1, (int)ceil( more * ScreenWidth - 0.001 ) );
		double nearest = 1.0;
		side = top = 0;
		for ( int i = least; i <= least + ScreenWidth / 16 && nearest > 0.02; i++ )
		{
			const double high = i * (double)ScreenHeight / ScreenWidth, off = fabs( high - floor( high + 0.5 ) );
			if ( off < nearest )
			{
				nearest = off;
				side = i;
				top = (int)( high + 0.5 );
			}
		}
	}
	const int wide = ScreenWidth + 2 * side, tall = ScreenHeight + 2 * top;
	// the engine takes the view's shape from a height that is one less (CameraFeed_SetWindow): the error is shared by both
	// directions, a quarter of a pixel at the window's edge
	const double share = 1.0 - (double)ScreenWidth / ( ( ScreenWidth + ScreenHeight ) * (double)tall );
	const double size = (double)wide / ScreenWidth, frame = atan( size * share * half ) * ( 360.0 / M_PI );
	if ( frame > FEED_MAX_FOV || wide > most[0] || tall > most[1] || tall - ScreenHeight < 4 )
		return fov;
	s_iWindow[0] = wide;
	s_iWindow[1] = tall;
	s_flWindow = (float)size;
	s_flFrameFOV = (float)frame;
	return s_flFrameFOV;
}

void CameraFeed_SetWindow( struct ref_params_s *pparams )
{
	if ( !s_iWindow[0] )
		return;
	pparams->viewport[0] = ( ScreenWidth - s_iWindow[0] ) / 2;
	pparams->viewport[1] = ( ScreenHeight - s_iWindow[1] ) / 2;
	pparams->viewport[2] = s_iWindow[0];
	pparams->viewport[3] = s_iWindow[1] - 1;	// one that ends below the window gets a row more there (R_SetupGL)
}

void CameraFeed_WindowPart( int viewport[4] )
{
	if ( gHUD.m_bFeedDrawPass )
	{
		viewport[0] = viewport[1] = 0;
		viewport[2] = s_iPicture[0];
		viewport[3] = s_iPicture[1];
		return;
	}
	if ( !s_iWindow[0] || viewport[2] != s_iWindow[0] )
		return;
	viewport[0] += ( viewport[2] - ScreenWidth ) / 2;
	viewport[1] += ( viewport[3] - ScreenHeight ) / 2;
	viewport[2] = ScreenWidth;
	viewport[3] = ScreenHeight;
}

int View_WorldToScreen( float *world, float *screen )
{
	const int behind = gEngfuncs.pTriAPI->WorldToScreen( world, screen );
	if ( s_iWindow[0] && !gHUD.m_bFeedDrawPass )
	{
		screen[0] *= s_flWindow;
		screen[1] *= s_flWindow;
	}
	return behind;
}

void View_ScreenToWorld( const float *screen, float *world )
{
	vec3_t point;
	VectorCopy( screen, point );
	if ( s_iWindow[0] && !gHUD.m_bFeedDrawPass )
	{
		point[0] /= s_flWindow;
		point[1] /= s_flWindow;
	}
	gEngfuncs.pTriAPI->ScreenToWorld( point, world );
}

// The camera that has waited longest for its picture, of those a screen in the player's view shows
static int CameraFeed_Due( void )
{
	const double now = gEngfuncs.GetClientTime();
	int best = -1;
	double longest = 0;
	for ( int i = 0; i < CAMERA_FEEDS; i++ )
	{
		feed_camera_t *c = &s_Cameras[i];
		if ( !c->used )
			continue;
		if ( c->next > now + 2.0 || c->wanted > now + 2.0 )
			c->next = c->wanted = 0;	// the clock went back
		if ( now - c->wanted > FEED_WANTED || !CameraFeed_IsDue( c->next, now, s_flFrameTime ) )
			continue;
		const double wait = CameraFeed_Wait( c->drawn, now, CameraFeed_Step( c ) );
		if ( best < 0 || wait > longest )
		{
			best = i;
			longest = wait;
		}
	}
#ifdef SBO_TEST_COMMANDS
	if ( s_bTestForce && s_Cameras[0].used )
		best = 0;
#endif
	// the player zooms, and the frame could not get the camera's field of view: it keeps its last picture
	if ( best >= 0 && s_flFrameFOV < gHUD.OwnFOV() && s_flFrameFOV < s_Cameras[ best ].fov )
		return -1;
	return best;
}

// This frame's camera: the first call of a frame decides
static int CameraFeed_Choose( void )
{
	if ( s_bChosen )
		return s_iChosen;
	s_bChosen = true;
	bool rest = s_iChosen >= 0 && s_flFrameTime > FEED_SLOW_FRAME;	// the player's own frame rate comes first
#ifdef SBO_TEST_COMMANDS
	rest = rest && !s_bTestForce;
#endif
	s_iChosen = rest ? -1 : CameraFeed_Due();
	return s_iChosen;
}

bool CameraFeed_InView( void )
{
	return gHUD.m_bFeedDrawPass;
}

float CameraFeed_SinceLast( void )
{
	return s_flSinceLast;
}

float CameraFeed_ViewFOV( int &tall )
{
	const feed_camera_t *c = &s_Cameras[ max( s_iDrawn, 0 ) ];
	tall = s_iPicture[1];
	// a screen that is wider than the window shows more
	const float more = max( 1.0f, c->aspect * ScreenHeight / ScreenWidth );
	return atanf( tanf( c->fov * (float)( M_PI / 360.0 ) ) * more ) * (float)( 360.0 / M_PI );
}

// head: a new particle, put before the others of its list to find them, and freed when the engine draws particles next
static void CameraFeed_ReadParticles( particle_t *head, std::vector<feed_particle_t> &list )
{
	list.clear();
	head->type = pt_static;
	head->die = -1;
	for ( particle_t *p = head->next; p; p = p->next )
	{
		feed_particle_t f;
		f.particle = p;
		VectorCopy( p->org, f.org );
		VectorCopy( p->vel, f.vel );
		f.color = p->color;
		f.packedColor = p->packedColor;
		f.ramp = p->ramp;
		f.die = p->die;
		list.push_back( f );
	}
}

// Back to where they were before the camera's view, those that are still in the list (it keeps its order)
static void CameraFeed_PutParticles( particle_t *head, const std::vector<feed_particle_t> &list )
{
	head->type = pt_static;
	head->die = -1;
	size_t next = 0;
	for ( particle_t *p = head->next; p && next < list.size(); p = p->next )
	{
		size_t i = next;
		while ( i < list.size() && list[i].particle != p )
			i++;
		if ( i == list.size() )
			continue;
		const feed_particle_t &f = list[i];
		VectorCopy( f.org, p->org );
		VectorCopy( f.vel, p->vel );
		p->color = f.color;
		p->packedColor = f.packedColor;
		p->ramp = f.ramp;
		p->die = f.die;
		next = i + 1;
	}
}

static particle_t *CameraFeed_NewTracer( void )
{
	vec3_t zero = { 0, 0, 0 };
	return gEngfuncs.pEfxAPI->R_TracerParticles( zero, zero, 0 );
}

static void CameraFeed_KeepParticles( void )
{
	s_Particles.clear();
	s_Tracers.clear();
	// all particles in use: they move on. The tracer comes first, R_AllocParticle writes that to the console.
	particle_t *tracer = CameraFeed_NewTracer();
	if ( !tracer )
		return;
	CameraFeed_ReadParticles( tracer, s_Tracers );
	particle_t *particle = gEngfuncs.pEfxAPI->R_AllocParticle( NULL );
	if ( particle )
		CameraFeed_ReadParticles( particle, s_Particles );
}

static void CameraFeed_RestoreParticles( void )
{
	if ( s_Tracers.empty() && s_Particles.empty() )
		return;
	particle_t *tracer = CameraFeed_NewTracer();
	if ( !tracer )
		return;
	CameraFeed_PutParticles( tracer, s_Tracers );
	particle_t *particle = s_Particles.empty() ? NULL : gEngfuncs.pEfxAPI->R_AllocParticle( NULL );
	if ( particle )
		CameraFeed_PutParticles( particle, s_Particles );
}

bool CameraFeed_ViewStart( struct ref_params_s *pparams )
{
#ifdef SBO_TEST_COMMANDS
	CameraFeed_TestFrame();
#endif
	const double now = gEngfuncs.GetClientTime();
	const int best = CameraFeed_Choose();
#ifdef SBO_TEST_COMMANDS
	const int paused = pparams->paused;
	if ( s_bTestForce )
		pparams->paused = 0;
#endif
	s_bPossible = CameraFeed_Possible( pparams );
	s_flFrameTime = pparams->frametime;
#ifdef SBO_TEST_COMMANDS
	pparams->paused = paused;
#endif
	if ( best < 0 || !s_bPossible || !wsgl::Init() )
		return false;

#ifdef SBO_TEST_COMMANDS
	CameraFeed_TestMark( 0 );
#endif

	// the window's shape: the engine culls by it. A view that is smaller than the window gets a viewport that is one pixel
	// larger each way (R_SetupGL).
	const int tall = min( s_iHeight, ScreenHeight - 2 );
	const int wide = min( (int)( tall * (float)ScreenWidth / ScreenHeight + 0.5f ), ScreenWidth - 1 );
	if ( tall < 32 || !wsgl::BeginView( wsgl::FEED_SLOT + best, wide + 1, tall + 1 ) )
		return false;

	s_iPicture[0] = wide + 1;
	s_iPicture[1] = tall + 1;
	feed_camera_t *c = &s_Cameras[ best ];
#ifdef SBO_TEST_COMMANDS
	if ( s_TestGaps[ best ].size() < 100000 )
		s_TestGaps[ best ].push_back( (float)( ( now - c->drawn ) * 1000.0 ) );
#endif
	s_flSinceLast = ( now >= c->drawn && now - c->drawn < 0.2 ) ? (float)( now - c->drawn ) : 0.2f;
	c->drawn = now;
	CameraFeed_KeepParticles();
	if ( c->parent )	// while what it is on isn't here: where it was
		MoveWith_PlaceOnParent( c->parent, c->localOrigin, c->localAngles, c->origin, c->angles );
	else
		CameraFeed_MovePlace( c->move, now, c->origin, c->angles );
	c->next = CameraFeed_Next( c->next, now, CameraFeed_Step( c ) );

	s_Params = *pparams;
	VectorCopy( v_origin, s_vecView[0] );
	VectorCopy( v_angles, s_vecView[1] );
	VectorCopy( v_cl_angles, s_vecView[2] );
	VectorCopy( v_sim_org, s_vecView[3] );
	VectorCopy( v_lastAngles, s_vecView[4] );
	s_bOverviewPass = gHUD.m_Spectator.m_bOverviewDrawPass;
	s_bInsetPass = gHUD.m_Spectator.m_bInsetDrawPass;
	s_Attachments.clear();

	// the engine draws the player's fade over every view
	gEngfuncs.pfnGetScreenFade( &s_Fade );
	screenfade_t none;
	memset( &none, 0, sizeof( none ) );
	gEngfuncs.pfnSetScreenFade( &none );

	VectorCopy( c->origin, pparams->vieworg );
	VectorCopy( c->angles, pparams->viewangles );
	AngleVectors( pparams->viewangles, pparams->forward, pparams->right, pparams->up );
	VectorCopy( c->origin, v_origin );
	VectorCopy( c->angles, v_angles );
	// from the top; the texture's rows start at the window's bottom
	float size = tan( min( s_flFrameFOV, FEED_MAX_FOV ) * ( M_PI / 360.0 ) ) / tan( c->fov * ( M_PI / 360.0 ) );
	size /= max( 1.0f, c->aspect * ScreenHeight / ScreenWidth );	// a screen that is wider than the window shows more
	int most[2];
	if ( size > 1.0f && wsgl::GetMaxViewport( most ) )
		size = min( size, min( ( most[0] - 4.0f ) / wide, ( most[1] - 4.0f ) / tall ) );
	const int moreWide = size > 1.0f ? (int)( ( size - 1.0f ) * wide * 0.5f ) : 0, moreTall = size > 1.0f ? (int)( ( size - 1.0f ) * tall * 0.5f ) : 0;
	pparams->viewport[0] = -moreWide;
	pparams->viewport[1] = ScreenHeight - tall - moreTall;
	pparams->viewport[2] = wide + 2 * moreWide;
	pparams->viewport[3] = tall + 2 * moreTall;
	pparams->nextView = 1;

	gHUD.m_bFeedDrawPass = true;
	gHUD.m_Spectator.m_bOverviewDrawPass = false;
	gHUD.m_Spectator.m_bInsetDrawPass = true;	// a further camera
	StaticProps_SetView( pparams->vieworg, STATICPROPS_VIEW_FEED );
	Fog_SetFeedView( EnvSky_HasPass() );

	s_iDrawn = best;
	s_bPending = true;
#ifdef SBO_TEST_COMMANDS
	s_bTestLast = true;
	CameraFeed_TestMark( 1 );
#endif
	return true;
}

bool CameraFeed_ViewDone( struct ref_params_s *pparams )
{
	if ( !s_bPending )
		return false;
	s_bPending = false;
#ifdef SBO_TEST_COMMANDS
	CameraFeed_TestMark( 5 );
#endif

	wsgl::EndView( Fog_ViewHasFog() );
	CameraFeed_RestoreParticles();
	gEngfuncs.pfnSetScreenFade( &s_Fade );
	VectorCopy( s_vecView[0], v_origin );
	VectorCopy( s_vecView[1], v_angles );
	VectorCopy( s_vecView[2], v_cl_angles );
	VectorCopy( s_vecView[3], v_sim_org );
	VectorCopy( s_vecView[4], v_lastAngles );
	gHUD.m_bFeedDrawPass = false;
	gHUD.m_Spectator.m_bOverviewDrawPass = s_bOverviewPass;
	gHUD.m_Spectator.m_bInsetDrawPass = s_bInsetPass;
	StaticProps_FeedDone();
	s_Cameras[ s_iDrawn ].picture = true;
	for ( const feed_attachments_t &a : s_Attachments )
		memcpy( a.ent->attachment, a.attachment, sizeof( a.attachment ) );
	s_Attachments.clear();
	s_iDrawn = -1;
#ifdef SBO_TEST_COMMANDS
	s_iTestViews++;
	CameraFeed_TestMark( 6 );
#endif

	// a new frame (the engine starts each one with nextView 0): the last one stopped after the camera's view
	if ( !pparams->nextView )
		return false;
	*pparams = s_Params;
	return true;
}

void CameraFeed_KeepAttachments( struct cl_entity_s *ent )
{
	feed_attachments_t a;
	a.ent = ent;
	memcpy( a.attachment, ent->attachment, sizeof( a.attachment ) );
	s_Attachments.push_back( a );
}

void CameraFeed_ViewDrawing( void )
{
	if ( s_iDrawn >= 0 )
	{
		feed_camera_t *c = &s_Cameras[ s_iDrawn ];
		int viewport[4];
		wsgl::GetViewport( viewport );
		wsgl::GetViewScale( c->across, c->up );
		c->across *= 0.5f * viewport[2] / s_iPicture[0];
		c->up *= 0.5f * viewport[3] / s_iPicture[1];
		c->middle[0] = ( viewport[0] + viewport[2] * 0.5f ) / s_iPicture[0];
		c->middle[1] = 1.0f - ( viewport[1] + viewport[3] * 0.5f ) / s_iPicture[1];
	}
#ifdef SBO_TEST_COMMANDS
	wsgl::GetViewport( s_iTestViewport );
	CameraFeed_TestMark( 2 );
#endif
}

bool CameraFeed_Picture( int camera, float aspect, float *uv )
{
	if ( camera < 0 || camera >= CAMERA_FEEDS )
		return false;
	const feed_camera_t *c = &s_Cameras[ camera ];
	if ( !c->used || !c->picture || !wsgl::HasContent( wsgl::FEED_SLOT + camera ) )
		return false;
	const float up = tanf( c->fov * (float)( M_PI / 360.0 ) ) * 0.75f;
	float x = up * aspect * c->across, y = up * c->up;
	const float most = max( x, y );
	if ( most > 0.5f )
	{
		x *= 0.5f / most;	// wider than the picture
		y *= 0.5f / most;
	}
	uv[0] = c->middle[0] - x;
	uv[1] = c->middle[1] - y;
	uv[2] = c->middle[0] + x;
	uv[3] = c->middle[1] + y;
	return true;
}

#ifdef SBO_TEST_COMMANDS
void CameraFeed_DrawTestScreens( void )
{
	if ( !wsgl::Init() )
		return;
	for ( int i = 0; i < (int)( sizeof( s_TestScreens ) / sizeof( s_TestScreens[0] ) ); i++ )
	{
		test_screen_t *s = &s_TestScreens[i];
		if ( !s->used )
			continue;
		int outside[4] = { 0, 0, 0, 0 }, behind = 0;
		for ( int k = 0; k < 4; k++ )
		{
			float scr[3];
			if ( View_WorldToScreen( s->corners[k], scr ) )
			{
				behind++;
				continue;
			}
			outside[0] += scr[0] < -1.0f;
			outside[1] += scr[0] > 1.0f;
			outside[2] += scr[1] < -1.0f;
			outside[3] += scr[1] > 1.0f;
		}
		if ( behind == 4 || ( !behind && ( outside[0] == 4 || outside[1] == 4 || outside[2] == 4 || outside[3] == 4 ) ) )
			continue;
		float side[3], down[3];
		VectorSubtract( s->corners[1], s->corners[0], side );
		VectorSubtract( s->corners[3], s->corners[0], down );
		const float aspect = sqrtf( DotProduct( side, side ) / DotProduct( down, down ) );
		if ( !gHUD.m_bFeedDrawPass && !gHUD.m_Spectator.m_bInsetDrawPass )
			CameraFeed_Want( s->camera, FEED_FULL_RATE, aspect );
		float cut[4];
		if ( !CameraFeed_Picture( s->camera, aspect, cut ) )
			continue;
		const float uv[8] = { cut[0], cut[1], cut[2], cut[1], cut[2], cut[3], cut[0], cut[3] };
		const wsgl::WorldPolygon quad = { &s->corners[0][0], uv, 4, false };
		wsgl::DrawWorldPolygons( wsgl::FEED_SLOT + s->camera, &quad, 1, false );
	}
}

// test_cl_feed camera <n> [x y z pitch yaw fov]: camera n there, without a place at the player's eyes
// test_cl_feed screen <n> <camera> [x y z yaw wide tall]: screen n (its middle; yaw: where it looks to), without a place
//   in front of the player's eyes
// test_cl_feed clear | rate <pictures a second> | height <pixels> | status
// test_cl_feed force <0 or 1>: camera 0 in every frame; fade: a red fade over the player's view for 10 seconds
// test_cl_feed wide <degrees>: the frame's field of view at least, 0: what the cameras need
// test_cl_feed particle: starts one of the engine's particles, 100 units a second up; again: how fast the last one was
static void CameraFeed_TestCommand( void )
{
	const int argc = gEngfuncs.Cmd_Argc();
	const char *what = argc > 1 ? gEngfuncs.Cmd_Argv( 1 ) : "status";
	float a[8] = { 0 };
	int n = argc > 2 ? atoi( gEngfuncs.Cmd_Argv( 2 ) ) : 0;
	if ( !strcmp( what, "clear" ) )
	{
		CameraFeed_Reset();
	}
	else if ( !strcmp( what, "rate" ) && argc > 2 )
		s_flRate = max( 0.0f, (float)atof( gEngfuncs.Cmd_Argv( 2 ) ) );
	else if ( !strcmp( what, "height" ) && argc > 2 )
		s_iHeight = max( 64, n );
	else if ( !strcmp( what, "force" ) )
		s_bTestForce = n != 0;
	else if ( !strcmp( what, "wide" ) )
		s_flTestWide = argc > 2 ? atof( gEngfuncs.Cmd_Argv( 2 ) ) : 0;
	else if ( !strcmp( what, "particle" ) )
	{
		const float time = gEngfuncs.GetClientTime();
		if ( s_pTestParticle && time > s_flTestParticle[1] )
			gEngfuncs.Con_Printf( "test_cl_feed: the particle rose %.2f units in %.3f seconds: %.2f a second\n",
				s_pTestParticle->org[2] - s_flTestParticle[0], time - s_flTestParticle[1],
				( s_pTestParticle->org[2] - s_flTestParticle[0] ) / ( time - s_flTestParticle[1] ) );
		s_pTestParticle = gEngfuncs.pEfxAPI->R_AllocParticle( NULL );
		if ( s_pTestParticle )
		{
			VectorCopy( v_origin, s_pTestParticle->org );
			s_pTestParticle->vel[2] = 100;
			s_pTestParticle->type = pt_static;
			s_pTestParticle->color = 111;
			s_pTestParticle->die = time + 60;
			s_flTestParticle[0] = v_origin[2];
			s_flTestParticle[1] = time;
		}
	}
	else if ( !strcmp( what, "fade" ) )
	{
		screenfade_t fade;
		gEngfuncs.pfnGetScreenFade( &fade );
		fade.fader = 255;
		fade.fadeg = fade.fadeb = 0;
		fade.fadealpha = 128;
		fade.fadeFlags = FFADE_OUT;
		fade.fadeSpeed = 0;
		fade.fadeEnd = gEngfuncs.GetClientTime();
		fade.fadeReset = gEngfuncs.GetClientTime() + 10;
		gEngfuncs.pfnSetScreenFade( &fade );
	}
	else if ( !strcmp( what, "camera" ) && n >= 0 && n < CAMERA_FEEDS )
	{
		feed_camera_t *c = &s_Cameras[n];
		memset( c, 0, sizeof( *c ) );
		c->used = true;
		c->across = c->up = c->middle[0] = c->middle[1] = 0.5f;
		c->fov = 75.0f;
		if ( argc >= 8 )
		{
			for ( int i = 0; i < 6 && i + 3 < argc; i++ )
				a[i] = atof( gEngfuncs.Cmd_Argv( i + 3 ) );
			c->origin[0] = a[0]; c->origin[1] = a[1]; c->origin[2] = a[2];
			c->angles[0] = a[3]; c->angles[1] = a[4]; c->angles[2] = 0;
			if ( a[5] > 0 )
				c->fov = a[5];
		}
		else
		{
			VectorCopy( v_origin, c->origin );
			VectorCopy( v_angles, c->angles );
		}
		c->framerate = 15.0f;
		CameraFeed_MoveTo( c->move, 0, c->origin, c->angles, true, c->origin, c->angles );
	}
	else if ( !strcmp( what, "screen" ) && n >= 0 && n < (int)( sizeof( s_TestScreens ) / sizeof( s_TestScreens[0] ) ) && argc > 3 )
	{
		test_screen_t *s = &s_TestScreens[n];
		s->used = true;
		s->camera = atoi( gEngfuncs.Cmd_Argv( 3 ) ) & ( CAMERA_FEEDS - 1 );
		vec3_t center, forward, right, up, angles;
		VectorClear( angles );
		float wide = 64, tall = 48;
		if ( argc >= 8 )
		{
			for ( int i = 0; i < 6 && i + 4 < argc; i++ )
				a[i] = atof( gEngfuncs.Cmd_Argv( i + 4 ) );
			center[0] = a[0]; center[1] = a[1]; center[2] = a[2];
			angles[1] = a[3];
			if ( a[4] > 0 && a[5] > 0 )
				wide = a[4], tall = a[5];
		}
		else
		{
			angles[1] = v_angles[1];
			AngleVectors( angles, forward, right, up );
			VectorMA( v_origin, 80.0f, forward, center );
			angles[1] += 180;
		}
		AngleVectors( angles, forward, right, up );
		// the viewer's right is -right
		static const float side[4] = { 0.5f, -0.5f, -0.5f, 0.5f }, high[4] = { 0.5f, 0.5f, -0.5f, -0.5f };
		for ( int k = 0; k < 4; k++ )
			for ( int i = 0; i < 3; i++ )
				s->corners[k][i] = center[i] + right[i] * side[k] * wide + up[i] * high[k] * tall;
	}
	gEngfuncs.Con_Printf( "test_cl_feed: %g pictures a second (0: each camera's own), %d high; %d camera views drawn since the last report\n",
		s_flRate, s_iHeight, s_iTestViews );
	for ( int i = 0; i < CAMERA_FEEDS; i++ )
	{
		const feed_camera_t *c = &s_Cameras[i];
		if ( c->used )
			gEngfuncs.Con_Printf( "  camera %d at %.0f %.0f %.0f angles %.0f %.0f fov %.0f, view scale %.4f %.4f, %.0f pixels high, %.1f a second%s\n", i,
				c->origin[0], c->origin[1], c->origin[2], c->angles[0], c->angles[1], c->fov, c->across, c->up, c->tall, 1.0 / CameraFeed_Step( c ),
				wsgl::HasContent( wsgl::FEED_SLOT + i ) ? "" : ", no picture yet" );
		std::vector<float> &t = s_TestGaps[i];
		if ( t.size() > 1 )
		{
			t.erase( t.begin() );	// since before the last report
			std::sort( t.begin(), t.end() );
			gEngfuncs.Con_Printf( "    %d pictures, ms between two: least %.1f, 5%% %.1f, median %.1f, 95%% %.1f, most %.1f\n",
				(int)t.size() + 1, t[0], t[ t.size() * 5 / 100 ], t[ t.size() / 2 ], t[ t.size() * 95 / 100 ], t.back() );
		}
		t.clear();
	}
	gEngfuncs.Con_Printf( "  viewport of the last one %d %d %d %d, window %d %d; animation events %d, in a camera's view %d\n",
		s_iTestViewport[0], s_iTestViewport[1], s_iTestViewport[2], s_iTestViewport[3], ScreenWidth, ScreenHeight,
		s_iTestEvents[0], s_iTestEvents[1] );
	gEngfuncs.Con_Printf( "  the frame's field of view %.2f, the player's %d; his viewport %d x %d (0: the window)\n",
		s_flFrameFOV, gHUD.m_iRenderFOV, s_iWindow[0], s_iWindow[1] );
	gEngfuncs.Con_Printf( "  entities from the server %d, of them for a camera only %d\n", s_iTestLastEntities[0], s_iTestLastEntities[1] );
	for ( int i = 0; i < 2; i++ )
	{
		std::vector<float> &t = s_TestTimes[i];
		if ( t.empty() )
			continue;
		double sum = 0;
		for ( float f : t )
			sum += f;
		std::sort( t.begin(), t.end() );
		gEngfuncs.Con_Printf( "  frames %s: %d, average %.3f ms, median %.3f, 95%% %.3f, 99%% %.3f\n", i ? "with a camera's view" : "without",
			(int)t.size(), sum / t.size(), t[ t.size() / 2 ], t[ t.size() * 95 / 100 ], t[ t.size() * 99 / 100 ] );
		t.clear();
	}
	if ( s_iTestViews )
		gEngfuncs.Con_Printf( "  ms of a camera's view: start %.3f, world and solid entities %.3f, the others %.3f, own effects %.3f, the engine's end %.3f, end %.3f\n",
			s_flTestParts[0] / s_iTestViews, s_flTestParts[1] / s_iTestViews, s_flTestParts[2] / s_iTestViews, s_flTestParts[3] / s_iTestViews,
			s_flTestParts[4] / s_iTestViews, s_flTestParts[5] / s_iTestViews );
	memset( s_flTestParts, 0, sizeof( s_flTestParts ) );
	s_iTestViews = 0;
	s_iTestEvents[0] = s_iTestEvents[1] = 0;
	s_bTestTimes = false;
}
#endif

void CameraFeed_Reset( void )
{
	// a view that did not get to its end
	if ( s_bPending )
	{
		s_bPending = false;
		wsgl::EndView( false );
		gEngfuncs.pfnSetScreenFade( &s_Fade );
	}
	wsgl::FreeViews();
	gHUD.m_bFeedDrawPass = false;
	s_Attachments.clear();
	s_Particles.clear();
	s_Tracers.clear();
	s_bPossible = false;
	s_iWindow[0] = s_iWindow[1] = 0;
	// of the last map's entities, which the engine has freed by now
	s_iEntities = 0;
	s_bHidden = false;
	s_bNewFrame = true;
	s_bChosen = false;
	s_iChosen = -1;
	memset( s_bCameraEntity, 0, sizeof( s_bCameraEntity ) );
	memset( s_iCameraEntityMsg, 0, sizeof( s_iCameraEntityMsg ) );
	memset( s_Cameras, 0, sizeof( s_Cameras ) );
#ifdef SBO_TEST_COMMANDS
	memset( s_TestScreens, 0, sizeof( s_TestScreens ) );
	s_pTestParticle = NULL;
#endif
}

void CameraFeed_Init( void )
{
#ifdef SBO_TEST_COMMANDS
	gEngfuncs.pfnAddCommand( "test_cl_feed", CameraFeed_TestCommand );
#endif
}
