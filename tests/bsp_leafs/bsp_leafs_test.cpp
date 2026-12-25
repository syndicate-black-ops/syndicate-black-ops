// The BSP leaf search of the server (src/dlls/bsp_leafs.cpp) alone, without the engine (tests/bsp_leafs/run_test.sh).
// Exit 1 on a failed check (a sanitizer error aborts).

#include "bsp_leafs.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <set>
#include <vector>

static int s_iFailures = 0;
static int s_iChecks = 0;

#define CHECK( cond ) do { s_iChecks++; if ( !( cond ) ) { s_iFailures++; \
	fprintf( stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond ); } } while ( 0 )

typedef std::vector<unsigned char> Bytes;

// deterministic random numbers
static unsigned s_uSeed = 12345;
static unsigned Rand( void )
{
	s_uSeed = s_uSeed * 1103515245u + 12345u;
	return ( s_uSeed >> 8 ) & 0xFFFFFF;
}
static float RandFloat( float lo, float hi ) { return lo + ( hi - lo ) * ( Rand() / 16777215.0f ); }

// planes and boxes at multiples of 8: many boxes end exactly at a plane, as in a real map
static bool s_bWhole = false;
static float RandCoord( float lo, float hi )
{
	const float f = RandFloat( lo, hi );
	return s_bWhole ? 8 * floorf( f / 8 ) : f;
}

//---------------------------------------------------------
// The map file, read and written here on its own
//---------------------------------------------------------

struct Plane { float normal[3], dist; int type; };
struct Node { int plane; short children[2]; };
struct Map
{
	std::vector<Plane> planes;
	std::vector<Node> nodes;
	std::vector<int> leafs;		// contents
	int visleafs;
};

static const int LUMPS = 15, HEADER = 4 + LUMPS * 8;
enum { PLANES = 1, NODES = 5, LEAFS = 10, MODELS = 14 };

static void Put( Bytes &b, size_t at, const void *p, size_t n ) { memcpy( &b[at], p, n ); }

static Bytes WriteMap( const Map &m )
{
	const size_t sizes[4] = { m.planes.size() * 20, m.nodes.size() * 24, m.leafs.size() * 28, 64 };
	const int lumps[4] = { PLANES, NODES, LEAFS, MODELS };
	Bytes b( HEADER + sizes[0] + sizes[1] + sizes[2] + sizes[3], 0 );
	const int version = 30;
	Put( b, 0, &version, 4 );
	size_t at[4], ofs = HEADER;
	for ( int i = 0; i < 4; i++ )
	{
		const int entry[2] = { (int)ofs, (int)sizes[i] };
		Put( b, 4 + lumps[i] * 8, entry, 8 );
		at[i] = ofs;
		ofs += sizes[i];
	}
	for ( size_t i = 0; i < m.planes.size(); i++ )
	{
		Put( b, at[0] + i * 20, m.planes[i].normal, 12 );
		Put( b, at[0] + i * 20 + 12, &m.planes[i].dist, 4 );
		Put( b, at[0] + i * 20 + 16, &m.planes[i].type, 4 );
	}
	for ( size_t i = 0; i < m.nodes.size(); i++ )
	{
		Put( b, at[1] + i * 24, &m.nodes[i].plane, 4 );
		Put( b, at[1] + i * 24 + 4, m.nodes[i].children, 4 );
	}
	for ( size_t i = 0; i < m.leafs.size(); i++ )
		Put( b, at[2] + i * 28, &m.leafs[i], 4 );
	Put( b, at[3] + 52, &m.visleafs, 4 );
	return b;
}

