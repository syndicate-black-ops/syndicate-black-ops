// func_particlevolume on the client (src/cl_dll/aurora/particlevolume.cpp and the volume parts of particlesys.cpp, docs/AURORA.md
// "Particles in a brush"), with the particle editor's engine shim (tools/aurora-editor/core/shim.cpp): where the particles
// start in a brush of any shape, Density at every frame rate, a volume on a moving and a turning parent, what is
// updated and drawn for a view, the sky pass, and brushes that have no inside.

#include <stdio.h>
#include <string.h>
#include <math.h>
#include <string>
#include <vector>
#include <chrono>

#include "hud.h"
#include "cl_util.h"
#include "cl_entity.h"
#include "entity_state.h"
#include "triangleapi.h"
#include "particlemgr.h"
#include "particlesys.h"
#include "particlevolume.h"

extern "C" {
void ae_init( int seed );
float *ae_params( void );
void ae_file_add( const char *name, const unsigned char *data, int len );
void ae_sprite_add( const char *name, int numframes );
void ae_message( int flags, int id, float ox, float oy, float oz, float ax, float ay, float az, int target,
	int attachment, const char *script );
void ae_message_volume( int flags, int id, float ox, float oy, float oz, float ax, float ay, float az, int target,
	int attachment, int model, int density, const char *script );
int ae_frame( void );
int ae_dump( int id );
float *ae_dump_ptr( void );
const char *ae_log( void );
void ae_log_clear( void );
}

enum { MSG_ON = 1, MSG_FOLLOW = 8, MSG_VOLUME = 16 };
enum { P_TIME = 0, P_TARGET_VISIBLE = 34, P_TARGET_X = 35, P_TARGET_YAW = 39, P_TARGET_ROLL = 40, P_TARGET_STUDIO = 54 };	// shim.cpp

static int s_failures = 0;
#define CHECK( cond, ... ) do { char szWhat[512]; snprintf( szWhat, sizeof( szWhat ), __VA_ARGS__ ); \
	if ( !( cond ) ) { printf( "FAIL %s (%s:%d)\n", szWhat, __FILE__, __LINE__ ); s_failures++; } \
	else printf( "ok   %s\n", szWhat ); } while ( 0 )

// ------------------------------------------------------------------------------------------ brush models
// Convex brushes as a node tree, the way a BSP compiler ends up with them: each brush is a chain of its planes, and
// outside of one of them the next brush is asked.
struct Brush
{
	std::vector<mplane_t> planes;	// facing out

	void Plane( float x, float y, float z, float dist )
	{
		mplane_t p;
		memset( &p, 0, sizeof( p ) );
		p.normal = Vector( x, y, z );
		p.dist = dist;
		p.type = 3;
		planes.push_back( p );
	}
	static Brush Box( float x0, float y0, float z0, float x1, float y1, float z1 )
	{
		Brush b;
		b.Plane( 1, 0, 0, x1 ); b.Plane( -1, 0, 0, -x0 );
		b.Plane( 0, 1, 0, y1 ); b.Plane( 0, -1, 0, -y0 );
		b.Plane( 0, 0, 1, z1 ); b.Plane( 0, 0, -1, -z0 );
		return b;
	}
};

struct TestModel
{
	model_s model;
	std::vector<dclipnode_t> nodes;
	std::vector<mplane_t> planes;

	TestModel( const std::vector<Brush> &brushes, Vector mins, Vector maxs )
	{
		std::vector<int> start;
		int n = 0;
		for ( size_t b = 0; b < brushes.size(); b++ )
		{
			start.push_back( n );
			n += (int)brushes[b].planes.size();
		}
		for ( size_t b = 0; b < brushes.size(); b++ )
		{
			const int iOut = b + 1 < brushes.size() ? start[b + 1] : CONTENTS_EMPTY;
			for ( size_t i = 0; i < brushes[b].planes.size(); i++ )
			{
				mplane_t p = brushes[b].planes[i];
				const int iIn = i + 1 < brushes[b].planes.size() ? (int)( nodes.size() + 1 ) : CONTENTS_SOLID;
				dclipnode_t node;
				node.planenum = (int)planes.size();
				// a plane along an axis always faces up that axis in a map file
				int axis = -1;
				for ( int j = 0; j < 3; j++ )
					if ( fabs( p.normal[j] ) == 1 )
						axis = j;
				const bool bFlip = axis >= 0 && p.normal[axis] < 0;
				if ( axis >= 0 )
					p.type = (byte)axis;
				if ( bFlip )
				{
					p.normal = -p.normal;
					p.dist = -p.dist;
				}
				node.children[bFlip ? 1 : 0] = (short)iOut;
				node.children[bFlip ? 0 : 1] = (short)iIn;
				planes.push_back( p );
				nodes.push_back( node );
			}
		}
		memset( (void *)&model, 0, sizeof( model ) );
		model.type = mod_brush;
		// the engine loads a brush model's box 1 unit larger on each side
		model.mins = mins - Vector( 1, 1, 1 );
		model.maxs = maxs + Vector( 1, 1, 1 );
		if ( nodes.empty() )
			return;
		model.hulls[0].clipnodes = &nodes[0];
		model.hulls[0].planes = &planes[0];
		model.hulls[0].lastclipnode = (int)nodes.size() - 1;
	}
	TestModel( const TestModel & ) = delete;
};

