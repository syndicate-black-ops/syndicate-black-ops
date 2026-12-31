// Offline test of the 3D sky's passes (the env_sky part of src/cl_dll/view.cpp, docs/ENV_SKY.md) on a stub engine. The
// real code is cut out of view.cpp and tri.cpp by run_test.sh; the engine around it does what the HL25 engine does in a
// frame:
// - CL_EmitEntities: HUD_AddEntity for every packet entity, HUD_CreateEntities, HUD_TempEntUpdate, and HUD_AddEntity
//   again for every temp entity in view;
// - V_RenderView: V_CalcRefdef and a drawn view, again while ref_params_t::nextView is set. The software engine draws one
//   view and does not look at nextView. The camera of the first view goes into a demo that is being recorded; on playback
//   it comes from the demo, and nextView is 0.
// - at the end of every view, after HUD_DrawTransparentTriangles, it draws its beams: a trail (TE_BEAMFOLLOW) gets a point
//   where its entity is at that moment, in the sky room's view too.
// Every view notes its camera and what it drew. The sky room must be in the first view only, the play area in the second
// only, whatever else is going on in the frame; and every entity must be in its place when the beams are drawn.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

typedef float vec_t;
typedef vec_t vec3_t[ 3 ];
typedef int qboolean;
typedef unsigned char byte;
#include "const.h"
#include "com_model.h"
#include "cl_entity.h"
#include "entity_types.h"
#include "r_efx.h"
#include "ref_params.h"
#include "demo_api.h"

// ------------------------------------------------------------------------------ what view.cpp's part uses of the client

#define SKY_OFF	0	// hud.h
#define SKY_ON	1

static struct
{
	int		m_iSkyMode;
	int		m_iSkyScale;
	vec3_t	m_vecSkyPos;
	bool	m_bSkyDrawPass;
} gHUD;

static cl_entity_t *Stub_GetEntityByIndex( int i );
static bool s_bRecording = false, s_bPlayback = false, s_bSpectateOnly = false;
static int Stub_IsRecording( void ) { return s_bRecording; }
static int Stub_IsPlayingback( void ) { return s_bPlayback; }
static int Stub_IsSpectateOnly( void ) { return s_bSpectateOnly; }
static bool s_bEyeInWall = false;
static int Stub_PointContents( float *, int * ) { return s_bEyeInWall ? CONTENTS_SOLID : CONTENTS_EMPTY; }
static demo_api_t s_DemoAPI = { Stub_IsRecording, Stub_IsPlayingback, NULL, NULL };
static struct
{
	cl_entity_t *( *GetEntityByIndex )( int idx );
	int ( *IsSpectateOnly )( void );
	demo_api_t *pDemoAPI;
	int ( *PM_PointContents )( float *point, int *truecontents );
} gEngfuncs = { Stub_GetEntityByIndex, Stub_IsSpectateOnly, &s_DemoAPI, Stub_PointContents };

#define VectorCopy( a, b ) { ( b )[ 0 ] = ( a )[ 0 ]; ( b )[ 1 ] = ( a )[ 1 ]; ( b )[ 2 ] = ( a )[ 2 ]; }

static void VectorMA( const float *a, float scale, const float *b, float *out )
{
	for ( int i = 0; i < 3; i++ )
		out[ i ] = a[ i ] + scale * b[ i ];
}

static void AngleVectors( const float *angles, float *forward, float *, float * )
{
	const float p = angles[ 0 ] * (float)M_PI / 180.0f, y = angles[ 1 ] * (float)M_PI / 180.0f;
	forward[ 0 ] = cosf( p ) * cosf( y );
	forward[ 1 ] = cosf( p ) * sinf( y );
	forward[ 2 ] = -sinf( p );
}