static Map ReadMap( const Bytes &b )
{
	Map m;
	int ofs[LUMPS], len[LUMPS];
	for ( int i = 0; i < LUMPS; i++ )
	{
		memcpy( &ofs[i], &b[ 4 + i * 8 ], 4 );
		memcpy( &len[i], &b[ 8 + i * 8 ], 4 );
	}
	m.planes.resize( len[PLANES] / 20 );
	for ( size_t i = 0; i < m.planes.size(); i++ )
	{
		memcpy( m.planes[i].normal, &b[ ofs[PLANES] + i * 20 ], 12 );
		memcpy( &m.planes[i].dist, &b[ ofs[PLANES] + i * 20 + 12 ], 4 );
		memcpy( &m.planes[i].type, &b[ ofs[PLANES] + i * 20 + 16 ], 4 );
	}
	m.nodes.resize( len[NODES] / 24 );
	for ( size_t i = 0; i < m.nodes.size(); i++ )
	{
		memcpy( &m.nodes[i].plane, &b[ ofs[NODES] + i * 24 ], 4 );
		memcpy( m.nodes[i].children, &b[ ofs[NODES] + i * 24 + 4 ], 4 );
	}
	m.leafs.resize( len[LEAFS] / 28 );
	for ( size_t i = 0; i < m.leafs.size(); i++ )
		memcpy( &m.leafs[i], &b[ ofs[LEAFS] + i * 28 ], 4 );
	memcpy( &m.visleafs, &b[ ofs[MODELS] + 52 ], 4 );
	return m;
}

//---------------------------------------------------------
// The answers to compare with
//---------------------------------------------------------

// The engine's rule (SV_FindTouchedLeafs), node by node
static void EngineTouched( const Map &m, int node, const float *mins, const float *maxs, std::set<int> &out )
{
	if ( node < 0 )
	{
		if ( m.leafs[ -1 - node ] != -2 )
			out.insert( -1 - node - 1 );
		return;
	}
	const Plane &p = m.planes[ m.nodes[node].plane ];
	int sides;
	if ( p.type < 3 )
		sides = p.dist <= mins[p.type] ? 1 : ( p.dist >= maxs[p.type] ? 2 : 3 );
	else
	{
		float d1 = 0, d2 = 0;
		for ( int i = 0; i < 3; i++ )
		{
			d1 += p.normal[i] * ( p.normal[i] >= 0 ? maxs[i] : mins[i] );
			d2 += p.normal[i] * ( p.normal[i] >= 0 ? mins[i] : maxs[i] );
		}
		sides = ( d1 >= p.dist ? 1 : 0 ) + ( d2 < p.dist ? 2 : 0 );
	}
	if ( sides & 1 )
		EngineTouched( m, m.nodes[node].children[0], mins, maxs, out );
	if ( sides & 2 )
		EngineTouched( m, m.nodes[node].children[1], mins, maxs, out );
}

// The engine's walk to find anything visible under a node (CM_HeadnodeVisible): the leaves it can meet. The file also
// has the trees of the brush models, whose leaves are in no set
static void EngineUnder( const Map &m, int node, std::set<int> &out )
{
	if ( node >= 0 )
	{
		EngineUnder( m, m.nodes[node].children[0], out );
		EngineUnder( m, m.nodes[node].children[1], out );
	}
	else if ( m.leafs[ -1 - node ] != -2 && -1 - node <= m.visleafs )
		out.insert( -1 - node - 1 );
}

static int PointLeaf( const Map &m, const float *p )
{
	int node = 0;
	while ( node >= 0 )
	{
		const Plane &pl = m.planes[ m.nodes[node].plane ];
		const float d = pl.normal[0] * p[0] + pl.normal[1] * p[1] + pl.normal[2] * p[2] - pl.dist;
		node = m.nodes[node].children[ d > 0 ? 0 : 1 ];
	}
	return -1 - node;
}

static std::set<int> Bits( const Bytes &bits )
{
	std::set<int> s;
	for ( size_t i = 0; i < bits.size() * 8; i++ )
	{
		if ( bits[ i >> 3 ] & ( 1 << ( i & 7 ) ) )
			s.insert( (int)i );
	}
	return s;
}