static std::vector<model_s *> s_Models;		// by model index
static model_s *ModelByIndex( int i )
{
	return i >= 0 && i < (int)s_Models.size() ? s_Models[i] : NULL;
}

// ------------------------------------------------------------------------------------------ the map's PVS: rooms along x
struct room_t { float x0, x1; };
static const room_t ROOM_A = { 0, 500 }, ROOM_B = { 520, 1000 }, ELSEWHERE = { 3000, 4000 }, SKY = { 6000, 6400 };
static const room_t *s_pView = &ROOM_A;

static int BoxInPVS( float *mins, float *maxs )
{
	return maxs[0] >= s_pView->x0 && mins[0] <= s_pView->x1;
}

static float s_flTime = 100;

static void Reset( void )
{
	Aurora_VidInit();
	ae_init( 7 );
	ae_sprite_add( "sprites/test.spr", 1 );
	gEngfuncs.hudGetModelByIndex = ModelByIndex;
	gEngfuncs.pTriAPI->BoxInPVS = BoxInPVS;
	g_ParticleSystems.m_bHasSkyPass = false;
	s_pView = &ROOM_A;
	s_flTime += 10;
	ae_params()[P_TIME] = s_flTime;
	ae_params()[P_TARGET_STUDIO] = 0;
	ae_frame();
}

static void Frame( float dt )
{
	s_flTime += dt;
	ae_params()[P_TIME] = s_flTime;
	ae_frame();
}

// a script whose particles stay where they start
static void Script( const char *name, int particles, float rate, float life, const char *extra = "", const char *mainextra = "" )
{
	char sz[2048];
	snprintf( sz, sizeof( sz ), "\"particles\" \"%d\"\n\"maintype\" \"src\"\n{\n\"name\" \"src\"\n\"spraytype\" \"dust\"\n"
		"\"sprayrate\" \"%g\"\n%s}\n{\n\"name\" \"dust\"\n\"sprite\" \"sprites/test.spr\"\n\"lifetime\" \"%g\"\n\"startsize\" \"2\"\n%s}\n",
		particles, rate, mainextra, life, extra );
	ae_file_add( name, (const unsigned char *)sz, (int)strlen( sz ) );
}

static void Volume( int id, int model, float density, const char *script, int flags = 0, Vector org = Vector( 0, 0, 0 ),
	Vector ang = Vector( 0, 0, 0 ), int target = 0, int attachment = -1 )
{
	ae_message_volume( MSG_ON | MSG_VOLUME | flags, id, org.x, org.y, org.z, ang.x, ang.y, ang.z, target, attachment, model,
		(int)( density * 100 + 0.5f ), script );
}

// the particles that are not the emitter's own, which stays in the middle of the brush
static std::vector<Vector> Spots( int id )
{
	std::vector<Vector> list;
	ParticleSystem *pSys = g_ParticleSystems.FindSystem( id );
	for ( particle *p = pSys ? pSys->m_pActiveParticle : NULL; p; p = p->nextpart )
		if ( !p->m_bBound )
			list.push_back( p->origin );
	return list;
}

static int Alive( int id ) { return (int)Spots( id ).size(); }

static bool InBox( const Vector &p, float x0, float y0, float z0, float x1, float y1, float z1 )
{
	return p.x >= x0 && p.x <= x1 && p.y >= y0 && p.y <= y1 && p.z >= z0 && p.z <= z1;
}

