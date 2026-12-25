// Offline test of an env_static prop's box, which fademaxdist and the sky pass measure (src/cl_dll/static_props.cpp
// StaticProps_UpdateBox): the box of the animation the prop plays, turned and scaled as the prop stands; and of fademaxdist
// itself (StaticProps_InDistance), for a prop of the map from the player's eye, for one in the 3D sky from the sky camera's
// eye. The real code is cut out of the client's source by run_test.sh; the models are studio headers made here.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

typedef float vec_t;
typedef int qboolean;
#include "util_vector.h"	// the client's vec3_t: a class, a parameter of that type is a copy
typedef int BOOL;
typedef unsigned char byte;
#define TRUE	1
#define FALSE	0
#include "const.h"
#include "com_model.h"
#include "cl_entity.h"
#include "studio.h"
#include "static_props_shared.h"

#define PITCH	0
#define VectorCopy( a, b ) { ( b )[ 0 ] = ( a )[ 0 ]; ( b )[ 1 ] = ( a )[ 1 ]; ( b )[ 2 ] = ( a )[ 2 ]; }

// ------------------------------------------------------------------------------------------- the engine and the math code

static std::vector<byte> s_File;	// the model file, exactly its size: AddressSanitizer sees a read past it
static model_t s_Model;
static model_t *Stub_ForName( const char *, int ) { return &s_Model; }
static void *Stub_Extradata( model_t * ) { return s_File.data(); }
static struct
{
	model_t *( *Mod_ForName )( const char *name, int crash_if_missing );
	void *( *Mod_Extradata )( model_t *mod );
} IEngineStudio = { Stub_ForName, Stub_Extradata };
// the PVS: the leaves of one room, as the engine's BoxInPVS answers for a box that reaches into it
static const float s_flRoom[ 2 ][ 3 ] = { { -512, -512, -2048 }, { 512, 512, -1024 } };
static int Stub_BoxInPVS( float *mins, float *maxs )
{
	for ( int k = 0; k < 3; k++ )
	{
		if ( mins[ k ] > s_flRoom[ 1 ][ k ] || maxs[ k ] < s_flRoom[ 0 ][ k ] )
			return 0;
	}
	return 1;
}
static struct { int ( *BoxInPVS )( float *mins, float *maxs ); } s_TriAPI = { Stub_BoxInPVS };
static struct
{
	void ( *Con_DPrintf )( const char *fmt, ... );
	decltype( s_TriAPI ) *pTriAPI;
} gEngfuncs = { NULL, &s_TriAPI };

// the studio renderer's (studio_util.cpp)
static void AngleMatrix( const float *angles, float ( *m )[ 4 ] )
{
	const float a[ 3 ] = { angles[ 0 ] * (float)M_PI / 180.0f, angles[ 1 ] * (float)M_PI / 180.0f, angles[ 2 ] * (float)M_PI / 180.0f };
	const float sp = sinf( a[ 0 ] ), cp = cosf( a[ 0 ] ), sy = sinf( a[ 1 ] ), cy = cosf( a[ 1 ] ), sr = sinf( a[ 2 ] ), cr = cosf( a[ 2 ] );
	m[ 0 ][ 0 ] = cp * cy;	m[ 0 ][ 1 ] = sr * sp * cy - cr * sy;	m[ 0 ][ 2 ] = cr * sp * cy + sr * sy;	m[ 0 ][ 3 ] = 0;
	m[ 1 ][ 0 ] = cp * sy;	m[ 1 ][ 1 ] = sr * sp * sy + cr * cy;	m[ 1 ][ 2 ] = cr * sp * sy - sr * cy;	m[ 1 ][ 3 ] = 0;
	m[ 2 ][ 0 ] = -sp;		m[ 2 ][ 1 ] = sr * cp;					m[ 2 ][ 2 ] = cr * cp;					m[ 2 ][ 3 ] = 0;
}

static void VectorTransform( const float *in, float m[ 3 ][ 4 ], float *out )
{
	for ( int i = 0; i < 3; i++ )
		out[ i ] = in[ 0 ] * m[ i ][ 0 ] + in[ 1 ] * m[ i ][ 1 ] + in[ 2 ] * m[ i ][ 2 ] + m[ i ][ 3 ];
}