// every node of the map, or `most` of them
static void CheckNodes( const Map &m, const CBspLeafs &tree, int most )
{
	const int count = (int)m.nodes.size();
	Bytes bits;
	for ( int i = 0; i < count && i < most; i++ )
	{
		const int node = count <= most ? i : ( i ? (int)( Rand() % count ) : 0 );
		std::set<int> engine;
		EngineUnder( m, node, engine );
		CHECK( tree.Under( node, bits ) );
		CHECK( bits.size() == (size_t)( m.visleafs + 7 ) / 8 );
		CHECK( Bits( bits ) == engine );
	}
	CHECK( !tree.Under( -1, bits ) );
	CHECK( !tree.Under( count, bits ) );
}

//---------------------------------------------------------
// Made up trees
//---------------------------------------------------------

struct Region { float lo[3], hi[3]; };

// splits the region `depth` times (pre-order, as the compiler writes nodes); regions: by leaf, of a tree without
// sloped planes
static int Grow( Map &m, std::vector<Region> &regions, const Region &r, int depth, bool sloped )
{
	if ( !depth || Rand() % 12 == 0 )
	{
		if ( Rand() % 5 == 0 )
			return -1;		// the one solid leaf 0
		m.leafs.push_back( Rand() % 7 == 0 ? -2 : -1 );
		regions.push_back( r );
		return -(int)m.leafs.size();
	}

	const int axis = Rand() % 3;
	Plane p = { { 0, 0, 0 }, 0, axis };
	Region front = r, back = r;
	if ( sloped && Rand() % 2 )
	{
		float len = 0;
		for ( int i = 0; i < 3; i++ )
		{
			p.normal[i] = RandFloat( -1, 1 );
			len += p.normal[i] * p.normal[i];
		}
		len = sqrtf( len ) + 0.001f;
		for ( int i = 0; i < 3; i++ )
		{
			p.normal[i] /= len;
			p.dist += p.normal[i] * RandFloat( r.lo[i], r.hi[i] );
		}
		p.type = 3 + axis;
	}
	else
	{
		p.normal[axis] = 1;
		p.dist = RandCoord( r.lo[axis], r.hi[axis] );
		front.lo[axis] = fmaxf( front.lo[axis], p.dist );
		back.hi[axis] = fminf( back.hi[axis], p.dist );
	}

	const size_t n = m.nodes.size();
	m.nodes.push_back( Node() );
	m.nodes[n].plane = (int)m.planes.size();
	m.planes.push_back( p );
	const int a = Grow( m, regions, front, depth - 1, sloped );
	const int b = Grow( m, regions, back, depth - 1, sloped );
	m.nodes[n].children[0] = (short)a;
	m.nodes[n].children[1] = (short)b;
	return (int)n;
}

static Map MakeMap( std::vector<Region> &regions, int depth, bool sloped )
{
	const Region world = { { -4096, -4096, -4096 }, { 4096, 4096, 4096 } };
	Map m;
	do
	{
		m = Map();
		m.leafs.push_back( -2 );
		regions.assign( 1, world );
	}
	while ( Grow( m, regions, world, depth, sloped ) < 0 || m.leafs.size() < 2 );
	m.visleafs = (int)m.leafs.size() - 1;
	m.leafs.push_back( -1 );		// a brush model's leaf: never in a set
	return m;
}

// the leaves at the border of the world have no end there
static bool Overlaps( float mins, float maxs, float lo, float hi )
{
	return ( lo == -4096 || maxs > lo ) && ( hi == 4096 || mins < hi );
}

static void RandBox( float *mins, float *maxs, float size )
{
	for ( int i = 0; i < 3; i++ )
	{
		mins[i] = RandCoord( -4200, 4000 );
		maxs[i] = mins[i] + RandCoord( 8, size );
	}
}