// ------------------------------------------------------------------------------------------ the checks
static void Shapes( void )
{
	// an L: two arms, the corner (128..256, 128..256) is not part of it
	std::vector<Brush> l;
	l.push_back( Brush::Box( 0, 0, 0, 256, 128, 64 ) );
	l.push_back( Brush::Box( 0, 128, 0, 128, 256, 64 ) );
	TestModel ell( l, Vector( 0, 0, 0 ), Vector( 256, 256, 64 ) );

	// a wedge: below the slope from (0, z 128) to (256, z 0)
	std::vector<Brush> w( 1, Brush::Box( 0, 0, 0, 256, 128, 128 ) );
	const float len = sqrtf( 128.0f * 128 + 256.0f * 256 );
	w[0].Plane( 128 / len, 0, 256 / len, 256 * 128 / len );
	TestModel wedge( w, Vector( 0, 0, 0 ), Vector( 256, 128, 128 ) );

	// a cylinder of 16 sides, radius 128 at (200, 200)
	std::vector<Brush> c( 1 );
	c[0].Plane( 0, 0, 1, 64 );
	c[0].Plane( 0, 0, -1, 0 );
	for ( int i = 0; i < 16; i++ )
	{
		const float a = ( i + 0.5f ) * 3.14159265f / 8;
		c[0].Plane( cosf( a ), sinf( a ), 0, 200 * cosf( a ) + 200 * sinf( a ) + 128 );
	}
	TestModel cylinder( c, Vector( 70, 70, 0 ), Vector( 330, 330, 64 ) );

	// two boxes far from each other, one eight times the other
	std::vector<Brush> t;
	t.push_back( Brush::Box( 0, 0, 0, 64, 64, 64 ) );
	t.push_back( Brush::Box( 300, 300, 100, 428, 428, 228 ) );
	TestModel two( t, Vector( 0, 0, 0 ), Vector( 428, 428, 228 ) );

	model_s *models[] = { NULL, &ell.model, &wedge.model, &cylinder.model, &two.model };
	const char *names[] = { "", "L shape", "wedge", "cylinder", "two brushes" };

	for ( int m = 1; m <= 4; m++ )
	{
		AuroraVolume vol;
		const std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();
		const bool bOk = vol.Build( models[m] );
		const double ms = std::chrono::duration<double, std::milli>( std::chrono::steady_clock::now() - begin ).count();
		CHECK( bOk && vol.Cells() <= AURORA_VOLUME_CELLS, "%s: built, %d cells", names[m], vol.Cells() );
		if ( ms > 50 )
			CHECK( false, "%s: built in %.1f ms", names[m], ms );

		const int N = 40000;
		int iOut = 0, iNone = 0, iFirst = 0;
		Vector sum( 0, 0, 0 );
		for ( int i = 0; i < N; i++ )
		{
			Vector p;
			if ( !vol.RandomSpot( p ) )
			{
				iNone++;
				continue;
			}
			bool bIn = false;
			if ( m == 1 )
				bIn = InBox( p, 0, 0, 0, 256, 128, 64 ) || InBox( p, 0, 128, 0, 128, 256, 64 );
			else if ( m == 2 )
				bIn = InBox( p, 0, 0, 0, 256, 128, 128 ) && p.z <= 128 - p.x * 0.5f + 0.01f;
			else if ( m == 3 )
				bIn = p.z >= 0 && p.z <= 64 && ( Vector( p.x, p.y, 0 ) - Vector( 200, 200, 0 ) ).Length() <= 131;
			else
				bIn = InBox( p, 0, 0, 0, 64, 64, 64 ) || InBox( p, 300, 300, 100, 428, 428, 228 );
			iOut += !bIn;
			sum = sum + p;
			if ( ( m == 1 && p.y > 128 ) || ( m == 2 && p.x < 128 ) || ( m == 3 && p.x < 200 ) || ( m == 4 && p.x < 100 ) )
				iFirst++;
		}
		CHECK( iOut == 0 && iNone == 0, "%s: %d spots, none outside of the brush, none missing", names[m], N );
		// every place alike: the share of one part is its share of the space
		const float flShare[] = { 0, 1 / 3.0f, 0.75f, 0.5f, 1 / 9.0f };
		CHECK( fabs( iFirst / (float)N - flShare[m] ) < 0.015f, "%s: %.3f of them in a part that is %.3f of it", names[m],
			iFirst / (float)N, flShare[m] );
	}

	// thin: a sheet of 1 unit along an axis, and a slanted one
	std::vector<Brush> s( 1, Brush::Box( 0, 0, 32, 512, 512, 33 ) );
	TestModel sheet( s, Vector( 0, 0, 32 ), Vector( 512, 512, 33 ) );
	std::vector<Brush> d( 1, Brush::Box( 0, 0, 0, 512, 512, 512 ) );
	const float r = sqrtf( 0.5f );
	d[0].Plane( r, 0, r, 512 * r );
	d[0].Plane( -r, 0, -r, -511 * r );
	TestModel slant( d, Vector( 0, 0, 0 ), Vector( 512, 512, 512 ) );
	model_s *thin[] = { &sheet.model, &slant.model };
	for ( int m = 0; m < 2; m++ )
	{
		AuroraVolume vol;
		const bool bOk = vol.Build( thin[m] );
		int iIn = 0;
		for ( int i = 0; i < 2000; i++ )
		{
			Vector p;
			iIn += bOk && vol.RandomSpot( p ) ? 1 : 0;
		}
		CHECK( bOk && iIn > ( m ? 1400 : 1999 ), "a sheet less than 1 unit thick%s: %d of 2000 particles find a place", m ? ", slanted" : "", iIn );
	}
}