static bool s_bHardware = true;
static bool HUD_IsHardware( void ) { return s_bHardware; }
static bool s_bMasked = false;	// color writes off (env_sky_box.cpp)
static void EnvSkyBox_MaskSkyPassEnd( bool bMask ) { s_bMasked = bMask; }
static void StaticProps_SkyPassDone( void ) {}
void RenderFog( void ) {}
void RenderSkyFog( void ) {}
static void EntityGlow_SkipView( void ) {}
static void CameraFeed_ShowEntities( void ) {}	// no camera screens (point_camera)
void EnvSky_ShowPlayArea( void );	// view.h

// env_particle in the sky room (aurora/particlemgr.cpp): what this view's call got
static struct { int calls; vec3_t eye; bool inRoom, masked; } s_Aurora;
static void Aurora_DrawSkyFrame( const float *eye, bool bEyeInRoom )
{
	s_Aurora.calls++;
	VectorCopy( eye, s_Aurora.eye );
	s_Aurora.inRoom = bEyeInRoom;
	s_Aurora.masked = s_bMasked;
}

#include "env_sky_view.inc"

// the end of a view's entities (tri.cpp HUD_DrawTransparentTriangles, its env_sky part)
static void Client_DrawTransparentTriangles( void )
{
#include "env_sky_tri.inc"
}

// ------------------------------------------------------------------------------------------------------- the stub engine

struct thing_t
{
	const char	*name;
	int			type;		// ET_*
	bool		sky;		// the server's kRenderFxSkyEntityBit
	modtype_t	modeltype;
	bool		present;
	cl_entity_t	ent;
	model_t		model;
	vec3_t		origin, angles, attachment[ 4 ];	// as the engine set them
};

enum { PLAYER, LAMP, TRAIN, BEAM_ENT, ROBOT, CLOUDS, SUN, MILL, NUM_THINGS };
static thing_t s_Things[ NUM_THINGS ] =
{
	{ "player", ET_PLAYER, false, mod_studio, true, {}, {}, {}, {}, {} },
	{ "lamp", ET_NORMAL, false, mod_sprite, true, {}, {}, {}, {}, {} },
	{ "train", ET_NORMAL, false, mod_brush, true, {}, {}, {}, {}, {} },
	{ "beam", ET_BEAM, false, mod_sprite, true, {}, {}, {}, {}, {} },
	{ "robot", ET_NORMAL, false, mod_studio, true, {}, {}, {}, {}, {} },
	{ "clouds", ET_NORMAL, true, mod_brush, true, {}, {}, {}, {}, {} },
	{ "sun", ET_NORMAL, true, mod_sprite, true, {}, {}, {}, {}, {} },
	{ "mill", ET_NORMAL, true, mod_studio, true, {}, {}, {}, {}, {} },
};
static const char PLAY_AREA[] = "player lamp train beam robot";
static const char SKY_ROOM[] = "clouds sun mill";

struct temp_t
{
	const char	*name;
	bool		inview;
	TEMPENTITY	ent;
	model_t		model;
	vec3_t		origin, angles;
};
enum { SHELL, EXPLOSION, NUM_TEMPS };
static temp_t s_Temps[ NUM_TEMPS ] = { { "shell", false, {}, {}, {}, {} }, { "explosion", false, {}, {}, {}, {} } };
static TEMPENTITY *s_pTempActive = NULL;

static void Check( bool ok, const char *what, const std::string &got = "" );

struct view_t
{
	vec3_t		vieworg;
	std::string	drawn;		// names, in list order
	bool		masked;		// drawn with the color writes off from the start
	bool		sky;		// the sky room's view
	bool		beams;		// its beams are drawn with their colors
	std::string	away;		// the entities that were not in their place when the beams were drawn
	bool		aurora;		// the sky room's env_particle systems were drawn: once, from its camera, with their colors
};
static std::vector<view_t> s_Views;	// of the last frame

static vec3_t s_vecEye = { 100, 200, 64 };	// the map's camera
static vec3_t s_vecAngles = { 5, 30, 0 };
static bool s_bInset = false;				// the spectator's picture-in-picture inset follows the main view
static const vec3_t s_vecInset = { -700, 0, 90 };
static bool s_bLoseView = false;			// the frame ends after its first view (an error in the engine)
static int s_iMsg = 0;						// the server's update