static void TestTrees( void )
{
	for ( int round = 0; round < 60; round++ )
	{
		const bool sloped = round % 2 != 0;
		s_bWhole = round % 4 >= 2;
		std::vector<Region> regions;
		const Map m = MakeMap( regions, 2 + round % 10, sloped );
		const Bytes file = WriteMap( m );
		CBspLeafs tree;
		CHECK( tree.Load( &file[0], (int)file.size() ) );
		CHECK( tree.Loaded() );
		CheckNodes( m, tree, 1000 );

		for ( int i = 0; i < 200; i++ )
		{
			float mins[3], maxs[3];
			RandBox( mins, maxs, i % 2 ? 300 : 5000 );
			Bytes bits;
			CHECK( tree.Touched( mins, maxs, bits ) );
			CHECK( bits.size() == (size_t)( m.visleafs + 7 ) / 8 );
			const std::set<int> found = Bits( bits );

			std::set<int> engine;
			EngineTouched( m, 0, mins, maxs, engine );
			CHECK( found == engine );

			if ( !sloped )
			{
				std::set<int> all;
				for ( int leaf = 1; leaf <= m.visleafs; leaf++ )
				{
					bool in = m.leafs[leaf] != -2;
					for ( int k = 0; k < 3; k++ )
						in = in && Overlaps( mins[k], maxs[k], regions[leaf].lo[k], regions[leaf].hi[k] );
					if ( in )
						all.insert( leaf - 1 );
				}
				CHECK( found == all );
			}

			for ( int k = 0; k < 20; k++ )
			{
				float p[3];
				for ( int j = 0; j < 3; j++ )
					p[j] = RandFloat( mins[j], maxs[j] );
				const int leaf = PointLeaf( m, p );
				CHECK( m.leafs[leaf] == -2 || found.count( leaf - 1 ) );
			}
		}
	}
}

//---------------------------------------------------------
// Compiled maps
//---------------------------------------------------------

static void TestFile( const char *path )
{
	FILE *f = fopen( path, "rb" );
	CHECK( f != NULL );
	if ( !f )
		return;
	Bytes file;
	unsigned char buf[ 65536 ];
	size_t n;
	while ( ( n = fread( buf, 1, sizeof( buf ), f ) ) > 0 )
		file.insert( file.end(), buf, buf + n );
	fclose( f );

	CBspLeafs tree;
	CHECK( tree.Load( &file[0], (int)file.size() ) );
	const Map m = ReadMap( file );

	const float all[2][3] = { { -40000, -40000, -40000 }, { 40000, 40000, 40000 } };
	Bytes bits;
	CHECK( tree.Touched( all[0], all[1], bits ) );
	size_t open = 0;
	for ( int leaf = 1; leaf <= m.visleafs; leaf++ )
		open += m.leafs[leaf] != -2;
	CHECK( Bits( bits ).size() == open );
	CheckNodes( m, tree, 2000 );

	size_t most = 0;
	for ( int i = 0; i < 2000; i++ )
	{
		float mins[3], maxs[3];
		s_bWhole = i % 4 >= 2;
		RandBox( mins, maxs, i % 2 ? 300 : 3000 );
		CHECK( tree.Touched( mins, maxs, bits ) );
		std::set<int> engine;
		EngineTouched( m, 0, mins, maxs, engine );
		CHECK( Bits( bits ) == engine );
		most = engine.size() > most ? engine.size() : most;
	}
	printf( "%s: %d nodes, %d leaves, %d open; a box touched up to %d\n", path, (int)m.nodes.size(), m.visleafs,
		(int)open, (int)most );
}

//---------------------------------------------------------
// Damaged files
//---------------------------------------------------------

static void Try( const unsigned char *data, int length )
{
	CBspLeafs tree;
	Bytes bits;
	float mins[3], maxs[3];
	const bool ok = tree.Load( data, length );
	CHECK( ok == tree.Loaded() );
	for ( int i = 0; i < 4; i++ )
	{
		RandBox( mins, maxs, 6000 );
		const bool touched = tree.Touched( mins, maxs, bits );
		CHECK( ok || !touched );
		const bool under = tree.Under( (int)( Rand() % 40 ) - 1, bits );
		CHECK( ok || !under );
	}
}