static void NoInside( void )
{
	// brushes without a solid inside (all of it CLIP, say), no nodes, a sprite, a tree that points at itself
	std::vector<Brush> b( 1, Brush::Box( 0, 0, 0, 64, 64, 64 ) );
	TestModel empty( b, Vector( 0, 0, 0 ), Vector( 64, 64, 64 ) ), nonodes( std::vector<Brush>(), Vector( 0, 0, 0 ), Vector( 64, 64, 64 ) ),
		loop( b, Vector( 0, 0, 0 ), Vector( 64, 64, 64 ) ), outside( b, Vector( 0, 0, 0 ), Vector( 64, 64, 64 ) );
	for ( size_t i = 0; i < empty.nodes.size(); i++ )
		for ( int j = 0; j < 2; j++ )
			if ( empty.nodes[i].children[j] == CONTENTS_SOLID )
				empty.nodes[i].children[j] = CONTENTS_EMPTY;
	for ( size_t i = 0; i < loop.nodes.size(); i++ )
		loop.nodes[i].children[0] = loop.nodes[i].children[1] = 0;
	outside.nodes[0].children[0] = outside.nodes[0].children[1] = 30000;
	model_s sprite;
	memset( (void *)&sprite, 0, sizeof( sprite ) );
	sprite.type = mod_sprite;

	s_Models.clear();
	s_Models.push_back( NULL );
	s_Models.push_back( &empty.model );
	s_Models.push_back( &nonodes.model );
	s_Models.push_back( &loop.model );
	s_Models.push_back( &outside.model );
	s_Models.push_back( &sprite );

	const char *what[] = { "", "nothing solid in it", "no nodes", "a tree that points at itself", "a node that is not there", "a sprite",
		"a model that is not there" };
	for ( int m = 1; m <= 6; m++ )
	{
		Reset();
		Script( "aurora/v.aur", 500, 100, 5 );
		ae_log_clear();
		const std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();
		Volume( 5, m, 100, "aurora/v.aur" );
		for ( int i = 0; i < 100; i++ )
			Frame( 0.05f );
		Volume( 5, m, 100, "aurora/v.aur" );	// sent again (fullupdate)
		const double ms = std::chrono::duration<double, std::milli>( std::chrono::steady_clock::now() - begin ).count();
		int iLines = 0;
		for ( const char *p = ae_log(); ( p = strstr( p, "has no inside" ) ) != NULL; p++ )
			iLines++;
		CHECK( Alive( 5 ) == 0 && iLines == 1, "%s: no particles, one console line", what[m] );
		if ( ms > 500 )
			CHECK( false, "%s: 100 frames took %.0f ms", what[m], ms );
	}
}

// a room of 512 x 512 x 128 as model 1
static TestModel &Room( void )
{
	static TestModel *pRoom = NULL;
	if ( !pRoom )
	{
		std::vector<Brush> b( 1, Brush::Box( 0, 0, 0, 512, 512, 128 ) );
		pRoom = new TestModel( b, Vector( 0, 0, 0 ), Vector( 512, 512, 128 ) );
	}
	s_Models.clear();
	s_Models.push_back( NULL );
	s_Models.push_back( &pRoom->model );
	return *pRoom;
}