static cl_entity_t s_World;
static model_t s_WorldModel;
static byte s_VisData[ 1 ];

static cl_entity_t *Stub_GetEntityByIndex( int i )
{
	if ( i == 0 )
		return &s_World;
	for ( thing_t &t : s_Things )
	{
		if ( t.ent.index == i && t.type != ET_BEAM )
			return &t.ent;
	}
	return NULL;
}

static bool Same( const float *a, const float *b ) { return a[ 0 ] == b[ 0 ] && a[ 1 ] == b[ 1 ] && a[ 2 ] == b[ 2 ]; }

static void Engine_Reset( void )
{
	EnvSky_Reset();
	EnvSky_SetTempEnts( &s_pTempActive );
	memset( &gHUD, 0, sizeof( gHUD ) );
	gHUD.m_iSkyMode = SKY_ON;
	gHUD.m_vecSkyPos[ 0 ] = 1000;
	gHUD.m_vecSkyPos[ 1 ] = -2000;
	gHUD.m_vecSkyPos[ 2 ] = 3500;
	s_bHardware = true;
	s_bRecording = s_bPlayback = s_bSpectateOnly = false;
	s_bMasked = false;
	s_bInset = false;
	s_bLoseView = false;
	s_WorldModel.type = mod_brush;
	s_WorldModel.visdata = s_VisData;
	s_World.model = &s_WorldModel;

	int n = 0;
	for ( thing_t &t : s_Things )
	{
		n++;
		t.present = true;
		t.model.type = t.modeltype;
		t.ent = {};
		t.ent.index = n;
		t.ent.model = &t.model;
	}
	for ( temp_t &t : s_Temps )
	{
		n++;
		t.inview = false;
		t.model.type = &t == &s_Temps[ SHELL ] ? mod_studio : mod_sprite;
		t.ent = {};
		t.ent.entity.model = &t.model;
		for ( int j = 0; j < 3; j++ )
		{
			t.origin[ j ] = t.ent.entity.origin[ j ] = 10.0f * n + j;
			t.angles[ j ] = t.ent.entity.angles[ j ] = 1.0f * n + j;
		}
	}
}

// CL_EmitEntities
static void Engine_EmitEntities( bool bNewUpdate )
{
	s_iMsg += bNewUpdate;

	int n = 0;
	for ( thing_t &t : s_Things )
	{
		n++;
		if ( !t.present )
			continue;

		// the engine places every entity again in each frame
		for ( int j = 0; j < 3; j++ )
		{
			t.origin[ j ] = t.ent.origin[ j ] = 100.0f * n + j + s_iMsg;
			t.angles[ j ] = t.ent.angles[ j ] = 10.0f * n + j;
			for ( int k = 0; k < 4; k++ )
				t.attachment[ k ][ j ] = t.ent.attachment[ k ][ j ] = t.origin[ j ] + 5.0f * k;
		}
		if ( bNewUpdate )
		{
			t.ent.curstate.messagenum = s_iMsg;
			// without VIS every entity is in the player's PVS, and the server marks none
			t.ent.curstate.renderfx = kRenderFxNoDissipation | ( t.sky && s_WorldModel.visdata ? kRenderFxSkyEntityBit : 0 );
		}
		EnvSky_AddEntity( t.type, &t.ent );
	}

	EnvSky_CreateEntities();

	s_pTempActive = NULL;
	for ( temp_t &t : s_Temps )
	{
		t.ent.next = s_pTempActive;
		s_pTempActive = &t.ent;
	}
	EnvSky_SetTempEnts( &s_pTempActive );
	for ( temp_t &t : s_Temps )
	{
		if ( t.inview )
			EnvSky_AddEntity( ET_TEMPENTITY, &t.ent.entity );
	}
}

