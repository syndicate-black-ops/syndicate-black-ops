// Offline test of StaticProps_CreateEntities (src/cl_dll/static_props.cpp), once a frame: the props the client draws from
// its buffers go to the engine as one entity, the others (a render mode other than Normal) one by one. The engine's list of
// visible entities has 512 places (cl_visedicts, HL25 and older engines) and drops what comes after them, so the one entity
// that stands for all the buffered props has to be the first. The real function is cut out of the client's source by
// run_test.sh; the drawing code (static_props_draw.cpp) and the engine are stubs.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

#include <math.h>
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
#include "entity_types.h"
#include "static_props_shared.h"

#define VectorCopy( a, b ) { ( b )[ 0 ] = ( a )[ 0 ]; ( b )[ 1 ] = ( a )[ 1 ]; ( b )[ 2 ] = ( a )[ 2 ]; }
#define VectorCompare( a, b ) ( ( a )[ 0 ] == ( b )[ 0 ] && ( a )[ 1 ] == ( b )[ 1 ] && ( a )[ 2 ] == ( b )[ 2 ] )
#define SKY_OFF	0
#define SKY_ON	1

#define MAX_VISEDICTS	512

static struct { int m_iSkyMode; vec3_t m_vecSkyPos; } gHUD;

// the engine's list of a frame, and how many entities it was offered
static std::vector<const cl_entity_t *> s_Visible;
static int s_iOffered;
static int Stub_CreateVisibleEntity( int, cl_entity_t *ent )
{
	s_iOffered++;
	if ( s_Visible.size() >= MAX_VISEDICTS )
		return 0;
	s_Visible.push_back( ent );
	return 1;
}
static struct { int ( *CL_CreateVisibleEntity )( int type, cl_entity_t *ent ); } gEngfuncs = { Stub_CreateVisibleEntity };

#include "static_props_structs.inc"

// ------------------------------------------------------------------------------------------- the client's drawing code

static std::vector<int> s_Buffered;		// the props of this frame's buffers
static cl_entity_t s_ListEntity;		// stands for them
static bool s_bNoBuffers;				// the software renderer: every prop is the engine's

void StaticPropsDraw_Begin( void ) { s_Buffered.clear(); }
bool StaticPropsDraw_Add( int id, cl_entity_t *ent, bool, const float *, const float * )
{
	if ( s_bNoBuffers || ent->curstate.rendermode != kRenderNormal )
		return false;
	s_Buffered.push_back( id );
	return true;
}
void StaticPropsDraw_End( void )
{
	if ( !s_Buffered.empty() )
		gEngfuncs.CL_CreateVisibleEntity( ET_NORMAL, &s_ListEntity );
}

// which props the views of the frame before showed
static bool s_bShown[ STATICPROP_MAX_PROPS ], s_bShownSecond[ STATICPROP_MAX_PROPS ];
static void StaticProps_UpdateZones( static_view_t * ) {}
static bool StaticProps_Reaches( const static_view_t *v, const client_static_prop_t *p )
{
	return ( v == &s_Views[0] ? s_bShown : s_bShownSecond )[ p - s_Props ];
}
static bool StaticProps_WasInPVS( const client_static_prop_t *, bool ) { return true; }
static bool StaticProps_InFeed( const client_static_prop_t * ) { return false; }	// no camera screens (point_camera)

#include "static_props_list.inc"

// ------------------------------------------------------------------------------------------------------------ the checks

static int s_iFailed;
#define CHECK( what, ok ) do { const bool b = ( ok ); printf( "%s  %s\n", b ? "ok  " : "FAIL", what ); s_iFailed += !b; } while ( 0 )

static model_t s_Model;

