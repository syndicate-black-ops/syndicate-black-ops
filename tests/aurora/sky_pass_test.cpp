// env_particle in the 3D sky (src/cl_dll/aurora/particlemgr.cpp): which pass of a frame a system runs and shows in, with
// the particle editor's engine shim (tools/aurora-editor/core/shim.cpp). The PVS here: a map and two sky rooms, each a
// box of its own; a view sees the room it is in and no other, as the engine's VIS has it for sealed rooms.

#include <stdio.h>
#include <string.h>
#include <math.h>
#include <string>

#include "hud.h"
#include "cl_util.h"
#include "cl_entity.h"
#include "entity_state.h"
#include "triangleapi.h"
#include "particlemgr.h"
#include "particlesys.h"

extern "C" {
void ae_init( int seed );
float *ae_params( void );
void ae_file_add( const char *name, const unsigned char *data, int len );
void ae_sprite_add( const char *name, int numframes );
void ae_message( int flags, int id, float ox, float oy, float oz, float ax, float ay, float az, int target,
	int attachment, const char *script );
}

enum { MSG_ON = 1, MSG_ONESHOT = 2, MSG_FOLLOW = 8 };
enum { P_TIME = 0, P_TARGET_X = 35, P_ATT0_X = 41 };	// shim.cpp's parameter layout

static int s_failures = 0;
#define CHECK( cond, what ) do { if ( !( cond ) ) { printf( "FAIL %s (%s:%d)\n", what, __FILE__, __LINE__ ); \
	s_failures++; } else printf( "ok   %s\n", what ); } while ( 0 )

// ------------------------------------------------------------------------------------------ the engine's side
struct room_t { float x0, x1; };	// a slab of the x axis
static const room_t MAP = { -1000, 1000 }, SKY_A = { 2000, 2400 }, SKY_B = { 4000, 4400 }, EVERYTHING = { -1e9f, 1e9f };
static const room_t *s_pView = &MAP;	// the room of the view being drawn

static int BoxInPVS( float *mins, float *maxs )
{
	return maxs[0] >= s_pView->x0 && mins[0] <= s_pView->x1;
}

static int s_iQuads;
static void Begin( int ) { s_iQuads++; }

static float s_flTime;

// one pass: what it draws
static int MapPass( const room_t &room = MAP )
{
	s_pView = &room;
	s_iQuads = 0;
	Aurora_DrawFrame();
	return s_iQuads;
}

static int SkyPass( const room_t &room, bool bEyeInRoom = true )
{
	s_pView = bEyeInRoom ? &room : &EVERYTHING;
	s_iQuads = 0;
	const float eye[3] = { room.x0 + 10, 0, 0 };
	Aurora_DrawSkyFrame( eye, bEyeInRoom );
	return s_iQuads;
}

static void NextFrame( void )
{
	s_flTime += 0.05f;
	ae_params()[P_TIME] = s_flTime;
}

// the age of a system's emitter particle: how long the system was simulated
static float Age( int id )
{
	const ParticleSystem *pSys = g_ParticleSystems.FindSystem( id );
	return pSys && pSys->m_pActiveParticle ? pSys->m_pActiveParticle->age : 0;
}

static bool Near( float a, float b ) { return fabs( a - b ) < 0.001f; }

static void Reset( void )
{
	Aurora_VidInit();
	ae_init( 1 );
	ae_sprite_add( "sprites/test.spr", 1 );
	gEngfuncs.pTriAPI->BoxInPVS = BoxInPVS;
	gEngfuncs.pTriAPI->Begin = Begin;
	// the only particle is the main one, on the emitter
	const std::string text = "\"particles\" \"10\"\n\"maintype\" \"src\"\n{\n\"name\" \"src\"\n\"sprite\" \"sprites/test.spr\"\n"
		"\"lifetime\" \"1\"\n\"startsize\" \"4\"\n\"startalpha\" \"1\"\n}\n";
	ae_file_add( "aurora/dot.aur", (const unsigned char *)text.c_str(), (int)text.size() );
	s_flTime += 10;
	NextFrame();
	MapPass();	// a frame without systems
	NextFrame();
}