// view.cpp V_CalcRefdef around the part under test: the view after the view's own code
static void Client_CalcRefdef( ref_params_t &rp )
{
	if ( V_SkyViewDone( &rp ) )
		return;

	const bool bMainView = rp.nextView == 0;
	VectorCopy( s_vecAngles, rp.viewangles );
	if ( bMainView )
	{
		VectorCopy( s_vecEye, rp.vieworg );
		rp.nextView = s_bInset;
	}
	else
	{
		VectorCopy( s_vecInset, rp.vieworg );
		rp.nextView = 0;
	}
	V_SkyViewStart( &rp );
}

// the drawn view: a model as the studio renderer decides (GameStudioModelRenderer.cpp R_StudioDrawModel), anything else
// where it is (moved away = out of the view), then the end of the view (tri.cpp HUD_DrawTransparentTriangles)
static void Engine_DrawView( const ref_params_t &rp )
{
	view_t v;
	VectorCopy( rp.vieworg, v.vieworg );
	v.masked = s_bMasked;
	v.sky = gHUD.m_bSkyDrawPass;

	auto Draw = [ & ]( const char *name, bool bDrawn )
	{
		if ( bDrawn )
			v.drawn += ( v.drawn.empty() ? "" : " " ) + std::string( name );
	};
	for ( thing_t &t : s_Things )
	{
		if ( !t.present )
			continue;
		if ( t.modeltype == mod_studio )
			Draw( t.name, gHUD.m_bSkyDrawPass == EnvSky_IsSkyEntity( &t.ent ) );
		else
			Draw( t.name, Same( t.ent.origin, t.origin ) && Same( t.ent.angles, t.angles ) );
	}
	for ( temp_t &t : s_Temps )
	{
		if ( !t.inview )
			continue;
		if ( t.model.type == mod_studio )
			Draw( t.name, gHUD.m_bSkyDrawPass == EnvSky_IsSkyEntity( &t.ent.entity ) );
		else
			Draw( t.name, Same( t.ent.entity.origin, t.origin ) && Same( t.ent.entity.angles, t.angles ) );
	}

	s_Aurora = {};
	Client_DrawTransparentTriangles();
	v.aurora = s_Aurora.calls == 1 && Same( s_Aurora.eye, rp.vieworg ) && !s_Aurora.masked
		&& s_Aurora.inRoom == !s_bEyeInWall;
	Check( v.aurora || !s_Aurora.calls, "env_particle in the sky: once, from the sky camera, with its colors" );

	// R_BeamDrawList: the trails go on to their entities, or to an attachment
	v.beams = !s_bMasked;
	for ( thing_t &t : s_Things )
	{
		bool ok = !t.present || Same( t.ent.origin, t.origin );
		for ( int k = 0; k < 4 && t.present; k++ )
			ok = ok && Same( t.ent.attachment[ k ], t.attachment[ k ] );
		if ( !ok )
			v.away += ( v.away.empty() ? "" : " " ) + std::string( t.name );
	}
	s_Views.push_back( v );
}

static ref_params_t s_Demo;		// the camera in the demo (CL_SetDemoViewInfo)

// V_RenderView
static void Engine_RenderView( void )
{
	s_Views.clear();
	ref_params_t rp = {};
	do
	{
		Client_CalcRefdef( rp );
		if ( s_Views.empty() && s_bRecording )
			s_Demo = rp;
		if ( s_Views.empty() && s_bPlayback && !s_bSpectateOnly )	// CL_GetDemoViewInfo
		{
			rp = s_Demo;
			rp.nextView = 0;
		}
		Engine_DrawView( rp );
	}
	while ( s_bHardware && rp.nextView && !s_bLoseView );
}

static void Engine_Frame( bool bNewUpdate = true )
{
	Engine_EmitEntities( bNewUpdate );
	Engine_RenderView();
}

// ------------------------------------------------------------------------------------------------------------ the checks

static int s_iChecks = 0, s_iFailed = 0;
static const char *s_pszTest = "";