static void Density( void )
{
	Room();
	const float fps[] = { 10, 60, 100, 300 };
	const float densities[] = { 0.5f, 1, 4, 20 };
	for ( int d = 0; d < 4; d++ )
	{
		for ( int f = 0; f < 4; f++ )
		{
			// 100 a second for 2 s: 200 alive, times Density
			Reset();
			Script( "aurora/v.aur", 210, 100, 2 );
			Volume( 5, 1, densities[d], "aurora/v.aur" );
			for ( int i = 0; i < 6 * fps[f]; i++ )
				Frame( 1 / fps[f] );
			const float want = 200 * densities[d] > 2047 ? 2047 : 200 * densities[d];
			// at 10 frames a second a particle ends up to one frame later
			const float tol = 0.02f * want + 100 * densities[d] / fps[f] + 2;
			CHECK( fabs( Alive( 5 ) - want ) <= tol, "Density %g at %g frames a second: %d particles alive, %g wanted", densities[d],
				fps[f], Alive( 5 ), want );
		}
	}

	// one point keeps its 16 a frame: what the volume does better
	Reset();
	Script( "aurora/v.aur", 2048, 2000, 1 );
	ae_message( MSG_ON, 6, 0, 0, 0, 0, 0, 0, 0, -1, "aurora/v.aur" );
	Volume( 5, 1, 1, "aurora/v.aur" );
	for ( int i = 0; i < 180; i++ )
		Frame( 1 / 60.0f );
	CHECK( fabs( Alive( 5 ) - 2000 ) < 40 && Alive( 6 ) < 1000, "rate 2000 at 60 frames a second: %d in a volume, %d from a point",
		Alive( 5 ), Alive( 6 ) );

	// a new Density keeps the particles that are there
	Reset();
	Script( "aurora/v.aur", 210, 100, 2 );
	Volume( 5, 1, 1, "aurora/v.aur" );
	for ( int i = 0; i < 240; i++ )
		Frame( 1 / 60.0f );
	const std::vector<Vector> before = Spots( 5 );
	Volume( 5, 1, 4, "aurora/v.aur" );
	const std::vector<Vector> after = Spots( 5 );
	bool bSame = before.size() == after.size() && before.size() > 190;
	for ( size_t i = 0; bSame && i < before.size(); i++ )
		bSame = before[i] == after[i];
	CHECK( bSame, "Density 1 to 4: the %d particles alive stay where they are", (int)before.size() );
	for ( int i = 0; i < 240; i++ )
		Frame( 1 / 60.0f );
	CHECK( fabs( Alive( 5 ) - 800 ) < 30, "and there are %d after a few seconds", Alive( 5 ) );
	Volume( 5, 1, 0.01f, "aurora/v.aur" );
	for ( int i = 0; i < 600; i++ )
		Frame( 1 / 60.0f );
	CHECK( Alive( 5 ) <= 3, "Density 0.01: %d", Alive( 5 ) );

	// the clock of the emitter: after hours the steps of a high rate would be lost in it
	Reset();
	Script( "aurora/v.aur", 2048, 1000, 1 );
	Volume( 5, 1, 1, "aurora/v.aur" );
	int iLeast = 100000, iMost = 0;
	float flAge = 0;
	for ( int i = 0; i < 2000; i++ )
	{
		Frame( 0.1f );
		if ( i % 10 || i < 50 )
			continue;
		const int n = Alive( 5 );
		iLeast = n < iLeast ? n : iLeast;
		iMost = n > iMost ? n : iMost;
		for ( const particle *p = g_ParticleSystems.FindSystem( 5 )->m_pActiveParticle; p; p = p->nextpart )
			if ( p->m_bBound && p->age > flAge )
				flAge = p->age;
	}
	CHECK( iLeast > 850 && iMost < 1150 && flAge < 61, "rate 1000 for 200 seconds: always %d to %d alive, the emitter's clock starts over "
		"(%.1f at most)", iLeast, iMost, flAge );
}