static void Add( int id, float x )
{
	ae_message( MSG_ON, id, x, 0, 0, 0, 0, 0, 0, -1, "aurora/dot.aur" );
}

// ------------------------------------------------------------------------------------------ the checks
static void Places( void )
{
	Reset();
	Add( 5, 100 );		// in the map
	Add( 6, 2100 );		// in sky room A
	Add( 7, 4100 );		// in sky room B

	int iSky = 0, iMap = 0;
	bool bSkyRight = true, bMapRight = true;
	for ( int i = 0; i < 20; i++ )
	{
		iSky += SkyPass( SKY_A );
		bSkyRight = bSkyRight && ( g_ParticleSystems.FindSystem( 6 )->m_bVisible && !g_ParticleSystems.FindSystem( 5 )->m_bVisible
			&& !g_ParticleSystems.FindSystem( 7 )->m_bVisible );
		iMap += MapPass();
		bMapRight = bMapRight && ( g_ParticleSystems.FindSystem( 5 )->m_bVisible && !g_ParticleSystems.FindSystem( 6 )->m_bVisible
			&& !g_ParticleSystems.FindSystem( 7 )->m_bVisible );
		NextFrame();
	}
	CHECK( bSkyRight, "sky pass of room A: only the system in room A" );
	CHECK( bMapRight, "the map's view: only the system in the map" );
	CHECK( iSky == 20, "20 frames: the sky pass draws one system each" );
	CHECK( iMap == 20, "20 frames: the map's view draws one system each" );
	// the first step of each clock is at most a tenth of a second
	const float flMap = Age( 5 ), flSky = Age( 6 );
	CHECK( flSky > 0.9f && flSky < 1.11f && Near( flMap, 1.0f ), "both simulated once per frame" );
	CHECK( Age( 7 ) == 0, "the other sky room's system stands still" );

	// the other room's sky (zones, Activator only)
	const float flA = Age( 6 );
	iSky = 0;
	for ( int i = 0; i < 10; i++ )
	{
		iSky += SkyPass( SKY_B );
		MapPass();
		NextFrame();
	}
	CHECK( iSky == 10, "sky pass of room B: one system" );
	CHECK( Age( 7 ) > 0.4f && Near( Age( 6 ), flA ), "room B's runs now, room A's stands still" );
}

static void TwoViews( void )
{
	// a spectator's inset or the Game Master's window: sky pass and view twice in one frame
	Reset();
	Add( 5, 100 );
	Add( 6, 2100 );
	SkyPass( SKY_A ); MapPass(); SkyPass( SKY_A ); MapPass();
	const float flMap = Age( 5 ), flSky = Age( 6 );
	int iSky = 0, iMap = 0;
	for ( int i = 0; i < 10; i++ )
	{
		NextFrame();
		iSky += SkyPass( SKY_A ); iMap += MapPass(); iSky += SkyPass( SKY_A ); iMap += MapPass();
	}
	CHECK( iSky == 20 && iMap == 20, "two views a frame: drawn in both" );
	CHECK( Near( Age( 5 ) - flMap, 0.5f ) && Near( Age( 6 ) - flSky, 0.5f ), "two views a frame: simulated once" );
}

static void Drift( void )
{
	// particles that left the sky room for the map's space
	Reset();
	Add( 6, 2100 );
	SkyPass( SKY_A ); MapPass();
	ParticleSystem *pSys = g_ParticleSystems.FindSystem( 6 );
	pSys->m_pActiveParticle->m_fSize = 1500;	// reaches from x 2100 to 600, into the map
	int iSky = 0, iMap = 0;
	for ( int i = 0; i < 5; i++ )
	{
		NextFrame();
		iSky += SkyPass( SKY_A ); iMap += MapPass();
	}
	CHECK( iSky == 5 && iMap == 0, "its particles reach into the map: still drawn in the sky only" );

	// the sky off, or a demo: no sky pass
	const float flAge = Age( 6 );
	NextFrame();
	CHECK( MapPass() == 0 && Near( Age( 6 ), flAge ), "no sky pass any more: not drawn, stands still" );
}