static void VectorMA( const float *a, float scale, const float *b, float *out )
{
	for ( int i = 0; i < 3; i++ )
		out[ i ] = a[ i ] + scale * b[ i ];
}

static void StaticPropsDraw_Reset( void ) {}

static struct
{
	int		m_iSkyScale;
	vec3_t	m_vecSkyPos;
	int		m_iRenderFOV, m_iOwnFOV;
	int		OwnFOV( void ) const { return m_iOwnFOV; }
} gHUD;

#include "static_props_box.inc"
#include "static_props_distance.inc"

// ------------------------------------------------------------------------------------------------------------ the checks

struct box_t { vec3_t mins, maxs; };

// a model file with these animations; header: its header's box, if it has one
static void MakeModel( const std::vector<box_t> &seqs, const box_t *header = NULL )
{
	s_File.assign( sizeof( studiohdr_t ) + seqs.size() * sizeof( mstudioseqdesc_t ), 0 );
	s_File.shrink_to_fit();
	studiohdr_t hdr = {};
	hdr.length = (int)s_File.size();
	hdr.numseq = (int)seqs.size();
	hdr.seqindex = sizeof( studiohdr_t );
	if ( header )
	{
		VectorCopy( header->mins, hdr.bbmin );
		VectorCopy( header->maxs, hdr.bbmax );
	}
	memcpy( s_File.data(), &hdr, sizeof( hdr ) );
	for ( size_t i = 0; i < seqs.size(); i++ )
	{
		mstudioseqdesc_t seq = {};
		VectorCopy( seqs[ i ].mins, seq.bbmin );
		VectorCopy( seqs[ i ].maxs, seq.bbmax );
		memcpy( s_File.data() + sizeof( hdr ) + i * sizeof( seq ), &seq, sizeof( seq ) );
	}
	s_Model.type = mod_studio;
	StaticProps_Clear();
	strcpy( s_Models[ 0 ].name, "models/test.mdl" );
}

static int s_iChecks = 0, s_iFailed = 0;

static void CheckBox( const char *what, int sequence, float yaw, float scale, const box_t &want )
{
	client_static_prop_t p = {};
	p.ent.curstate.sequence = sequence;
	p.ent.curstate.scale = scale;
	p.ent.angles[ 1 ] = yaw;
	const vec3_t origin = { 1000, -500, 64 };
	VectorCopy( origin, p.ent.origin );
	p.ent.model = StaticProps_Model( 0 );
	StaticProps_UpdateBox( &p );

	s_iChecks++;
	for ( int k = 0; k < 3; k++ )
	{
		if ( fabsf( p.boxmin[ k ] - origin[ k ] - want.mins[ k ] ) < 0.05f && fabsf( p.boxmax[ k ] - origin[ k ] - want.maxs[ k ] ) < 0.05f )
			continue;
		s_iFailed++;
		printf( "FAIL %s: %g %g %g to %g %g %g around the origin, must be %g %g %g to %g %g %g\n", what,
			p.boxmin[ 0 ] - origin[ 0 ], p.boxmin[ 1 ] - origin[ 1 ], p.boxmin[ 2 ] - origin[ 2 ],
			p.boxmax[ 0 ] - origin[ 0 ], p.boxmax[ 1 ] - origin[ 1 ], p.boxmax[ 2 ] - origin[ 2 ],
			want.mins[ 0 ], want.mins[ 1 ], want.mins[ 2 ], want.maxs[ 0 ], want.maxs[ 1 ], want.maxs[ 2 ] );
		return;
	}
}