static void Check( bool ok, const char *what, const std::string &got )
{
	s_iChecks++;
	if ( ok )
		return;
	s_iFailed++;
	printf( "FAIL %s: %s%s%s\n", s_pszTest, what, got.empty() ? "" : ", got: ", got.c_str() );
}

static void CheckView( size_t i, const float *vieworg, const std::string &drawn )
{
	if ( i >= s_Views.size() )
	{
		Check( false, "a view is missing", std::to_string( s_Views.size() ) + " views" );
		return;
	}
	const view_t &v = s_Views[ i ];
	const std::string which = "view " + std::to_string( i + 1 );
	Check( Same( v.vieworg, vieworg ), ( which + ": its camera" ).c_str(),
		std::to_string( v.vieworg[ 0 ] ) + " " + std::to_string( v.vieworg[ 1 ] ) + " " + std::to_string( v.vieworg[ 2 ] ) );
	Check( v.drawn == drawn, ( which + " must draw: " + drawn ).c_str(), v.drawn );
	Check( !v.masked, ( which + " must draw its colors" ).c_str() );
	// without VIS nothing tells which systems stand in the sky room
	Check( v.aurora == ( v.sky && s_WorldModel.visdata ), ( which + ": the sky room's env_particle in its view only" ).c_str() );
	Check( v.beams == !v.sky, ( which + ": the colors of the beams in the map's view only" ).c_str() );
	Check( v.away.empty(), ( which + ": everything must be in its place when the engine draws its trails" ).c_str(), v.away );
}

// after a frame everything is where the engine put it (the HUD, the next frame's interpolation and think code read it)
static void CheckAllBack( void )
{
	for ( thing_t &t : s_Things )
	{
		bool ok = !t.present || ( Same( t.ent.origin, t.origin ) && Same( t.ent.angles, t.angles ) );
		for ( int k = 0; k < 4 && t.present; k++ )
			ok = ok && Same( t.ent.attachment[ k ], t.attachment[ k ] );
		Check( ok, ( std::string( t.name ) + " must be back in its place after the frame" ).c_str() );
		Check( !( t.ent.curstate.renderfx & kRenderFxSkyEntityBit ), "the sky bit must be off again" );
	}
	for ( temp_t &t : s_Temps )
		Check( Same( t.ent.entity.origin, t.origin ) && Same( t.ent.entity.angles, t.angles ),
			( std::string( t.name ) + " must be back in its place after the frame" ).c_str() );
}

// the frame's views: the sky room from the sky camera, then the play area from the eye
static void CheckSkyFrame( const std::string &temps = "" )
{
	Check( s_Views.size() == 2, "two views", std::to_string( s_Views.size() ) );
	CheckView( 0, gHUD.m_vecSkyPos, SKY_ROOM );
	CheckView( 1, s_vecEye, PLAY_AREA + temps );
	CheckAllBack();
}

static void Test_Passes( void )
{
	s_pszTest = "passes";
	Engine_Reset();
	Engine_Frame();
	CheckSkyFrame();
	Engine_Frame( false );	// a frame between two updates of the server
	CheckSkyFrame();
	s_bEyeInWall = true;	// a parallax scale moved the sky camera into a wall
	Engine_Frame();
	CheckSkyFrame();
	s_bEyeInWall = false;
}

// a shell and an explosion in view: they are added after HUD_CreateEntities
static void Test_TempEntities( void )
{
	s_pszTest = "temp entities";
	Engine_Reset();
	s_Temps[ SHELL ].inview = true;
	Engine_Frame();
	CheckSkyFrame( " shell" );
	s_Temps[ EXPLOSION ].inview = true;
	Engine_Frame( false );
	CheckSkyFrame( " shell explosion" );
	Engine_Frame();
	CheckSkyFrame( " shell explosion" );
	s_Temps[ SHELL ].inview = s_Temps[ EXPLOSION ].inview = false;
	Engine_Frame();
	CheckSkyFrame();
}