static void Parents( void )
{
	Room();
	Reset();
	// the brush is 512 x 512 x 128 next to the parent's origin; the parent moves 300 units a second along y and turns
	Script( "aurora/v.aur", 2048, 200, 2 );
	float *p = ae_params();
	p[P_TARGET_VISIBLE] = 1;
	p[P_TARGET_X] = p[P_TARGET_X + 1] = p[P_TARGET_X + 2] = 0;
	ae_frame();
	Volume( 5, 1, 1, "aurora/v.aur", MSG_FOLLOW, Vector( 0, 0, 0 ), Vector( 0, 0, 0 ), 2 );
	bool bSpeed = true, bInside = true;
	int iChecked = 0;
	for ( int i = 0; i < 200; i++ )
	{
		p[P_TARGET_X + 1] = i * 3.0f;
		const size_t n = Spots( 5 ).size();
		Frame( 0.01f );
		ParticleSystem *pSys = g_ParticleSystems.FindSystem( 5 );
		const particle *part = pSys->m_pActiveParticle;
		if ( i > 2 && Spots( 5 ).size() > n && part && !part->m_bBound )
		{
			iChecked++;
			bSpeed = bSpeed && fabs( part->velocity.y - 300 ) < 1 && fabs( part->velocity.x ) < 1;
			bInside = bInside && InBox( part->origin, 0, i * 3.0f - 0.1f, 0, 512, i * 3.0f + 512.1f, 128 );
		}
	}
	CHECK( iChecked > 150 && bSpeed && bInside, "on a moving parent: %d new particles, all inside the moved brush, with its speed", iChecked );

	// turning 90 degrees a second about its own origin: a spot moves with its distance from there
	Reset();
	Script( "aurora/v.aur", 2048, 200, 2 );
	p[P_TARGET_X + 1] = 0;
	p[P_TARGET_YAW] = 0;
	Volume( 5, 1, 1, "aurora/v.aur", MSG_FOLLOW, Vector( 0, 0, 0 ), Vector( 0, 0, 0 ), 2 );
	bSpeed = bInside = true;
	iChecked = 0;
	for ( int i = 0; i < 300; i++ )
	{
		p[P_TARGET_YAW] = i * 0.9f;
		const size_t n = Spots( 5 ).size();
		Frame( 0.01f );
		const particle *part = g_ParticleSystems.FindSystem( 5 )->m_pActiveParticle;
		if ( i > 2 && Spots( 5 ).size() > n && part && !part->m_bBound )
		{
			iChecked++;
			const float a = i * 0.9f * 3.14159265f / 180;
			const Vector local( part->origin.x * cosf( a ) + part->origin.y * sinf( a ), -part->origin.x * sinf( a ) + part->origin.y * cosf( a ), part->origin.z );
			bInside = bInside && InBox( local, -0.1f, -0.1f, -0.1f, 512.1f, 512.1f, 128.1f );
			const float flWant = sqrtf( local.x * local.x + local.y * local.y ) * 3.14159265f / 2;
			bSpeed = bSpeed && fabs( Vector( part->velocity.x, part->velocity.y, 0 ).Length() - flWant ) < 0.02f * flWant + 2;
		}
	}
	CHECK( iChecked > 150 && bSpeed && bInside, "on a turning parent: %d new particles, all inside the turned brush, each with the speed "
		"the brush has there", iChecked );

	// a parent that lies on its side turns the script's spray as a whole
	Reset();
	Script( "aurora/v.aur", 200, 100, 2, "", "\"sprayforce\" \"100\"\n\"spraypitch\" \"-90\"\n" );	// up
	p[P_TARGET_YAW] = 0;
	p[P_TARGET_ROLL] = 90;
	Volume( 5, 1, 1, "aurora/v.aur", MSG_FOLLOW, Vector( 0, 0, 0 ), Vector( 0, 0, 0 ), 2 );
	for ( int i = 0; i < 20; i++ )
		Frame( 0.01f );
	const particle *part = g_ParticleSystems.FindSystem( 5 )->m_pActiveParticle;
	CHECK( part && !part->m_bBound && fabs( part->velocity.y + 100 ) < 1 && fabs( part->velocity.z ) < 2,
		"a parent rolled by 90 degrees: the script's up points to its side" );
	p[P_TARGET_ROLL] = 0;

	// a parent that isn't in this frame: nothing; then a jump throws nothing
	Reset();
	Script( "aurora/v.aur", 2048, 200, 2 );
	Volume( 5, 1, 1, "aurora/v.aur", MSG_FOLLOW, Vector( 0, 0, 0 ), Vector( 0, 0, 0 ), 2 );
	p[P_TARGET_VISIBLE] = 0;
	for ( int i = 0; i < 20; i++ )
		Frame( 0.01f );
	CHECK( Alive( 5 ) == 0, "its parent is not in this frame: nothing" );
	p[P_TARGET_VISIBLE] = 1;
	Frame( 0.01f );
	p[P_TARGET_X] = 400;	// sent back to its start, say
	bool bStill = true;
	for ( int i = 0; i < 20; i++ )
		Frame( 0.01f );
	for ( particle *q = g_ParticleSystems.FindSystem( 5 )->m_pActiveParticle; q; q = q->nextpart )
		bStill = bStill && ( q->m_bBound || q->velocity.Length() < 0.01f );
	CHECK( Alive( 5 ) > 20 && bStill, "a parent that jumps: the particles don't fly off" );
	p[P_TARGET_X] = 0;

	// placed by the server every tenth of a second (axis locks): the steps are no speed either
	Reset();
	Script( "aurora/v.aur", 2048, 200, 2 );
	for ( int i = 0; i < 100; i++ )
	{
		if ( i % 10 == 0 )
			Volume( 5, 1, 1, "aurora/v.aur", 0, Vector( i * 2.0f, 0, 0 ) );
		Frame( 0.01f );
	}
	bStill = true;
	for ( particle *q = g_ParticleSystems.FindSystem( 5 )->m_pActiveParticle; q; q = q->nextpart )
		bStill = bStill && ( q->m_bBound || q->velocity.Length() < 0.01f );
	CHECK( Alive( 5 ) > 150 && bStill, "a volume the server places anew: the particles don't fly off" );
}