// the box that is tested against the PVS: a cube around the origin that holds the header's box turned any way, and for a prop
// in the 3D sky the one above
static void CheckPVSBox( const char *what, bool sky, float yaw, float scale, const box_t &want )
{
	client_static_prop_t p = {};
	p.sky = sky;
	p.ent.curstate.scale = scale;
	p.ent.angles[ 1 ] = yaw;
	const vec3_t origin = { 1000, -500, 64 };
	VectorCopy( origin, p.ent.origin );
	p.ent.model = StaticProps_Model( 0 );
	StaticProps_UpdateBox( &p );

	s_iChecks++;
	for ( int k = 0; k < 3; k++ )
	{
		if ( fabsf( p.absmin[ k ] - origin[ k ] - want.mins[ k ] ) < 0.05f && fabsf( p.absmax[ k ] - origin[ k ] - want.maxs[ k ] ) < 0.05f )
			continue;
		s_iFailed++;
		printf( "FAIL PVS box, %s: axis %d from %g to %g around the origin, must be %g to %g\n", what, k,
			p.absmin[ k ] - origin[ k ], p.absmax[ k ] - origin[ k ], want.mins[ k ], want.maxs[ k ] );
		return;
	}
}

// is a prop with a fademaxdist of 1000 drawn from this eye? (the player's: a prop in the 3D sky is seen from the sky camera's)
static void CheckDistance( const char *what, bool sky, const vec3_t &propOrigin, const vec3_t &eye, bool want )
{
	client_static_prop_t p = {};
	p.sky = sky;
	p.fadeMaxDist = 1000;
	p.ent.curstate.scale = 1;
	VectorCopy( propOrigin, p.ent.origin );
	p.ent.model = StaticProps_Model( 0 );
	StaticProps_UpdateBox( &p );

	static_view_t v = {};
	VectorCopy( eye, v.origin );
	s_iChecks++;
	if ( StaticProps_InDistance( &v, &p ) == want )
		return;
	s_iFailed++;
	printf( "FAIL draw distance 1000, %s: %s, must be %s\n", what, want ? "gone" : "drawn", want ? "drawn" : "gone" );
}

static void CheckInPVS( const char *what, bool sky, const vec3_t &origin, bool want )
{
	client_static_prop_t p = {};
	p.sky = sky;
	p.ent.curstate.scale = 1;
	VectorCopy( origin, p.ent.origin );
	p.ent.model = StaticProps_Model( 0 );
	StaticProps_UpdateBox( &p );

	s_iChecks++;
	if ( StaticProps_PropInPVS( &p.ent, sky, p.absmin, p.absmax ) == want )
		return;
	s_iFailed++;
	printf( "FAIL PVS, %s: %s, must be %s\n", what, want ? "not in it" : "in it", want ? "in it" : "not in it" );
}