// a frame without any entity of the server (nothing in view, or the first frames), with and without a temp entity
static void Test_NoEntities( void )
{
	s_pszTest = "no entities";
	Engine_Reset();
	Engine_Frame();
	for ( int temp = 0; temp < 2; temp++ )
	{
		for ( thing_t &t : s_Things )
			t.present = false;
		s_Temps[ EXPLOSION ].inview = temp != 0;
		Engine_Frame();
		Check( s_Views.size() == 2, "two views", std::to_string( s_Views.size() ) );
		CheckView( 0, gHUD.m_vecSkyPos, "" );
		CheckView( 1, s_vecEye, temp ? "explosion" : "" );
		CheckAllBack();

		s_Temps[ EXPLOSION ].inview = false;
		for ( thing_t &t : s_Things )
			t.present = true;
		Engine_Frame();
		CheckSkyFrame();
	}
}

static void Test_SkyOff( void )
{
	s_pszTest = "sky off";
	Engine_Reset();
	s_Temps[ EXPLOSION ].inview = true;
	gHUD.m_iSkyMode = SKY_OFF;
	Engine_Frame();
	Check( s_Views.size() == 1, "one view", std::to_string( s_Views.size() ) );
	CheckView( 0, s_vecEye, std::string( PLAY_AREA ) + " explosion" );
	CheckAllBack();
}

// a map compiled without VIS: the sky room cannot be told from the play area, so nothing is taken out of the sky: what
// the engine draws itself (brush entities, sprites) shows in both views, the models in the map's only
static void Test_NoVis( void )
{
	s_pszTest = "no VIS";
	Engine_Reset();
	s_WorldModel.visdata = NULL;
	s_Temps[ EXPLOSION ].inview = true;
	for ( int i = 0; i < 2; i++ )
	{
		Engine_Frame();
		Check( s_Views.size() == 2, "two views", std::to_string( s_Views.size() ) );
		CheckView( 0, gHUD.m_vecSkyPos, "lamp train beam clouds sun explosion" );
		CheckView( 1, s_vecEye, std::string( PLAY_AREA ) + " " + SKY_ROOM + " explosion" );
		CheckAllBack();
	}
}

// the only view of a frame on the software renderer is the map's
static void Test_Software( void )
{
	s_pszTest = "software renderer";
	Engine_Reset();
	s_bHardware = false;
	s_Temps[ EXPLOSION ].inview = true;
	for ( int i = 0; i < 2; i++ )
	{
		Engine_Frame();
		Check( s_Views.size() == 1, "one view", std::to_string( s_Views.size() ) );
		CheckView( 0, s_vecEye, std::string( PLAY_AREA ) + " explosion" );
		Check( !s_bMasked, "the HUD must draw its colors" );
		CheckAllBack();
	}
}

// a demo holds the player's camera, not the sky's, and shows the map; the HUD keeps its colors
static void Test_Demo( void )
{
	s_pszTest = "demo";
	const std::string all = std::string( PLAY_AREA ) + " explosion";
	Engine_Reset();
	s_Temps[ EXPLOSION ].inview = true;
	Engine_Frame();
	CheckSkyFrame( " explosion" );

	s_bRecording = true;
	Engine_Frame();
	Check( Same( s_Demo.vieworg, s_vecEye ), "the camera in the demo must be the player's" );
	Check( s_Views.size() == 1, "recording: one view", std::to_string( s_Views.size() ) );
	CheckView( 0, s_vecEye, all );
	CheckAllBack();

	s_bRecording = false;
	Engine_Frame();
	CheckSkyFrame( " explosion" );

	s_bPlayback = true;
	const vec3_t eye = { s_vecEye[ 0 ], s_vecEye[ 1 ], s_vecEye[ 2 ] };
	s_vecEye[ 0 ] += 500;	// the client's own idea of the camera does not count
	for ( int i = 0; i < 2; i++ )
	{
		Engine_Frame();
		Check( s_Views.size() == 1, "playback: one view", std::to_string( s_Views.size() ) );
		CheckView( 0, eye, all );
		Check( !s_bMasked, "playback: the HUD must draw its colors" );
		CheckAllBack();
	}
	VectorCopy( eye, s_vecEye );

	// a viewer of an HLTV proxy or of its demo makes his own view
	s_bSpectateOnly = true;
	Engine_Frame();
	CheckSkyFrame( " explosion" );
	s_bPlayback = false;
	Engine_Frame();
	CheckSkyFrame( " explosion" );
}