static void Views( void )
{
	// one brush through two rooms (x 0 .. 1000), its middle in the second one
	std::vector<Brush> b( 1, Brush::Box( 20, 0, 0, 990, 64, 64 ) );
	TestModel hall( b, Vector( 20, 0, 0 ), Vector( 990, 64, 64 ) );
	std::vector<Brush> k( 1, Brush::Box( 6010, 0, 0, 6390, 64, 64 ) );
	TestModel sky( k, Vector( 6010, 0, 0 ), Vector( 6390, 64, 64 ) );
	s_Models.clear();
	s_Models.push_back( NULL );
	s_Models.push_back( &hall.model );
	s_Models.push_back( &sky.model );

	const room_t *views[] = { &ROOM_A, &ROOM_B };
	for ( int v = 0; v < 2; v++ )
	{
		Reset();
		Script( "aurora/v.aur", 300, 100, 2 );
		s_pView = views[v];
		Volume( 5, 1, 1, "aurora/v.aur" );
		int iQuads = 0;
		for ( int i = 0; i < 200; i++ )
			Frame( 0.01f );
		ae_params()[1] = -100;	// the camera, looking along x
		iQuads = ae_frame();
		CHECK( g_ParticleSystems.FindSystem( 5 )->m_bVisible && Alive( 5 ) > 180 && iQuads > 180,
			"a volume through two rooms, seen from the %s one: %d particles, %d drawn", v ? "second" : "first", Alive( 5 ), iQuads );
	}

	// out of sight: nothing is updated or drawn, no random number is drawn
	Reset();
	Script( "aurora/v.aur", 300, 100, 2 );
	s_pView = &ELSEWHERE;
	Volume( 5, 1, 1, "aurora/v.aur" );
	int iQuads = 0;
	for ( int i = 0; i < 200; i++ )
	{
		Frame( 0.01f );
		iQuads += ae_frame();
	}
	CHECK( iQuads == 0 && Alive( 5 ) == 0 && !g_ParticleSystems.FindSystem( 5 )->m_pActiveParticle,
		"in no room the view sees: no particles, nothing drawn" );

	// a sky room: in the sky pass only
	Reset();
	Script( "aurora/v.aur", 300, 100, 2 );
	Volume( 5, 1, 1, "aurora/v.aur" );
	Volume( 6, 2, 1, "aurora/v.aur" );
	bool bSky = true, bMap = true;
	for ( int i = 0; i < 100; i++ )
	{
		s_flTime += 0.02f;
		ae_params()[P_TIME] = s_flTime;
		s_pView = &SKY;
		const float eye[3] = { 6015, 0, 0 };
		Aurora_DrawSkyFrame( eye, true );
		bSky = bSky && g_ParticleSystems.FindSystem( 6 )->m_bVisible && !g_ParticleSystems.FindSystem( 5 )->m_bVisible;
		s_pView = &ROOM_A;
		Aurora_DrawFrame();
		bMap = bMap && g_ParticleSystems.FindSystem( 5 )->m_bVisible && !g_ParticleSystems.FindSystem( 6 )->m_bVisible;
	}
	CHECK( bSky, "sky pass: the sky room's volume only" );
	CHECK( bMap, "the map's view: the map's volume only" );
	CHECK( Alive( 5 ) > 150 && Alive( 6 ) > 150, "both run (%d and %d particles)", Alive( 5 ), Alive( 6 ) );
}