int main( void )
{
	setvbuf( stdout, NULL, _IONBF, 0 );	// what failed stays readable when a sanitizer ends the test

	// a person: he stands in a small box, one of his animations throws him far across the room
	const box_t stand = { { -10, -20, 0 }, { 12, 20, 70 } }, thrown = { { -440, -76, -835 }, { 440, 76, 900 } };
	const box_t inverted = { { 99999, 99999, 99999 }, { -99999, -99999, -99999 } };
	const box_t header = { { -30, -31, -32 }, { 33, 34, 35 } }, guess = { { -64, -64, -64 }, { 64, 64, 64 } };

	MakeModel( { stand, thrown } );
	CheckBox( "the animation it plays", 0, 0, 1, stand );
	CheckBox( "no scale is 1", 0, 0, 0, stand );
	CheckBox( "the other animation", 1, 0, 1, thrown );
	CheckBox( "turned by 90 degrees, twice the size", 0, 90, 2, { { -40, -20, 0 }, { 40, 24, 140 } } );
	CheckBox( "an animation the model does not have: the renderer plays the first one", 7, 0, 1, stand );
	CheckBox( "a negative animation number: the first one", -1, 0, 1, stand );

	MakeModel( { inverted, stand, thrown } );
	CheckBox( "an animation without a box: around all that have one", 0, 0, 1, thrown );
	CheckBox( "its neighbor", 1, 0, 1, stand );

	MakeModel( { stand, thrown }, &header );
	CheckBox( "the animation's box, not the header's", 0, 0, 1, stand );

	MakeModel( {}, &header );
	CheckBox( "no animations: the header's box", 0, 0, 1, header );
	MakeModel( {} );
	CheckBox( "no animations, no box in the header: 64 units around", 0, 0, 1, guess );

	// a cut off file: the animations' table is not there
	MakeModel( { stand, thrown } );
	s_File.resize( sizeof( studiohdr_t ) );
	s_File.shrink_to_fit();
	( (studiohdr_t *)s_File.data() )->length = (int)s_File.size();
	CheckBox( "a cut off file: 64 units around", 0, 0, 1, guess );

	// the header's box reaches 58.91 units from the origin; that the animation's goes 70 up does not matter
	MakeModel( { stand, thrown }, &header );
	CheckPVSBox( "a prop of the map", false, 0, 1, { { -58.91f, -58.91f, -58.91f }, { 58.91f, 58.91f, 58.91f } } );
	CheckPVSBox( "turned, twice the size", false, 90, 2, { { -117.81f, -117.81f, -117.81f }, { 117.81f, 117.81f, 117.81f } } );
	CheckPVSBox( "in the 3D sky: its own box", true, 0, 1, stand );
	MakeModel( { stand } );
	CheckPVSBox( "no box in the header: 64 units around, turned any way", false, 0, 1, { { -110.85f, -110.85f, -110.85f }, { 110.85f, 110.85f, 110.85f } } );

	// draw distance: the box ends 12 units from the origin on that side, its height holds the eye
	MakeModel( { stand, thrown } );
	const vec3_t at = { 3000, 400, 100 };
	gHUD.m_iOwnFOV = 90;
	CheckDistance( "a prop of the map, 999 units from its box", false, at, { 3000 + 12 + 999, 400, 130 }, true );
	CheckDistance( "a prop of the map, 1001 units from its box", false, at, { 3000 + 12 + 1001, 400, 130 }, false );
	CheckDistance( "a prop of the map, 999 units above its box", false, at, { 3000, 400, 100 + 70 + 999 }, true );
	CheckDistance( "a prop of the map, 1001 units above its box", false, at, { 3000, 400, 100 + 70 + 1001 }, false );
	gHUD.m_iRenderFOV = 45;	// zoomed in: 2.41 times as far
	CheckDistance( "zoomed in, 2414 units", false, at, { 3000 + 12 + 2414, 400, 130 }, true );
	CheckDistance( "zoomed in, 2415 units", false, at, { 3000 + 12 + 2415, 400, 130 }, false );
	gHUD.m_iRenderFOV = 0;

	// in the 3D sky: from the sky camera, which stands still without a scale and moves with the player with one
	const vec3_t sky = { -5000, 6000, -2000 };
	VectorCopy( sky, gHUD.m_vecSkyPos );
	const vec3_t player = { 1600, -800, 320 };
	const auto from = [ & ]( float dist, float x, float y, float z ) { return Vector( sky.x + x - 12 - dist, sky.y + y, sky.z + z - 30 ); };
	CheckDistance( "in the 3D sky, no scale, 999 units", true, from( 999, 0, 0, 0 ), player, true );
	CheckDistance( "in the 3D sky, no scale, 1001 units", true, from( 1001, 0, 0, 0 ), player, false );
	gHUD.m_iSkyScale = 16;	// the camera is 100 -50 20 further
	CheckDistance( "in the 3D sky, scale 16, 999 units", true, from( 999, 100, -50, 20 ), player, true );
	CheckDistance( "in the 3D sky, scale 16, 1001 units", true, from( 1001, 100, -50, 20 ), player, false );

	// in the PVS of the sky camera's eye: by the box or by the origin
	CheckInPVS( "a sky prop in the sky room", true, { 0, 0, -1500 }, true );
	CheckInPVS( "a sky prop in the wall, 11 units outside the room, its box reaches in", true, { -523, 0, -1500 }, true );
	CheckInPVS( "a sky prop of another sky room", true, { 2000, 0, -1500 }, false );
	const box_t high = { { -100, -100, 4000 }, { 100, 100, 4400 } };
	MakeModel( { high } );
	CheckInPVS( "a sky prop whose animation flies high over the sky room", true, { 0, 0, -1500 }, true );
	CheckInPVS( "the same of another sky room", true, { 2000, 0, -1500 }, false );

	if ( s_iFailed )
	{
		printf( "env_static box test: %d of %d checks FAILED\n", s_iFailed, s_iChecks );
		return 1;
	}
	printf( "env_static box test: all %d checks passed\n", s_iChecks );
	return 0;
}