static void Inside( void )
{
	// the player flies through the sky room: the system is around him, not in his sky
	Reset();
	Add( 6, 2100 );
	SkyPass( SKY_A ); MapPass( SKY_A );
	int iSky = 0, iMap = 0;
	const float flAge = Age( 6 );
	for ( int i = 0; i < 5; i++ )
	{
		NextFrame();
		iSky += SkyPass( SKY_A ); iMap += MapPass( SKY_A );
	}
	CHECK( iSky == 0 && iMap == 5, "the view is in the sky room: drawn there, not in the sky" );
	CHECK( Near( Age( 6 ) - flAge, 0.25f ), "and simulated once per frame" );
	NextFrame();
	SkyPass( SKY_A ); MapPass();
	NextFrame();
	CHECK( SkyPass( SKY_A ) == 1 && MapPass() == 0, "back in the map: in the sky again" );
}

static void EyeInWall( void )
{
	// with a scale the sky camera can move into a wall, where the engine's PVS is everything
	Reset();
	Add( 5, 100 );
	Add( 8, 1500 );		// in the map, but nowhere near the view (not in its PVS)
	Add( 6, 2100 );
	SkyPass( SKY_A ); MapPass();
	NextFrame();
	CHECK( SkyPass( SKY_A, false ) == 1 && g_ParticleSystems.FindSystem( 6 )->m_bVisible, "the eye in a wall: the room's system as before, no other" );
	MapPass();
}

static void Attached( void )
{
	Reset();
	float *p = ae_params();
	p[P_TARGET_X] = 2200; p[P_TARGET_X + 1] = p[P_TARGET_X + 2] = 0;
	cl_entity_t *pTarget = gEngfuncs.GetEntityByIndex( 2 );
	static model_s model;
	model.type = mod_studio;
	pTarget->model = &model;
	pTarget->curstate.messagenum = gEngfuncs.GetLocalPlayer()->curstate.messagenum = 100;
	pTarget->origin = Vector( 2200, 0, 0 );
	pTarget->attachment[0] = Vector( 2210, 0, 0 );
	ae_message( MSG_ON | MSG_FOLLOW, 5, 0, 0, 0, 0, 0, 0, 2, -1, "aurora/dot.aur" );
	ae_message( MSG_ON | MSG_FOLLOW, 6, 0, 0, 0, 0, 0, 0, 2, 0, "aurora/dot.aur" );
	CHECK( SkyPass( SKY_A ) == 2 && MapPass() == 0, "attached to a model in the sky room: origin and attachment, in the sky only" );
	NextFrame();
	pTarget->origin = Vector( 100, 0, 0 );
	pTarget->attachment[0] = Vector( 110, 0, 0 );
	CHECK( SkyPass( SKY_A ) == 0 && MapPass() == 2, "the model comes into the map: in the map only" );
}

static void OneShot( void )
{
	Reset();
	ae_message( MSG_ON | MSG_ONESHOT, 0, 2100, 0, 0, 0, 0, 0, 0, -1, "aurora/dot.aur" );
	int iSky = 0;
	for ( int i = 0; i < 10; i++ )
	{
		iSky += SkyPass( SKY_A ); MapPass();
		NextFrame();
	}
	CHECK( iSky == 10 && g_ParticleSystems.CountOneShots() == 1, "a Spawn Use copy in the sky room: drawn in the sky" );
	for ( int i = 0; i < 15; i++ )	// the sky goes off: it still ends
	{
		MapPass();
		NextFrame();
	}
	CHECK( g_ParticleSystems.CountOneShots() == 0, "and gone after its second, also with the sky off" );
}

int main( void )
{
	Places();
	TwoViews();
	Drift();
	Inside();
	EyeInWall();
	Attached();
	OneShot();
	printf( s_failures ? "RESULT: FAIL (%d)\n" : "RESULT: PASS\n", s_failures );
	return s_failures ? 1 : 0;
}