static void Test_Scale( void )
{
	s_pszTest = "scale";
	Engine_Reset();
	gHUD.m_iSkyScale = 16;
	Engine_Frame();
	const vec3_t cam = { gHUD.m_vecSkyPos[ 0 ] + s_vecEye[ 0 ] / 16, gHUD.m_vecSkyPos[ 1 ] + s_vecEye[ 1 ] / 16,
		gHUD.m_vecSkyPos[ 2 ] + s_vecEye[ 2 ] / 16 };
	CheckView( 0, cam, SKY_ROOM );
	CheckView( 1, s_vecEye, PLAY_AREA );
	CheckAllBack();
}

// the spectator's inset: each of the two views has its own sky room
static void Test_Inset( void )
{
	s_pszTest = "inset";
	Engine_Reset();
	s_bInset = true;
	s_Temps[ EXPLOSION ].inview = true;
	Engine_Frame();
	Check( s_Views.size() == 4, "four views", std::to_string( s_Views.size() ) );
	for ( int i = 0; i < 2; i++ )
	{
		CheckView( i * 2, gHUD.m_vecSkyPos, SKY_ROOM );
		CheckView( i * 2 + 1, i ? s_vecInset : s_vecEye, std::string( PLAY_AREA ) + " explosion" );
	}
	CheckAllBack();
}

// a frame that ended after its sky room: the next one has both views again
static void Test_LostView( void )
{
	s_pszTest = "lost view";
	Engine_Reset();
	s_Temps[ EXPLOSION ].inview = true;
	s_bLoseView = true;
	Engine_Frame();
	Check( s_Views.size() == 1, "one view", std::to_string( s_Views.size() ) );
	s_bLoseView = false;
	Engine_Frame();
	CheckView( 0, gHUD.m_vecSkyPos, SKY_ROOM );
	CheckView( 1, s_vecEye, std::string( PLAY_AREA ) + " explosion" );
	Engine_Frame();
	CheckSkyFrame( " explosion" );
}

// a frame that ended after its sky room, and then a new map: the engine has freed the old one's entities
static void Test_LostViewNewMap( void )
{
	s_pszTest = "lost view, new map";
	Engine_Reset();
	model_t brush = {};
	brush.type = mod_brush;
	cl_entity_t *pOld = new cl_entity_t[ 2 ]();
	for ( int i = 0; i < 2; i++ )
	{
		pOld[ i ].index = 100 + i;
		pOld[ i ].model = &brush;
		pOld[ i ].curstate.messagenum = 1;
		pOld[ i ].curstate.renderfx = i ? kRenderFxSkyEntityBit : 0;
		EnvSky_AddEntity( ET_NORMAL, &pOld[ i ] );
	}
	EnvSky_CreateEntities();
	s_bLoseView = true;
	Engine_RenderView();
	delete[] pOld;		// AddressSanitizer: nothing may touch them any more
	Engine_Reset();
	Engine_Frame();
	CheckSkyFrame();
}

int main( void )
{
	setvbuf( stdout, NULL, _IONBF, 0 );	// what failed stays readable when a sanitizer ends the test
	Test_Passes();
	Test_TempEntities();
	Test_NoEntities();
	Test_SkyOff();
	Test_NoVis();
	Test_Software();
	Test_Demo();
	Test_Scale();
	Test_Inset();
	Test_LostView();
	Test_LostViewNewMap();

	if ( s_iFailed )
	{
		printf( "env_sky view test: %d of %d checks FAILED\n", s_iFailed, s_iChecks );
		return 1;
	}
	printf( "env_sky view test: all %d checks passed\n", s_iChecks );
	return 0;
}