// props 0 to n - 1, of which every "nth" has a render mode of its own (0: none); all shown by the main view
static void Props( int n, int nth )
{
	memset( s_Props, 0, sizeof( s_Props ) );
	memset( s_bShownSecond, 0, sizeof( s_bShownSecond ) );
	for ( int i = 0; i < n; i++ )
	{
		s_Props[i].used = s_Props[i].visible = TRUE;
		s_Props[i].ent.model = &s_Model;
		s_Props[i].ent.curstate.rendermode = nth && i % nth == 0 ? kRenderTransAdd : kRenderNormal;
		s_bShown[i] = true;
	}
	s_iHighest = n;
}

static void Frame( void )
{
	s_Visible.clear();
	s_iOffered = 0;
	StaticProps_CreateEntities();
}

static int Listed( const cl_entity_t *ent )
{
	int n = 0;
	for ( const cl_entity_t *e : s_Visible )
		n += e == ent;
	return n;
}

int main( void )
{
	Props( 1000, 0 );
	Frame();
	CHECK( "1000 props of the buffers take one place", s_Visible.size() == 1 && Listed( &s_ListEntity ) == 1 && s_Buffered.size() == 1000 );

	Props( 1000, 10 );
	Frame();
	CHECK( "100 props of the engine take one place each, 900 of the buffers one together",
		s_Visible.size() == 101 && Listed( &s_ListEntity ) == 1 && Listed( &s_Props[0].ent ) == 1 && Listed( &s_Props[990].ent ) == 1 );
	CHECK( "the entity of the buffers comes first", s_Visible[0] == &s_ListEntity );

	Props( 1000, 1 );
	for ( int i = 990; i < 1000; i++ )
		s_Props[i].ent.curstate.rendermode = kRenderNormal;
	Frame();
	CHECK( "990 props of the engine, more than its list holds: those of the buffers are in it all the same",
		s_iOffered == 991 && s_Visible.size() == MAX_VISEDICTS && Listed( &s_ListEntity ) == 1 && s_Buffered.size() == 10 );
	CHECK( "and the engine's props up to the 512th place", Listed( &s_Props[510].ent ) == 1 && Listed( &s_Props[511].ent ) == 0 );

	Props( 20, 2 );
	s_bShown[4] = false;
	s_Props[6].visible = FALSE;
	s_Props[8].used = FALSE;
	Frame();
	CHECK( "not handed over: a prop of the engine no view showed, one triggered off, one that is gone",
		s_Visible.size() == 8 && !Listed( &s_Props[4].ent ) && !Listed( &s_Props[6].ent ) && !Listed( &s_Props[8].ent ) );

	// a prop of the engine that becomes one of the buffers, and one that is triggered off after a frame that had it
	s_Props[2].ent.curstate.rendermode = kRenderNormal;
	s_Props[10].visible = FALSE;
	Frame();
	CHECK( "changed since the frame before", s_Visible.size() == 6 && !Listed( &s_Props[2].ent ) && !Listed( &s_Props[10].ent ) );

	// a second view (a spectator's inset) shows prop 4
	s_iSecondFrame = s_iFrame;
	s_bShownSecond[4] = true;
	Frame();
	CHECK( "a prop only the second view shows is handed over", Listed( &s_Props[4].ent ) == 1 );
	Frame();
	CHECK( "not without the second view", Listed( &s_Props[4].ent ) == 0 );

	Props( 10, 0 );
	for ( int i = 0; i < 5; i++ )
		s_Props[i].sky = TRUE;
	gHUD.m_iSkyMode = SKY_OFF;
	Frame();
	CHECK( "no sky pass: no props of the 3D sky", s_Buffered.size() == 5 && s_Buffered[0] == 5 );
	gHUD.m_iSkyMode = SKY_ON;
	Frame();
	CHECK( "with a sky pass: all of them", s_Buffered.size() == 10 );

	s_bNoBuffers = true;
	Frame();
	CHECK( "no buffers (software renderer): every prop by itself", s_Visible.size() == 10 && !Listed( &s_ListEntity ) );

	if ( s_iFailed )
		printf( "%d FAILED\n", s_iFailed );
	else
		printf( "all passed\n" );
	return s_iFailed != 0;
}