static void TestDamaged( void )
{
	std::vector<Region> regions;
	const Map m = MakeMap( regions, 5, true );
	const Bytes file = WriteMap( m );

	CBspLeafs tree;
	CHECK( !tree.Load( NULL, 0 ) );
	CHECK( !tree.Load( NULL, 1000000 ) );

	// cut off anywhere (a copy of just that size, so a read past the end is an error)
	for ( size_t n = 0; n < file.size(); n++ )
	{
		unsigned char *cut = (unsigned char *)malloc( n ? n : 1 );
		memcpy( cut, &file[0], n );
		CHECK( !tree.Load( cut, (int)n ) );
		CHECK( !tree.Loaded() );
		Try( cut, (int)n );
		free( cut );
	}

	// another version
	Bytes bad = file;
	bad[0] = 29;
	CHECK( !tree.Load( &bad[0], (int)bad.size() ) );

	// a node, leaf or plane that is not there
	const int at = 4 + NODES * 8;
	int nodes;
	memcpy( &nodes, &file[at], 4 );
	const short wrong[3] = { (short)m.nodes.size(), (short)( -1 - (int)m.leafs.size() ), 32767 };
	for ( int i = 0; i < 3; i++ )
	{
		bad = file;
		memcpy( &bad[ nodes + 4 ], &wrong[i], 2 );
		CHECK( !tree.Load( &bad[0], (int)bad.size() ) );
		CHECK( !tree.Loaded() );
	}
	const int planes[2] = { -1, (int)m.planes.size() };
	for ( int i = 0; i < 2; i++ )
	{
		bad = file;
		memcpy( &bad[nodes], &planes[i], 4 );
		CHECK( !tree.Load( &bad[0], (int)bad.size() ) );
	}

	// a number of leaves that can't be
	int models;
	memcpy( &models, &file[ 4 + MODELS * 8 ], 4 );
	const int visleafs[4] = { -1, 0, (int)m.leafs.size(), 0x7FFFFFFF };
	for ( int i = 0; i < 4; i++ )
	{
		bad = file;
		memcpy( &bad[ models + 52 ], &visleafs[i], 4 );
		CHECK( !tree.Load( &bad[0], (int)bad.size() ) );
	}

	// a loop: every node's children are the top again. The search ends and says so
	bad = file;
	for ( size_t i = 0; i < m.nodes.size(); i++ )
		memset( &bad[ nodes + i * 24 + 4 ], 0, 4 );
	const float mins[3] = { -4096, -4096, -4096 }, maxs[3] = { 4096, 4096, 4096 };
	Bytes bits;
	CHECK( tree.Load( &bad[0], (int)bad.size() ) );
	CHECK( !tree.Touched( mins, maxs, bits ) );
	CHECK( !tree.Under( 0, bits ) );

	// a good file after a bad one
	CHECK( tree.Load( &file[0], (int)file.size() ) );
	CHECK( tree.Touched( mins, maxs, bits ) );
	CHECK( tree.Under( 0, bits ) );
	tree.Clear();
	CHECK( !tree.Loaded() );
	CHECK( !tree.Touched( mins, maxs, bits ) );
	CHECK( !tree.Under( 0, bits ) );

	// bytes changed at random, the header more often
	for ( int round = 0; round < 40000; round++ )
	{
		bad = file;
		const int changes = 1 + Rand() % 6;
		for ( int i = 0; i < changes; i++ )
			bad[ Rand() % ( Rand() % 2 ? HEADER : bad.size() ) ] = Rand() % 3 ? (unsigned char)Rand() : 255;
		Try( &bad[0], (int)bad.size() );
	}
}

int main( int argc, char **argv )
{
	TestTrees();
	for ( int i = 1; i < argc; i++ )
		TestFile( argv[i] );
	TestDamaged();
	printf( "bsp_leafs: %d checks, %d failed\n", s_iChecks, s_iFailures );
	return s_iFailures ? 1 : 0;
}