static void Messages( void )
{
	Room();
	Reset();
	Script( "aurora/v.aur", 300, 100, 2 );
	Script( "aurora/w.aur", 300, 100, 2 );
	Volume( 5, 1, 1, "aurora/v.aur" );
	for ( int i = 0; i < 100; i++ )
		Frame( 0.01f );
	const int n = Alive( 5 );
	Volume( 5, 1, 1, "aurora/v.aur" );
	CHECK( n > 90 && Alive( 5 ) == n, "the same state again: its particles stay" );
	ae_message_volume( MSG_VOLUME, 5, 0, 0, 0, 0, 0, 0, 0, -1, 1, 100, "aurora/v.aur" );
	Frame( 0.01f );
	Frame( 0.01f );
	const int nOff = Alive( 5 );
	for ( int i = 0; i < 150; i++ )
		Frame( 0.01f );
	const int nLater = Alive( 5 );
	CHECK( nOff >= n && nLater > 30 && nLater < 70, "off: no new ones, the ones alive finish (%d, 1.5 seconds later %d)", nOff, nLater );
	for ( int i = 0; i < 70; i++ )
		Frame( 0.01f );
	CHECK( Alive( 5 ) == 0, "and all are gone after their lifetime" );
	Volume( 5, 1, 1, "aurora/w.aur" );
	CHECK( !strcmp( g_ParticleSystems.FindSystem( 5 )->m_szFile, "aurora/w.aur" ), "another script: the system is made anew" );
	ae_message( MSG_ON, 5, 10, 20, 30, 0, 0, 0, 0, -1, "aurora/w.aur" );
	for ( int i = 0; i < 20; i++ )
		Frame( 0.01f );
	bool bPoint = Alive( 5 ) > 10;
	const std::vector<Vector> spots = Spots( 5 );
	for ( size_t i = 0; i < spots.size(); i++ )
		bPoint = bPoint && ( spots[i] - Vector( 10, 20, 30 ) ).Length() < 0.01f;
	CHECK( bPoint, "the same id as an env_particle: one point again" );

	// a followed model's "attachment" in the script is for env_particle only
	Reset();
	std::string text = "\"attachment\" \"2\"\n";
	text += "\"particles\" \"10\"\n\"maintype\" \"src\"\n{\n\"name\" \"src\"\n\"spraytype\" \"src\"\n}\n";
	ae_file_add( "aurora/a.aur", (const unsigned char *)text.c_str(), (int)text.size() );
	ae_params()[P_TARGET_STUDIO] = 1;
	Volume( 5, 1, 1, "aurora/a.aur", MSG_FOLLOW, Vector( 0, 0, 0 ), Vector( 0, 0, 0 ), 2 );
	Frame( 0.01f );
	Vector org, ang;
	CHECK( g_ParticleSystems.FindSystem( 5 )->GetEmitter( org, ang ) && ( org - Vector( 256, 256, 64 ) ).Length() < 0.1f,
		"on a parent: its emitter is the middle of the brush, a script's \"attachment\" does nothing" );
	CHECK( g_iAuroraAllocatedParticles > 0, "particles are counted" );
	Aurora_VidInit();
	CHECK( g_iAuroraAllocatedParticles == 0 && g_iAuroraActiveParticles == 0, "a new map: none allocated, none alive" );
}

int main( void )
{
	setvbuf( stdout, NULL, _IOLBF, 0 );
	ae_init( 7 );
	Shapes();
	NoInside();
	Density();
	Parents();
	Views();
	Messages();
	printf( "RESULT: %s\n", s_failures ? "FAIL" : "PASS" );
	return s_failures ? 1 : 0;
}
