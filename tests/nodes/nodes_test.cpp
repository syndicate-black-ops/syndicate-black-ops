// Offline test of the node graph files (maps/graphs/<map>.nod), built by run_test.sh with ASan/UBSan and 32-bit like
// the game: the real src/dlls/nodes.cpp on a small stand-in for the engine. Checks the 16 bytes that name the BSP, the
// rules for old and new files, files cut off at every length, hostile counts and indexes, that every graph the game
// accepts can be searched without leaving its memory, and that a stop while saving leaves no half file. The stored
// routes: every step of graphs of many sizes against a fresh search for the shortest way, and wrong routes refused.
//   nodes_test <empty folder> <mutated files> [file.nod ...]      (.nod files must load and be searched without errors;
//      one whose routes have a wrong step is refused, and says FAIL here)
#include <math.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <string>
#include <time.h>
#include <algorithm>
#include <functional>
#include <queue>
#include <vector>
#include <random>

// nodes.cpp prints when its search holds more nodes than it has room for
static int s_iQueueFull;
static int CountQueueFull( const char *, ... ) { return ++s_iQueueFull; }
#define printf CountQueueFull
#include "nodes.cpp"
#undef printf

typedef std::vector<unsigned char> bytes_t;

static int s_iFailures;
static const int s_iTimeLimit = 1000;	// seconds, for a search that never ends
#define CHECK( x ) do { if ( !( x ) ) { printf( "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x ); s_iFailures++; } } while ( 0 )

//---------------------------------------------------------
// The engine: files in one folder, traces that hit at random, no entities
//---------------------------------------------------------
enginefuncs_t g_engfuncs;
globalvars_t *gpGlobals;
edict_t *g_pBodyQueueHead;
BOOL gTouchDisabled;

static std::string s_root;			// the game folder
static std::string s_log;			// what the game printed
static std::mt19937 s_rng( 2026 );
static int s_iOpenFiles;			// loaded and not given back
static int s_iBspReads;
static bool s_bTraceHits;
static int s_iCompare;				// CompareFileTime's answer: > 0 = the BSP is newer
static const char *s_pszNoFile;		// CompareFileTime fails for this file

static std::string PathOf( const std::string &name ) { return s_root + "/" + name; }

static bool ReadFile( const std::string &path, bytes_t &out )
{
	FILE *f = fopen( path.c_str(), "rb" );
	if ( !f )
		return false;
	unsigned char buf[65536];
	size_t n;
	out.clear();
	while ( ( n = fread( buf, 1, sizeof( buf ), f ) ) > 0 )
		out.insert( out.end(), buf, buf + n );
	fclose( f );
	return true;
}

static void WriteFile( const std::string &path, const bytes_t &data )
{
	FILE *f = fopen( path.c_str(), "wb" );
	if ( !f || ( data.size() && fwrite( data.data(), 1, data.size(), f ) != data.size() ) )
	{
		printf( "cannot write %s\n", path.c_str() );
		exit( 2 );
	}
	fclose( f );
}

// The folders in the engine's order: the addon folder, the game folder, the downloads
static bool FindFile( const std::string &name, bytes_t &out )
{
	return ReadFile( PathOf( "addon/" + name ), out ) || ReadFile( PathOf( name ), out ) || ReadFile( PathOf( "downloads/" + name ), out );
}

static byte *Eng_LoadFile( char *name, int *pLength )
{
	bytes_t d;
	if ( !FindFile( name, d ) )
		return NULL;
	if ( strstr( name, ".bsp" ) )
		s_iBspReads++;
	byte *p = (byte *)malloc( d.size() );	// exactly the file's size: reading past it is an error
	if ( d.size() )
		memcpy( p, d.data(), d.size() );
	*pLength = (int)d.size();
	s_iOpenFiles++;
	return p;
}
static void Eng_FreeFile( void *p ) { free( p ); s_iOpenFiles--; }
static int Eng_CompareFileTime( char *a, char *b, int *pResult )
{
	bytes_t d;
	if ( !FindFile( a, d ) || !FindFile( b, d ) )
		return 0;
	*pResult = s_iCompare;
	return 1;
}
static void Eng_GetGameDir( char *out ) { strcpy( out, s_root.c_str() ); }
static void Eng_Alert( ALERT_TYPE, char *fmt, ... )
{
	char buf[1024];
	va_list ap;
	va_start( ap, fmt );
	vsnprintf( buf, sizeof( buf ), fmt, ap );
	va_end( ap );
	if ( s_log.size() < 100000 )
		s_log += buf;
}
static long Eng_RandomLong( long lo, long hi ) { return lo + (long)( s_rng() % (unsigned)( hi - lo + 1 ) ); }
static void Eng_CrcInit( CRC32_t *c ) { *c = 0xFFFFFFFFul; }
static void Eng_CrcBuffer( CRC32_t *c, void *p, int len )
{
	unsigned int crc = (unsigned int)*c;
	for ( int i = 0; i < len; i++ )
	{
		crc ^= ( (unsigned char *)p )[i];
		for ( int k = 0; k < 8; k++ )
			crc = ( crc & 1 ) ? 0xEDB88320u ^ ( crc >> 1 ) : crc >> 1;
	}
	*c = crc;
}
static CRC32_t Eng_CrcFinal( CRC32_t c ) { return c ^ 0xFFFFFFFFul; }
static edict_t s_edicts[8];
static edict_t *Eng_FindByString( edict_t *, const char *, const char *pszValue )
{
	return pszValue[0] == '*' && pszValue[1] == '1' ? &s_edicts[1] : &s_edicts[0];	// *1 is there, others are not
}
static int Eng_EntOffset( const edict_t *p ) { return (int)( (const char *)p - (const char *)s_edicts ); }

void UTIL_TraceLine( const Vector &, const Vector &, IGNORE_MONSTERS, edict_t *, TraceResult *ptr )
{
	memset( ptr, 0, sizeof( *ptr ) );
	ptr->flFraction = s_bTraceHits && s_rng() % 3 == 0 ? 0.5f : 1.0f;
}

static void SetupEngine( void )
{
	static globalvars_t globals;
	gpGlobals = &globals;
	g_engfuncs.pfnLoadFileForMe = Eng_LoadFile;
	g_engfuncs.pfnFreeFile = Eng_FreeFile;
	g_engfuncs.pfnCompareFileTime = Eng_CompareFileTime;
	g_engfuncs.pfnGetGameDir = Eng_GetGameDir;
	g_engfuncs.pfnAlertMessage = Eng_Alert;
	g_engfuncs.pfnRandomLong = Eng_RandomLong;
	g_engfuncs.pfnCRC32_Init = Eng_CrcInit;
	g_engfuncs.pfnCRC32_ProcessBuffer = Eng_CrcBuffer;
	g_engfuncs.pfnCRC32_Final = Eng_CrcFinal;
	g_engfuncs.pfnFindEntityByString = Eng_FindByString;
	g_engfuncs.pfnEntOffsetOfPEntity = Eng_EntOffset;
	for ( int i = 0; i < 8; i++ )
		s_edicts[i].v.pContainingEntity = &s_edicts[i];
}

//---------------------------------------------------------
// Graphs
//---------------------------------------------------------
#define MAP "testmap"
#define NOD "maps/graphs/" MAP ".nod"
#define BSP "maps/" MAP ".bsp"

// What CWorld::Precache does with the graph at a map start. TRUE: loaded from the file, FALSE: ready to be built.
static BOOL StartMap( BOOL *pfChecked = NULL )
{
	s_log.clear();
	WorldGraph.InitGraph();
	BOOL fChecked = WorldGraph.CheckNODFile( (char *)MAP );
	if ( pfChecked )
		*pfChecked = fChecked;
	return fChecked && WorldGraph.FLoadGraph( (char *)MAP );
}

// Empty, as the game needs it to build a new graph
static bool GraphIsEmpty( void )
{
	const CGraph &g = WorldGraph;
	return !g.m_fGraphPresent && !g.m_fGraphPointersSet && !g.m_fRoutingComplete && !g.m_pNodes && !g.m_pLinkPool
		&& !g.m_pRouteInfo && !g.m_di && !g.m_pHashLinks && !g.m_cNodes && !g.m_cLinks && !g.m_nRouteInfo
		&& !g.m_nHashLinks && !g.m_CheckedCounter && !g.m_iLastActiveIdleSearch && !g.m_iLastCoverSearch;
}

// Builds a graph of cx * cy nodes with the game's own functions, without the walk between the nodes
// (CTestHull::BuildNodeGraph needs a map). The same seed gives the same graph.
static void BuildGraph( int cx, int cy, unsigned int seed )
{
	s_rng.seed( seed );
	WorldGraph.AllocNodes();
	StampBsp( MAP );	// CTestHull::Spawn
	CGraph &g = WorldGraph;
	for ( int i = 0; i < cx * cy; i++ )
	{
		CNode &n = g.m_pNodes[ g.m_cNodes++ ];
		n.m_vecOrigin = n.m_vecOriginPeek = Vector( ( i % cx ) * 64 + (int)( s_rng() % 16 ), ( i / cx ) * 64, s_rng() % 100 );
		n.m_afNodeInfo = i % 7 == 6 ? bits_NODE_AIR : bits_NODE_LAND;
		n.m_sHintType = i % 5 == 0 ? HINT_WORLD_DOOR : 0;
	}
	std::vector<CLink> links;
	for ( int i = 0; i < g.m_cNodes; i++ )
	{
		g.m_pNodes[i].m_iFirstLink = (int)links.size();
		static const int step[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
		for ( int k = 0; k < 4; k++ )
		{
			int x = i % cx + step[k][0], y = i / cx + step[k][1];
			if ( x < 0 || y < 0 || x >= cx || y >= cy || s_rng() % 9 == 0 )
				continue;
			CLink l;
			memset( &l, 0, sizeof( l ) );
			l.m_iSrcNode = i;
			l.m_iDestNode = y * cx + x;
			l.m_afLinkInfo = 15 >> ( s_rng() % 3 );
			l.m_flWeight = 64;
			if ( s_rng() % 10 == 0 )
			{
				l.m_pLinkEnt = &s_edicts[1].v;
				memcpy( l.m_szLinkEntModelname, "*1\0\0", 4 );
			}
			links.push_back( l );
			g.m_pNodes[i].m_cNumLinks++;
		}
	}
	g.m_cLinks = (int)links.size();
	g.m_pLinkPool = (CLink *)calloc( sizeof( CLink ), links.size() );
	memcpy( g.m_pLinkPool, links.data(), sizeof( CLink ) * links.size() );
	g.SortNodes();
	g.BuildLinkLookups();
	g.BuildRegionTables();
	g.m_fGraphPresent = g.m_fGraphPointersSet = TRUE;
	g.m_fRoutingComplete = FALSE;
	// doors on the links: no way for the routes (they need entities)
	std::vector<entvars_t *> ents;
	for ( int i = 0; i < g.m_cLinks; i++ )
	{
		ents.push_back( g.m_pLinkPool[i].m_pLinkEnt );
		g.m_pLinkPool[i].m_pLinkEnt = NULL;
	}
	g.ComputeStaticRoutingTables();
	for ( int i = 0; i < g.m_cLinks; i++ )
		g.m_pLinkPool[i].m_pLinkEnt = ents[i];
}

// Everything the monsters' code does with a loaded graph (nodes.cpp, monsters.cpp, schedule.cpp, guide_monsters.cpp,
// subs.cpp), from every node or from cSamples random ones. ASan/UBSan watch the memory, the alarm in main endless loops.
static void UseGraph( int cSamples )
{
	CGraph &g = WorldGraph;
	const int n = g.m_cNodes;
	bool all = cSamples <= 0;
	auto node = [&]( int i ) { return all ? i : (int)( s_rng() % n ); };
	auto check = [&]( int i ) { if ( i < 0 || i >= n ) { printf( "FAIL: node %d of %d\n", i, n ); s_iFailures++; } };

	CHECK( g.m_fGraphPresent && !g.m_fGraphPointersSet && n > 0 );
	CHECK( g.FindNearestNode( Vector( 0, 0, 0 ), bits_NODE_LAND ) == -1 );	// not before the pointers are set
	CHECK( g.FSetGraphPointers() );

	for ( int k = 0; k < ( all ? n : cSamples ); k++ )
	{
		int from = node( k );
		for ( int hull = 0; hull < MAX_NODE_HULLS; hull++ )
		{
			for ( int cap = 0; cap < 2; cap++ )
			{
				for ( int d = 0; d < ( all ? n : 4 ); d++ )
				{
					int to = all ? d : ( d == 0 ? n - 1 : node( d ) );
					check( g.NextNodeInRoute( from, to, hull, cap ) );
				}
			}
			int to = (int)( s_rng() % n ), path[ MAX_PATH_SIZE ];
			int c = g.FindShortestPath( path, from, to, hull, s_rng() % 2 ? bits_CAP_OPEN_DOORS : 0 );
			CHECK( c >= 0 && c <= MAX_PATH_SIZE );
			for ( int i = 0; i < c; i++ )
				check( path[i] );
			volatile float len = g.PathLength( from, to, hull, 0 );
			(void)len;
		}
		int iLink;
		g.HashSearch( from, (int)( s_rng() % n ), iLink );
		CHECK( iLink >= -1 && iLink < g.m_cLinks );
		for ( int i = 0; i < g.m_pNodes[from].m_cNumLinks && i < 200; i++ )
		{
			check( g.INodeLink( from, i ) );
			volatile entvars_t *pev = g.NodeLink( from, i ).m_pLinkEnt;
			CHECK( !pev || pev == &s_edicts[1].v );
		}
		// a monster at a node, between nodes and far outside the map
		const Vector &o = g.m_pNodes[from].m_vecOrigin;
		const Vector spots[4] = { o, o + Vector( s_rng() % 200, s_rng() % 200, 10 ), Vector( 0, 0, 0 ), Vector( 32000, -32000, 9000 ) };
		for ( int i = 0; i < 4; i++ )
		{
			int near = g.FindNearestNode( spots[i], 1 << ( s_rng() % 3 ) );
			if ( near != -1 )
				check( near );
		}
	}
	// the searches that go on where the last one stopped
	check( ( n - 1 + g.m_iLastCoverSearch ) % n );
	check( ( 0 + g.m_iLastCoverSearch ) % n );
	check( ( n - 1 + g.m_iLastActiveIdleSearch ) % n );
	check( ( 0 + g.m_iLastActiveIdleSearch ) % n );
}

//---------------------------------------------------------
// The file, seen from outside
//---------------------------------------------------------
static int GetInt( const bytes_t &d, size_t o ) { int v; memcpy( &v, &d[o], 4 ); return v; }
static void PutInt( bytes_t &d, size_t o, int v ) { memcpy( &d[o], &v, 4 ); }
static void PutFloat( bytes_t &d, size_t o, float v ) { memcpy( &d[o], &v, 4 ); }

#define G( field ) ( 4 + offsetof( CGraph, field ) )

struct layout_t { size_t nodes, links, di, route, hash, end; };
static layout_t Layout( const bytes_t &d )
{
	layout_t l;
	l.nodes = 4 + sizeof( CGraph );
	l.links = l.nodes + sizeof( CNode ) * GetInt( d, G( m_cNodes ) );
	l.di = l.links + sizeof( CLink ) * GetInt( d, G( m_cLinks ) );
	l.route = l.di + sizeof( DIST_INFO ) * GetInt( d, G( m_cNodes ) );
	l.hash = l.route + GetInt( d, G( m_nRouteInfo ) );
	l.end = l.hash + sizeof( short ) * GetInt( d, G( m_nHashLinks ) );
	return l;
}

// Two files hold the same graph: all but the pointers, and the fields a search sets before it reads them
static bool SameGraph( const bytes_t &a, const bytes_t &b )
{
	if ( a.size() != b.size() )
		return false;
	for ( size_t i = 0; i < a.size(); i++ )
	{
		if ( ( i >= G( m_pNodes ) && i < G( m_cNodes ) ) || ( i >= G( m_di ) && i < G( m_RangeStart ) )
			|| ( i >= G( m_flShortest ) && i < G( m_RegionMin ) ) || ( i >= G( m_pHashLinks ) && i < G( m_nHashLinks ) ) )
			continue;
		if ( a[i] != b[i] )
			return false;
	}
	return true;
}

static bytes_t s_bsp, s_good;	// a BSP and its stamped .nod
static bytes_t s_plain;			// the same without the stamp: a file of an older version

static void TestStamp( void )
{
	CHECK( sizeof( NOD_STAMP ) == 16 );
	CHECK( MC_Crc32( (const unsigned char *)"123456789", 9 ) == 0xCBF43926u );

	s_bsp.assign( { '1', '2', '3', '4', '5', '6', '7', '8', '9' } );
	WriteFile( PathOf( BSP ), s_bsp );
	remove( PathOf( NOD ).c_str() );

	// no file: nothing is loaded, the BSP is not read before a graph is built
	s_iBspReads = 0;
	CHECK( !StartMap() );
	CHECK( s_iBspReads == 0 );
	BuildGraph( 9, 7, 5 );
	CHECK( s_iBspReads == 1 );

	// the BSP changes while the graph is built: the file names the one the map started with
	bytes_t other = { 'o', 't', 'h', 'e', 'r' };
	WriteFile( PathOf( BSP ), other );
	CHECK( WorldGraph.FSaveGraph( (char *)MAP ) );
	WriteFile( PathOf( BSP ), s_bsp );
	CHECK( s_iBspReads == 1 );

	bytes_t tmp;
	CHECK( ReadFile( PathOf( NOD ), s_good ) );
	CHECK( !ReadFile( PathOf( NOD ".tmp" ), tmp ) );
	size_t e = Layout( s_good ).end;
	CHECK( s_good.size() == e + 16 );
	CHECK( !memcmp( &s_good[e], "BSPC", 4 ) );
	CHECK( GetInt( s_good, e + 4 ) == 1 );
	CHECK( (unsigned int)GetInt( s_good, e + 8 ) == 0xCBF43926u );
	CHECK( GetInt( s_good, e + 12 ) == 9 );
	CHECK( GetInt( s_good, 0 ) == 16 );
	s_plain.assign( s_good.begin(), s_good.begin() + e );

	// loaded: what was saved
	CGraph built = WorldGraph;	// its memory is given back by the next InitGraph, only the numbers are used
	CHECK( StartMap() );
	CHECK( s_log.find( "WARNING" ) == std::string::npos );
	const CGraph &g = WorldGraph;
	CHECK( g.m_cNodes == built.m_cNodes && g.m_cLinks == built.m_cLinks && g.m_nRouteInfo == built.m_nRouteInfo && g.m_nHashLinks == built.m_nHashLinks );
	layout_t l = Layout( s_good );
	CHECK( !memcmp( g.m_pNodes, &s_good[l.nodes], l.links - l.nodes ) );
	CHECK( !memcmp( g.m_pLinkPool, &s_good[l.links], l.di - l.links ) );
	CHECK( !memcmp( g.m_di, &s_good[l.di], l.route - l.di ) );
	CHECK( !memcmp( g.m_pRouteInfo, &s_good[l.route], l.hash - l.route ) );
	CHECK( !memcmp( g.m_pHashLinks, &s_good[l.hash], l.end - l.hash ) );
	UseGraph( 0 );
}

// The rules: which file is loaded and which graph is built again
static void TestRules( void )
{
	bytes_t d;

	// stamped: only the checksum and the size count, not the time
	for ( s_iCompare = -1; s_iCompare <= 1; s_iCompare++ )
	{
		WriteFile( PathOf( NOD ), s_good );
		s_iBspReads = 0;
		CHECK( StartMap() );
		CHECK( s_iBspReads == 1 );

		d = s_bsp; d[3] ^= 1;	// another BSP of the same size
		WriteFile( PathOf( BSP ), d );
		CHECK( !StartMap() );
		CHECK( GraphIsEmpty() );
		CHECK( s_log.find( "will be updated" ) != std::string::npos );

		d = s_bsp; d.push_back( 0 );
		WriteFile( PathOf( BSP ), d );
		CHECK( !StartMap() );
		WriteFile( PathOf( BSP ), s_bsp );

		d = s_good; d[ d.size() - 1 ] ^= 1;	// the size only
		WriteFile( PathOf( NOD ), d );
		CHECK( !StartMap() );
		d = s_good; d[ d.size() - 8 ] ^= 1;	// the checksum only
		WriteFile( PathOf( NOD ), d );
		CHECK( !StartMap() );

		// a BSP that cannot be read, also with a stamp of zeros
		remove( PathOf( BSP ).c_str() );
		WriteFile( PathOf( NOD ), s_good );
		CHECK( !StartMap() );
		d = s_good;
		memset( &d[ d.size() - 8 ], 0, 8 );
		WriteFile( PathOf( NOD ), d );
		CHECK( !StartMap() );
		WriteFile( PathOf( BSP ), s_bsp );
	}

	// without a stamp (also: another mark or stamp version), as before: by the time, and the BSP is not read
	std::vector<bytes_t> old = { s_plain, s_good, s_good };
	old[1][ s_good.size() - 16 ] = 'X';
	old[2][ s_good.size() - 12 ] = 2;
	for ( size_t i = 0; i < old.size(); i++ )
	{
		WriteFile( PathOf( NOD ), old[i] );
		s_iBspReads = 0;
		s_iCompare = 1;		// the BSP is newer
		CHECK( !StartMap() );
		CHECK( GraphIsEmpty() );
		CHECK( s_log.find( ".NOD File will be updated" ) != std::string::npos );
		s_iCompare = 0;
		CHECK( StartMap() );
		s_iCompare = -1;
		CHECK( StartMap() );
		CHECK( ( s_log.find( "longer than expected by 16 bytes" ) != std::string::npos ) == ( i > 0 ) );
		CHECK( s_iBspReads == 0 );
		UseGraph( 5 );
	}

	// the BSP cannot be read when a graph is built: a file without a stamp
	remove( PathOf( NOD ).c_str() );
	remove( PathOf( BSP ).c_str() );
	CHECK( !StartMap() );
	BuildGraph( 9, 7, 5 );
	CHECK( WorldGraph.FSaveGraph( (char *)MAP ) );
	CHECK( ReadFile( PathOf( NOD ), d ) && SameGraph( d, s_plain ) );
	WriteFile( PathOf( BSP ), s_bsp );
}

// The file cut off after every number of bytes: a graph that lacks nothing, or an empty one that is built again
static void TestCutOff( void )
{
	s_iCompare = -1;
	for ( size_t n = 0; n < s_good.size(); n++ )
	{
		WriteFile( PathOf( NOD ), bytes_t( s_good.begin(), s_good.begin() + n ) );
		BOOL fLoaded = StartMap();
		if ( ( fLoaded != 0 ) != ( n >= s_plain.size() ) || ( !fLoaded && !GraphIsEmpty() ) )
		{
			printf( "FAIL: cut off after %d of %d bytes: loaded %d, empty %d\n", (int)n, (int)s_good.size(), fLoaded, GraphIsEmpty() );
			s_iFailures++;
		}
	}
}

// After any file that does not load the game builds the same graph as without a file
static void CheckRebuild( void )
{
	bytes_t d;
	CHECK( GraphIsEmpty() );
	BuildGraph( 9, 7, 5 );
	CHECK( WorldGraph.FSaveGraph( (char *)MAP ) );
	CHECK( ReadFile( PathOf( NOD ), d ) && SameGraph( d, s_good ) );
}

// A file in another folder that is refused: the graph is built once, the next starts load the saved one
static void TestFolders( void )
{
	bytes_t other = s_good, damaged = s_good, plaindamaged = s_plain, d;
	other[ s_good.size() - 8 ] ^= 1;
	PutInt( damaged, G( m_cLinks ), -1 );
	PutInt( plaindamaged, G( m_cLinks ), -1 );
	const struct { const char *name; const bytes_t *file; int iCompare; } bad[] = {
		{ "for another BSP", &other, -1 }, { "damaged", &damaged, -1 }, { "damaged, no stamp", &plaindamaged, -1 },
		{ "no stamp, older than the BSP", &s_plain, 1 }, { "empty", NULL, -1 } };

	for ( const char *folder : { "addon/", "downloads/" } )
	{
		const std::string path = PathOf( std::string( folder ) + NOD );
		for ( const auto &b : bad )
		{
			remove( PathOf( NOD ).c_str() );
			WriteFile( path, b.file ? *b.file : bytes_t() );
			s_iCompare = b.iCompare;
			for ( int start = 1; start <= 3; start++ )
			{
				s_iBspReads = 0;
				BOOL fLoaded = StartMap();
				if ( ( fLoaded != 0 ) != ( start > 1 ) || s_iBspReads > 1 )
				{
					printf( "FAIL: %s%s, start %d: loaded %d, BSP read %d times\n", folder, b.name, start, fLoaded, s_iBspReads );
					s_iFailures++;
				}
				if ( start == 1 )
					CheckRebuild();
				else if ( fLoaded )
					UseGraph( 5 );
			}
		}

		// no own file: the one in the folder is used, and the game saves none
		remove( PathOf( NOD ).c_str() );
		WriteFile( path, s_good );
		s_iCompare = 1;
		CHECK( StartMap() );
		WriteFile( path, s_plain );
		CHECK( !StartMap() );
		s_iCompare = -1;
		s_iBspReads = 0;
		CHECK( StartMap() );
		CHECK( s_iBspReads == 0 );
		CHECK( !ReadFile( PathOf( NOD ), d ) );

		// both fit: the own one, here with another yaw
		bytes_t moved = s_good;
		PutFloat( moved, Layout( s_good ).nodes + offsetof( CNode, m_flHintYaw ), 77 );
		WriteFile( PathOf( NOD ), moved );
		WriteFile( path, s_good );
		CHECK( StartMap() );
		CHECK( WorldGraph.m_pNodes[0].m_flHintYaw == 77 );
		remove( path.c_str() );
	}

	// an own file that does not fit is no reason to leave out a good one in the addon folder
	WriteFile( PathOf( "addon/" NOD ), s_good );
	for ( const bytes_t &own : { other, plaindamaged, bytes_t(), bytes_t( s_good.begin(), s_good.end() - 1 ) } )
	{
		WriteFile( PathOf( NOD ), own );
		s_iCompare = 1;
		s_iBspReads = 0;
		CHECK( StartMap() );
		CHECK( s_iBspReads == 1 );
	}
	remove( PathOf( "addon/" NOD ).c_str() );
}

static void ExpectRefused( const char *what, size_t offset, int value, int size = 4, bool rebuild = false )
{
	bytes_t d = s_good;
	memcpy( &d[offset], &value, size );
	WriteFile( PathOf( NOD ), d );
	BOOL fChecked;
	if ( StartMap( &fChecked ) || !fChecked || !GraphIsEmpty() )
	{
		printf( "FAIL: %s = %d is not refused\n", what, value );
		s_iFailures++;
	}
	if ( rebuild )
		CheckRebuild();
}

static void ExpectRefusedFloat( const char *what, size_t offset, float value )
{
	int v;
	memcpy( &v, &value, 4 );
	ExpectRefused( what, offset, v );
}

static void TestHostile( void )
{
	const layout_t l = Layout( s_good );
	const int cNodes = GetInt( s_good, G( m_cNodes ) ), cLinks = GetInt( s_good, G( m_cLinks ) );
	const int nRoute = GetInt( s_good, G( m_nRouteInfo ) ), nHash = GetInt( s_good, G( m_nHashLinks ) );
	s_iCompare = -1;

	// counts: too small, too large, and products that wrap around in 32 bits
	const int bad[] = { -1, INT_MIN, INT_MAX, 0x10000000, 0x20000000, 0x30000001, 0x55555556, 0x5D1745D2, 0x2E8BA2E9, 0x0AAAAAAB, (int)0x80000001, (int)0xF0000000 };
	for ( int v : bad )
	{
		ExpectRefused( "nodes", G( m_cNodes ), v, 4, true );
		ExpectRefused( "links", G( m_cLinks ), v, 4, true );
		ExpectRefused( "route bytes", G( m_nRouteInfo ), v, 4, true );
		ExpectRefused( "hash entries", G( m_nHashLinks ), v, 4, true );
	}
	for ( int v : { 0, 1025, cNodes + 1, 100000 } )
		ExpectRefused( "nodes", G( m_cNodes ), v );
	for ( int v : { cLinks + 1, 131073, 2000000 } )
		ExpectRefused( "links", G( m_cLinks ), v );
	for ( int v : { 0, nRoute + 1, (int)s_good.size() } )
		ExpectRefused( "route bytes", G( m_nRouteInfo ), v );
	for ( int v : { 0, 1, nHash - 2, nHash - 1, nHash + 1, (int)s_good.size() } )
		ExpectRefused( "hash entries", G( m_nHashLinks ), v );
	ExpectRefused( "version", 0, 15, 4, true );
	ExpectRefused( "version", 0, 17 );

	// indexes, of the first and the last entry of each table
	for ( int i : { 0, cNodes - 1 } )
	{
		size_t n = l.nodes + i * sizeof( CNode ), s = l.di + i * sizeof( DIST_INFO );
		for ( float v : { NAN, INFINITY, -INFINITY, 1e30f } )
			ExpectRefusedFloat( "hint yaw", n + offsetof( CNode, m_flHintYaw ), v );
		for ( int v : { -1, cLinks + 1, INT_MIN, INT_MAX } )
		{
			ExpectRefused( "first link", n + offsetof( CNode, m_iFirstLink ), v );
			ExpectRefused( "links of a node", n + offsetof( CNode, m_cNumLinks ), v );
		}
		for ( int k = 0; k < 8; k++ )
			for ( int v : { -1, nRoute, INT_MIN, INT_MAX } )
				ExpectRefused( "route of a node", n + offsetof( CNode, m_pNextBestNode ) + k * 4, v );
		for ( int k = 0; k < 3; k++ )
		{
			for ( int v : { -1, cNodes, INT_MIN, INT_MAX } )
				ExpectRefused( "sorted node", s + k * 4, v );
			for ( float v : { NAN, INFINITY, -INFINITY, 1e30f, -1e7f } )
			{
				ExpectRefusedFloat( "node origin", n + offsetof( CNode, m_vecOrigin ) + k * 4, v );
				ExpectRefusedFloat( "node peek origin", n + offsetof( CNode, m_vecOriginPeek ) + k * 4, v );
			}
		}
	}
	for ( int i : { 0, cLinks - 1 } )
	{
		for ( int v : { -1, cNodes, INT_MIN, INT_MAX } )
		{
			ExpectRefused( "link source", l.links + i * sizeof( CLink ) + offsetof( CLink, m_iSrcNode ), v );
			ExpectRefused( "link destination", l.links + i * sizeof( CLink ) + offsetof( CLink, m_iDestNode ), v );
		}
	}
	for ( int k = 0; k < 3; k++ )
	{
		for ( float v : { NAN, INFINITY, -INFINITY, 1e30f } )
		{
			ExpectRefusedFloat( "region", G( m_RegionMin ) + k * 4, v );
			ExpectRefusedFloat( "region", G( m_RegionMax ) + k * 4, v );
		}
		float flMin;
		memcpy( &flMin, &s_good[ G( m_RegionMin ) + k * 4 ], 4 );
		ExpectRefusedFloat( "region of size 0", G( m_RegionMax ) + k * 4, flMin - 1 );
		for ( int i : { 0, 255 } )
		{
			size_t o = ( k * NUM_RANGES + i ) * 4;
			ExpectRefused( "range end", G( m_RangeEnd ) + o, INT_MAX );
			ExpectRefused( "range start", G( m_RangeStart ) + o, -1 );
			ExpectRefused( "range start", G( m_RangeStart ) + o, INT_MIN );
		}
	}
	int iDivisor = 2;	// a step with it does not come to every entry
	while ( nHash % iDivisor )
		iDivisor++;
	CHECK( iDivisor < nHash );
	for ( int i = 0; i < 16; i++ )
		for ( int v : { 0, -1, nHash, INT_MIN, INT_MAX, iDivisor, nHash - iDivisor } )
			ExpectRefused( "hash step", G( m_HashPrimes ) + i * 4, v );
	for ( int i : { 0, nHash - 1 } )
		for ( int v : { -2, -32768, cLinks, 32767 } )
			ExpectRefused( "hash entry", l.hash + i * 2, v, 2 );

	// no empty hash entry: a search would never end
	bytes_t d = s_good;
	memset( &d[l.hash], 0, l.end - l.hash );
	WriteFile( PathOf( NOD ), d );
	CHECK( !StartMap() );
	CheckRebuild();

	// what is not refused does no harm: remembered searches, the flags, pointers, routes
	d = s_good;
	for ( int i = 0; i < CACHE_SIZE; i++ )	// node 0's place, which is searched, with a node that does not exist
	{
		size_t o = G( m_Cache ) + i * sizeof( CACHE_ENTRY );
		memcpy( &d[ o + offsetof( CACHE_ENTRY, v ) ], &d[ l.nodes + offsetof( CNode, m_vecOrigin ) ], sizeof( Vector ) );
		d[ o + offsetof( CACHE_ENTRY, n ) + 1 ] = 0x7F;
	}
	PutInt( d, G( m_iLastActiveIdleSearch ), -5 );
	PutInt( d, G( m_iLastCoverSearch ), INT_MAX );
	PutInt( d, G( m_CheckedCounter ), -1 );
	PutInt( d, G( m_fGraphPointersSet ), 1 );
	PutInt( d, G( m_fGraphPresent ), 0 );
	for ( size_t o : { G( m_pNodes ), G( m_pLinkPool ), G( m_pRouteInfo ), G( m_di ), G( m_pHashLinks ) } )
		PutInt( d, o, 0x41414141 );
	for ( int i = 0; i < cLinks; i++ )
		PutInt( d, l.links + i * sizeof( CLink ) + offsetof( CLink, m_pLinkEnt ), 0x41414141 );
	PutFloat( d, l.links + offsetof( CLink, m_flWeight ), NAN );
	WriteFile( PathOf( NOD ), d );
	CHECK( StartMap() );
	UseGraph( 0 );
	for ( int fill : { 0, 1, 127, 128, 129, 255 } )
	{
		d = s_good;
		memset( &d[l.route], fill, l.hash - l.route );
		WriteFile( PathOf( NOD ), d );
		CHECK( !StartMap() );
		CHECK( s_log.find( "bad route" ) != std::string::npos );
		// the same in memory, where the check at load does not look
		WriteFile( PathOf( NOD ), s_good );
		CHECK( StartMap() );
		memset( WorldGraph.m_pRouteInfo, fill, WorldGraph.m_nRouteInfo );
		UseGraph( 0 );
	}

	// a route that goes on through 30 MB
	d = s_good;
	d.insert( d.begin() + l.hash, 30000000, 128 );
	PutInt( d, G( m_nRouteInfo ), nRoute + 30000000 );
	for ( int i = 0; i < cNodes * 8; i++ )
		PutInt( d, l.nodes + i / 8 * sizeof( CNode ) + offsetof( CNode, m_pNextBestNode ) + i % 8 * 4, nRoute );
	WriteFile( PathOf( NOD ), d );
	alarm( 60 );
	CHECK( !StartMap() );
	alarm( s_iTimeLimit );
}

// Changed files: refused, or a graph that can be used
static void TestMutations( const bytes_t &good, int count )
{
	const int values[] = { 0, 1, -1, 2, 62, 63, 64, 127, 128, 255, 256, 1023, 1024, 1025, 32767, 32768, 65535, INT_MAX, INT_MIN, 0x7FC00000, 0x7F800000 };
	int cLoaded = 0;
	const layout_t l = Layout( good );
	s_iCompare = -1;
	for ( int i = 0; i < count; i++ )
	{
		s_rng.seed( 1000 + i );
		bytes_t d = good;
		if ( s_rng() % 2 )
			d.resize( l.end );	// without the stamp
		int changes = 1 + s_rng() % 4;
		for ( int k = 0; k < changes; k++ )
		{
			// half of the changes in the numbers at the front, not in the large tables
			size_t limit = s_rng() % 2 ? l.nodes + 200 : l.end;
			size_t o = s_rng() % ( limit - 4 );
			switch ( s_rng() % 4 )
			{
			case 0: d[o] = (unsigned char)s_rng(); break;
			case 1: PutInt( d, o & ~3u, values[ s_rng() % ARRAYSIZE( values ) ] ); break;
			case 2: d[o] ^= 1 << ( s_rng() % 8 ); break;
			case 3: PutInt( d, o & ~3u, GetInt( d, ( s_rng() % ( l.end - 4 ) ) & ~3u ) ); break;
			}
		}
		if ( s_rng() % 10 == 0 )
			d.resize( s_rng() % d.size() );
		WriteFile( PathOf( NOD ), d );
		if ( StartMap() )
		{
			cLoaded++;
			UseGraph( 6 );
		}
		else
			CHECK( GraphIsEmpty() );
	}
	printf( "  %d changed files of %d nodes: %d loaded and searched, %d refused\n", count, GetInt( good, G( m_cNodes ) ), cLoaded, count - cLoaded );
}

// The disk has space again after one write that failed
static void MoreSpace( int )
{
	struct rlimit r = { RLIM_INFINITY, RLIM_INFINITY };
	setrlimit( RLIMIT_FSIZE, &r );
}

// Saving: a stop in the middle, a full disk and a name that cannot be used
static void TestSave( void )
{
	bytes_t d;
	WriteFile( PathOf( NOD ), s_plain );
	remove( PathOf( NOD ".tmp" ).c_str() );
	WorldGraph.InitGraph();
	memset( &s_BspStamp, 0, sizeof( s_BspStamp ) );
	BuildGraph( 9, 7, 5 );

	for ( int ignore = 0; ignore < 3; ignore++ )
	{
		// 5,000 bytes can be written: the process is stopped there (0), or the write fails like on a full disk (1),
		// or only one write fails (2)
		fflush( stdout );
		pid_t pid = fork();
		if ( pid == 0 )
		{
			struct rlimit r = { 5000, 5000 };
			signal( SIGXFSZ, ignore == 2 ? MoreSpace : ignore ? SIG_IGN : SIG_DFL );
			setrlimit( RLIMIT_CORE, &r );
			r.rlim_max = RLIM_INFINITY;
			setrlimit( RLIMIT_FSIZE, &r );
			_exit( WorldGraph.FSaveGraph( (char *)MAP ) ? 1 : 0 );
		}
		int status;
		waitpid( pid, &status, 0 );
		CHECK( ignore ? WIFEXITED( status ) && WEXITSTATUS( status ) == 0 : WIFSIGNALED( status ) && WTERMSIG( status ) == SIGXFSZ );
		CHECK( ReadFile( PathOf( NOD ), d ) && d == s_plain );	// the file before is untouched
		CHECK( ReadFile( PathOf( NOD ".tmp" ), d ) == !ignore );
	}
	WriteFile( PathOf( NOD ".tmp" ), bytes_t( 9000, 1 ) );		// a leftover does not disturb the next save
	CHECK( WorldGraph.FSaveGraph( (char *)MAP ) );
	CHECK( ReadFile( PathOf( NOD ), d ) && SameGraph( d, s_good ) );
	CHECK( !ReadFile( PathOf( NOD ".tmp" ), d ) );

	// the name is taken by a folder
	remove( PathOf( NOD ).c_str() );
	mkdir( PathOf( NOD ).c_str(), 0777 );
	CHECK( !WorldGraph.FSaveGraph( (char *)MAP ) );
	CHECK( s_log.find( "Couldn't write" ) != std::string::npos );
	CHECK( !ReadFile( PathOf( NOD ".tmp" ), d ) );
	rmdir( PathOf( NOD ).c_str() );
}

//---------------------------------------------------------
// Routes: writer (ComputeStaticRoutingTables), reader (NextNodeInRoute) and the check at load (FRoutesValid)
//---------------------------------------------------------
struct way_t { int from, to, info; float weight; };

// A graph of n nodes with these ways, and its routes. pSeed: route bytes that are there before the first route is stored
static void WayGraph( int n, std::vector<way_t> ways, const bytes_t *pSeed = NULL )
{
	WorldGraph.InitGraph();
	WorldGraph.AllocNodes();
	CGraph &g = WorldGraph;
	g.m_cNodes = n;
	for ( int i = 0; i < n; i++ )
	{
		CNode &node = g.m_pNodes[i];
		node.m_vecOrigin = node.m_vecOriginPeek = Vector( i % 32 * 64, i / 32 * 64, i % 5 );
		node.m_afNodeInfo = bits_NODE_LAND;
	}
	std::stable_sort( ways.begin(), ways.end(), []( const way_t &a, const way_t &b ) { return a.from < b.from; } );
	g.m_cLinks = (int)ways.size();
	g.m_pLinkPool = (CLink *)calloc( sizeof( CLink ), ways.size() + 1 );
	for ( int i = 0; i < g.m_cLinks; i++ )
	{
		CLink &l = g.m_pLinkPool[i];
		l.m_iSrcNode = ways[i].from;
		l.m_iDestNode = ways[i].to;
		l.m_afLinkInfo = ways[i].info;
		l.m_flWeight = ways[i].weight;
		if ( !g.m_pNodes[ ways[i].from ].m_cNumLinks++ )
			g.m_pNodes[ ways[i].from ].m_iFirstLink = i;
	}
	// without SortNodes, which gives linked nodes numbers close to each other: here the numbers are the test
	g.BuildLinkLookups();
	g.BuildRegionTables();
	g.m_fGraphPresent = g.m_fGraphPointersSet = TRUE;
	g.m_fRoutingComplete = FALSE;
	if ( pSeed )
	{
		g.m_nRouteInfo = (int)pSeed->size();
		g.m_pRouteInfo = (char *)calloc( 1, pSeed->size() );
		memcpy( g.m_pRouteInfo, pSeed->data(), pSeed->size() );
	}
	s_iQueueFull = 0;
	g.ComputeStaticRoutingTables();
}

// The steps from a node to all nodes, read here in one go. false: the bytes are no route
static bool ReadRoute( int from, int start, std::vector<int> &next, int *pFar = NULL )
{
	const CGraph &g = WorldGraph;
	const signed char *p = (const signed char *)g.m_pRouteInfo + start, *end = (const signed char *)g.m_pRouteInfo + g.m_nRouteInfo;
	next.clear();
	while ( (int)next.size() < g.m_cNodes )
	{
		if ( p >= end )
			return false;
		int c = *p++, link = -1;
		if ( c == -128 )
		{
			if ( end - p < 4 || p[0] != 127 || p[1] < 0 || p[1] >= g.m_pNodes[from].m_cNumLinks || p[2] < 0 || p[3] != 0 )
				return false;
			link = p[1];
			c = p[2];
			p += 3;
			if ( pFar )
				( *pFar )++;
		}
		if ( c < 0 )
		{
			for ( ; c < 0; c++ )
				next.push_back( (int)next.size() );
		}
		else
		{
			if ( p >= end )
				return false;
			int to = from + *p++;
			if ( to >= g.m_cNodes ) to -= g.m_cNodes;
			if ( to < 0 ) to += g.m_cNodes;
			next.insert( next.end(), c + 1, link >= 0 ? WorldGraph.INodeLink( from, link ) : to );
		}
	}
	return (int)next.size() == g.m_cNodes;
}

// NextNodeInRoute of version 2.4.1, with an end: -1 = past the data
static int NextNode241( int from, int dest, int start )
{
	const CGraph &g = WorldGraph;
	const signed char *p = (const signed char *)g.m_pRouteInfo + start, *end = (const signed char *)g.m_pRouteInfo + g.m_nRouteInfo;
	int left = dest + 1, next = from;
	while ( left > 0 )
	{
		if ( p >= end )
			return -1;
		signed char c = *p++;
		if ( c < 0 )
		{
			c = -c;		// -128 stays -128
			if ( left <= c ) { next = dest; left = 0; }
			else left -= c;
		}
		else
		{
			if ( p >= end )
				return -1;
			if ( left <= c + 1 )
			{
				next = from + *p;
				if ( next >= g.m_cNodes ) next -= g.m_cNodes;
				else if ( next < 0 ) next += g.m_cNodes;
				left = 0;
			}
			else left -= c + 1;
			p++;
		}
	}
	return next;
}

static bool StepFits( int step, int n )
{
	for ( int s : { step, step + n, step - n } )
		if ( s >= -128 && s <= 127 )
			return true;
	return false;
}

// Bytes of one route
static bytes_t RouteBytes( int from, int hull, int cap )
{
	const CGraph &g = WorldGraph;
	const unsigned char *p = (const unsigned char *)g.m_pRouteInfo + g.m_pNodes[from].m_pNextBestNode[hull][cap], *b = p;
	for ( int left = g.m_cNodes; left > 0; )
	{
		int c = (signed char)*p++;
		if ( c == -128 ) { c = (signed char)p[2]; p += 3; }
		if ( c < 0 ) left += c;
		else { left -= c + 1; p++; }
	}
	return bytes_t( b, p );
}

struct routes_t { int far, inside, checked; };	// far steps in the routes, routes that start inside another one, steps read

// Every step of every route against the shortest ways, searched here: it goes along a link that this hull can use, and
// what is left is the shortest way from there. "No way" stands only where there is none, or none back.
static routes_t CheckRoutes( const char *what )
{
	CGraph &g = WorldGraph;
	const int n = g.m_cNodes;
	routes_t r = { 0, 0, 0 };
	int bad = 0;
	std::vector<int> next;
	std::vector<char> begins( g.m_nRouteInfo + 1 );
	for ( int hull = 0; hull < MAX_NODE_HULLS; hull++ )
	{
		const int mask = 1 << hull;	// bits_LINK_SMALL_HULL ...
		// the same links and the same routes as for the hull before: nothing new to see
		bool same = hull > 0;
		for ( int i = 0; same && i < g.m_cLinks; i++ )
			same = !( g.m_pLinkPool[i].m_afLinkInfo & mask ) == !( g.m_pLinkPool[i].m_afLinkInfo & mask >> 1 );
		for ( int a = 0; same && a < n; a++ )
			same = !memcmp( g.m_pNodes[a].m_pNextBestNode[hull], g.m_pNodes[a].m_pNextBestNode[hull - 1], sizeof( g.m_pNodes[a].m_pNextBestNode[hull] ) );
		if ( same )
			continue;
		std::vector<float> dist( n * n, 1e30f );
		for ( int a = 0; a < n; a++ )
		{
			typedef std::pair<float, int> entry_t;
			std::priority_queue<entry_t, std::vector<entry_t>, std::greater<entry_t>> queue;
			float *d = &dist[ a * n ];
			d[a] = 0;
			queue.push( { 0, a } );
			while ( !queue.empty() )
			{
				entry_t e = queue.top();
				queue.pop();
				if ( e.first > d[ e.second ] )
					continue;
				for ( int k = 0; k < g.m_pNodes[ e.second ].m_cNumLinks; k++ )
				{
					const CLink &l = g.m_pLinkPool[ g.m_pNodes[ e.second ].m_iFirstLink + k ];
					if ( ( l.m_afLinkInfo & mask ) && e.first + l.m_flWeight < d[ l.m_iDestNode ] )
						queue.push( { d[ l.m_iDestNode ] = e.first + l.m_flWeight, l.m_iDestNode } );
				}
			}
		}
		for ( int a = 0; a < n; a++ )
		{
			std::vector<float> direct( n, 1e30f );
			for ( int k = 0; k < g.m_pNodes[a].m_cNumLinks; k++ )
			{
				const CLink &l = g.m_pLinkPool[ g.m_pNodes[a].m_iFirstLink + k ];
				if ( l.m_afLinkInfo & mask )
					direct[ l.m_iDestNode ] = l.m_flWeight;
			}
			for ( int cap = 0; cap < 2; cap++ )
			{
				const int start = g.m_pNodes[a].m_pNextBestNode[hull][cap];
				if ( !ReadRoute( a, start, next, &r.far ) )
				{
					printf( "FAIL: %s, hull %d, node %d: no route\n", what, hull, a );
					s_iFailures++;
					return r;
				}
				begins[start] = 1;
				for ( int t = 0; t < n; t++ )
				{
					const int to = next[t];
					const float left = dist[ a * n + t ];
					bool ok = a == t || to == a ? a == t ? to == a : left > 1e29f || dist[ t * n + a ] > 1e29f
						: direct[to] < 1e29f && fabs( direct[to] + dist[ to * n + t ] - left ) < 0.5f;
					// the game's reader, and the one of 2.4.1: a far step is "no way" there, everything else is the same
					if ( n <= 300 || t % 17 == a % 17 || t == n - 1 || !StepFits( to - a, n ) )
					{
						r.checked++;
						ok = ok && g.NextNodeInRoute( a, t, hull, cap ) == to
							&& NextNode241( a, t, start ) == ( StepFits( to - a, n ) || to == t && NextNode241( a, t, start ) == to ? to : a );
					}
					if ( !ok && bad++ < 5 )
						printf( "FAIL: %s, hull %d, from %d to %d: step to %d\n", what, hull, a, t, to );
				}
			}
		}
	}
	if ( bad )
	{
		printf( "FAIL: %s: %d wrong steps\n", what, bad );
		s_iFailures++;
	}
	// routes that start in the middle of another one
	for ( int a = 0; a < n; a++ )
	{
		for ( int k = 0; k < 8; k++ )
		{
			const int start = g.m_pNodes[a].m_pNextBestNode[k / 2][k % 2], size = (int)RouteBytes( a, k / 2, k % 2 ).size();
			for ( int i = 1; i < size; i++ )
				if ( begins[start + i] ) { begins[start + i] = 0; r.inside++; }
		}
	}
	return r;
}

static void SaveAndLoad( const char *what )
{
	CGraph &g = WorldGraph;
	CHECK( g.FRoutesValid() );
	CHECK( g.FSaveGraph( (char *)MAP ) );
	bytes_t routes( (unsigned char *)g.m_pRouteInfo, (unsigned char *)g.m_pRouteInfo + g.m_nRouteInfo );
	if ( !StartMap() || memcmp( WorldGraph.m_pRouteInfo, routes.data(), routes.size() ) )
	{
		printf( "FAIL: %s: the saved graph does not load: %s\n", what, s_log.c_str() );
		s_iFailures++;
	}
}

static void Both( std::vector<way_t> &w, int a, int b, int info = 15, float weight = 64 )
{
	w.push_back( { a, b, info, weight } );
	w.push_back( { b, a, info, weight } );
}

// n nodes in rows of 8, each linked to the next one and to the one in the next row, some links one way or for small
// monsters only. kind 0: numbered along the rows, with some pairs changed; kind 1: 0, n - 1, 1, n - 2 ..., so that the
// steps between neighbors have every size there is
static std::vector<way_t> Rows( int n, int kind, unsigned int seed )
{
	s_rng.seed( seed );
	std::vector<int> number( n );
	for ( int i = 0; i < n; i++ )
		number[i] = kind == 0 ? i : i % 2 ? n - 1 - i / 2 : i / 2;
	for ( int i = 0; kind == 0 && i < min( n / 40 + 1, 8 ); i++ )
		std::swap( number[ s_rng() % n ], number[ s_rng() % n ] );
	std::vector<way_t> w;
	for ( int i = 0; i < n; i++ )
	{
		for ( int d : { 1, 8 } )
		{
			if ( i + d >= n || ( n > 300 && d == 8 ) )
				continue;
			// the large ones for one hull, and above 300 nodes one long row: the writer is slow under ASan
			const int info = n > 200 ? bits_LINK_HUMAN_HULL : s_rng() % 6 ? 15 : 1 + s_rng() % 15;
			const float weight = n > 300 ? 64 : 50 + s_rng() % 40;
			w.push_back( { number[i], number[i + d], info, weight } );
			if ( s_rng() % 30 )
				w.push_back( { number[i + d], number[i], info, weight } );
		}
	}
	return w;
}

// The longest runs of one route: sequence phrases, repeat phrases with a step that fits, repeat phrases with a far step
static void Phrases( const bytes_t &r, std::vector<int> ( &runs )[3] )
{
	for ( auto &v : runs )
		v.clear();
	for ( size_t i = 0; i < r.size(); )
	{
		int c = (signed char)r[i++];
		if ( c == -128 ) { runs[2].push_back( (signed char)r[i + 2] + 1 ); i += 4; }
		else if ( c < 0 ) runs[0].push_back( -c );
		else { runs[1].push_back( c + 1 ); i++; }
	}
}

static void TestRoutes( void )
{
	int far = 0, inside = 0, checked = 0;
	char what[128];

	// the phrase alone: every step there is, for all numbers of nodes around the limits, wherever the link stands
	for ( int n : { 2, 127, 128, 129, 130, 255, 256, 257, 258, 384, 512, 942, 1024 } )
	{
		WorldGraph.InitGraph();
		WorldGraph.AllocNodes();
		CGraph &g = WorldGraph;
		g.m_cNodes = n;
		g.m_fGraphPresent = g.m_fGraphPointersSet = TRUE;
		g.m_pLinkPool = (CLink *)calloc( sizeof( CLink ), 128 );
		char route[ 16 ];
		int wrong = 0;
		for ( int from = 0; from < n; from += n > 300 ? 7 : 1 )
		{
			for ( int to = 0; to < n; to++ )
			{
				if ( to == from )
					continue;
				const int k = ( from + to ) % 128;
				g.m_pNodes[from].m_iFirstLink = 0;
				g.m_pNodes[from].m_cNumLinks = 128;
				for ( int i = 0; i < 128; i++ )
					g.m_pLinkPool[i].m_iDestNode = i == k ? to : from;
				memset( route, 0x55, sizeof( route ) );
				char *end = g.WriteRepeatPhrase( route, 1, from, to );
				const bool fits = StepFits( to - from, n );
				g.m_pRouteInfo = route;
				g.m_nRouteInfo = (int)( end - route );
				g.m_pNodes[from].m_pNextBestNode[0][0] = 0;
				wrong += end - route != ( fits ? 2 : 5 ) || g.NextNodeInRoute( from, 0, 0, 0 ) != to || NextNode241( from, 0, 0 ) != ( fits ? to : from );
				checked++;
				far += !fits;
			}
		}
		g.m_pRouteInfo = NULL;
		if ( wrong ) { printf( "FAIL: %d wrong phrases with %d nodes\n", wrong, n ); s_iFailures++; }
	}
	printf( "  %d phrases, %d with a far step\n", checked, far );
	far = checked = 0;

	// whole graphs, saved and loaded; the two largest take minutes and are left out without NODES_LARGE
	const char *pszLarge = getenv( "NODES_LARGE" );
	for ( int n : { 1, 2, 3, 127, 128, 129, 256, 257, 300, 942, 1024 } )
	{
		for ( int kind = 0; kind < ( n <= 300 || pszLarge ? 2 : 0 ); kind++ )
		{
			sprintf( what, "%d nodes, kind %d", n, kind );
			const clock_t t = clock();
			WayGraph( n, Rows( n, kind, n ) );
			CHECK( !s_iQueueFull );		// the search holds 100 nodes; the ways are the shortest only if that is enough
			SaveAndLoad( what );
			routes_t r = CheckRoutes( what );
			CHECK( n < 257 ? r.far == 0 : r.far > 0 || n == 257 );
			printf( "  %s: %d route bytes, %d far steps, %d routes inside others, %d steps read, %.1f s\n", what, WorldGraph.m_nRouteInfo, r.far, r.inside, r.checked, double( clock() - t ) / CLOCKS_PER_SEC );
			far += r.far; inside += r.inside;
		}
	}
	CHECK( far > 1000 );

	// sequences of 126 to 130: node 0 with a link to each of the next nodes. 126 and 127 stand in one phrase
	for ( int run = 126; run <= 130; run++ )
	{
		std::vector<way_t> w;
		for ( int i = 1; i < run; i++ )
			Both( w, 0, i );
		WayGraph( 300, w );
		sprintf( what, "sequence of %d", run );
		CheckRoutes( what );
		std::vector<int> runs[3];
		Phrases( RouteBytes( 0, 0, 0 ), runs );
		CHECK( runs[0].size() && runs[0][0] == ( run < 127 ? run : 127 ) );
		SaveAndLoad( what );
	}

	// repeats of 126 to 129 in one direction, the step fits (hub 160) or is far (hub 285), at the front of the route and
	// at its end: node 135, linked to the hub, and behind the hub a chain of as many nodes
	for ( int hub : { 160, 285 } )
	{
		for ( int run = 126; run <= 129; run++ )
		{
			for ( int first : { 0, 420 - run } )
			{
				if ( hub == 160 && ( first || run < 127 ) )
					continue;
				std::vector<way_t> w;
				Both( w, 135, hub );
				for ( int i = 0; i < run; i++ )
					Both( w, i ? first + i - 1 : hub, first + i );
				WayGraph( 420, w );
				sprintf( what, "repeat of %d from %d, hub %d", run, first, hub );
				CheckRoutes( what );
				SaveAndLoad( what );
				bytes_t b = RouteBytes( 135, 0, 0 );
				std::vector<int> runs[3];
				Phrases( b, runs );
				const std::vector<int> &v = runs[ hub == 285 ? 2 : 1 ];
				const std::vector<int> expect = run <= 127 ? std::vector<int>{ run } : std::vector<int>{ 127, run - 127 };
				if ( hub == 285 )
				{
					CHECK( v == expect );
					CHECK( ( b.size() > 5 && b[ b.size() - 5 ] == 128 && b[ b.size() - 4 ] == 127 ) == ( first > 0 ) );	// the last phrase of the route
				}
				else
					CHECK( v.size() > 1 );
			}
		}
	}

	// a far step over the link number 126, 127 and 128 of a node: 127 is the last that a route can name (the game stops
	// at 127 links), over a farther one there is "no way" and not a step to another node
	for ( int link = 126; link <= 128; link++ )
	{
		std::vector<way_t> w;
		for ( int i = 1; i <= link; i++ )
			Both( w, 0, i, bits_LINK_SMALL_HULL );
		Both( w, 0, 160, bits_LINK_HUMAN_HULL );
		Both( w, 160, 161, bits_LINK_HUMAN_HULL );
		WayGraph( 320, w );
		CHECK( WorldGraph.m_pNodes[0].m_cNumLinks == link + 1 && WorldGraph.INodeLink( 0, link ) == 160 );
		CHECK( WorldGraph.NextNodeInRoute( 0, 160, NODE_HUMAN_HULL, 0 ) == ( link <= 127 ? 160 : 0 ) );
		CHECK( WorldGraph.NextNodeInRoute( 0, 161, NODE_HUMAN_HULL, 0 ) == ( link <= 127 ? 160 : 0 ) );
		sprintf( what, "far step over link %d", link );
		if ( link <= 127 )
			CheckRoutes( what );
		SaveAndLoad( what );
	}

	// the far step as the very last phrase of all routes: only fliers can go straight from 298 to 150
	{
		std::vector<way_t> w;
		Both( w, 298, 297, 7 );
		Both( w, 297, 150, 7 );
		Both( w, 298, 150, 8 );
		Both( w, 297, 298, 8 );
		Both( w, 150, 299 );
		WayGraph( 300, w );
		const CGraph &g = WorldGraph;
		const unsigned char *end = (const unsigned char *)g.m_pRouteInfo + g.m_nRouteInfo;
		CHECK( end[-5] == 128 && end[-4] == 127 && end[-2] == 0 && end[-1] == 0 );
		CheckRoutes( "far step at the end of the data" );
		SaveAndLoad( "far step at the end of the data" );
	}

	// a route may start anywhere in the bytes of others, also inside the phrase of a far step: the bytes from there on
	// are the ones it needs. Here the store finds each route behind the first one, two or three bytes of such a phrase
	{
		const std::vector<way_t> w = Rows( 300, 1, 3 );
		WayGraph( 300, w );
		std::vector<bytes_t> routes;
		for ( int i = 0; i < 300; i++ )
			routes.push_back( RouteBytes( i, NODE_HUMAN_HULL, 0 ) );
		for ( int cut = 1; cut <= 3; cut++ )
		{
			const unsigned char begin[3] = { 128, 127, 1 };
			bytes_t seed;
			std::vector<int> at;
			for ( const bytes_t &r : routes )
			{
				seed.insert( seed.end(), begin, begin + cut );
				at.push_back( (int)seed.size() );
				seed.insert( seed.end(), r.begin(), r.end() );
			}
			seed.insert( seed.end(), 8, 0 );
			WayGraph( 300, w, &seed );
			int same = 0;
			for ( int i = 0; i < 300; i++ )
				same += WorldGraph.m_pNodes[i].m_pNextBestNode[ NODE_HUMAN_HULL ][0] == at[i];
			CHECK( same > 290 );
			sprintf( what, "routes that start %d bytes into a far step", cut );
			CHECK( CheckRoutes( what ).far > 100 );
			SaveAndLoad( what );
		}
	}
	printf( "routes done\n" );
}

static int RouteStart( const bytes_t &d, const layout_t &l, int node, int k )
{
	return GetInt( d, l.nodes + node * sizeof( CNode ) + offsetof( CNode, m_pNextBestNode ) + k * 4 );
}

// What the check at load refuses: routes of older versions with wrong steps, and changed ones
static void TestBadRoutes( void )
{
	bytes_t good, d;
	s_iCompare = -1;
	memset( &s_BspStamp, 0, sizeof( s_BspStamp ) );
	std::vector<way_t> w;
	Both( w, 0, 150 );	// far: 150 is more than 127, and 150 - 300 less than -128
	Both( w, 150, 151 );
	Both( w, 0, 5 );
	Both( w, 5, 6 );
	Both( w, 0, 100 );
	WayGraph( 300, w );
	CHECK( WorldGraph.FSaveGraph( (char *)MAP ) );
	CHECK( ReadFile( PathOf( NOD ), good ) && StartMap() );
	const layout_t l = Layout( good );
	const size_t r = l.route + RouteStart( good, l, 0, 0 );
	size_t f = r;
	while ( good[f] != 128 )
		f++;
	// 0 - 4: itself, which is also "no way"; 5 and 6: to 5; 7 - 99: no way; 100: linked; 101 - 149: no way; 150 and 151:
	// to 150, far
	const unsigned char expect[] = { 4, 0, 1, 5, 92, 0, 255, 48, 0, 128, 127, 0, 1, 0 };
	CHECK( !memcmp( &good[r], expect, sizeof( expect ) ) );
	CHECK( f == r + 9 );

	const struct { const char *what; int offset, value; } bad[] = {
		{ "second byte of a far step", 10, 126 }, { "second byte of a far step", 10, 255 },
		{ "link that the node does not have", 11, 3 }, { "link that the node does not have", 11, 127 }, { "link below 0", 11, 255 },
		{ "count of a far step below 0", 12, 255 }, { "count of a far step below 0", 12, 128 }, { "step of a far step", 13, 1 },
		{ "far step for too many nodes", 12, 127 }, { "far step for one more node", 12, 2 },
		{ "sequence over a node without a link", 6, 254 }, { "sequence over a node without a link", 6, 129 }, { "sequence of 128", 6, 128 },
		{ "step to a node without a link", 1, 1 }, { "step to a node without a link", 3, 6 }, { "step round the end", 8, 255 },
		{ "one node more", 0, 5 }, { "one node less", 0, 3 } };
	for ( const auto &b : bad )
	{
		d = good;
		d[r + b.offset] = b.value;
		WriteFile( PathOf( NOD ), d );
		if ( StartMap() || !GraphIsEmpty() || s_log.find( "bad route" ) == std::string::npos )
		{
			printf( "FAIL: %s is not refused\n", b.what );
			s_iFailures++;
		}
	}

	// each byte of the routes with other values: refused, or each step is the node or a linked one, and the routes end
	int cLoaded = 0, cRefused = 0;
	for ( size_t o = l.route; o < l.hash; o++ )
	{
		for ( int v : { 0, 1, 2, 5, 126, 127, 128, 129, 254, 255, good[o] ^ 1, good[o] + 1 } )
		{
			d = good;
			d[o] = (unsigned char)v;
			WriteFile( PathOf( NOD ), d );
			if ( !StartMap() )
			{
				cRefused++;
				CHECK( GraphIsEmpty() );
				continue;
			}
			cLoaded++;
			CHECK( WorldGraph.FSetGraphPointers() );
			for ( int a : { 0, 5, 6, 150, 151, 299 } )
			{
				std::vector<int> next;
				for ( int k = 0; k < 8; k++ )
				{
					CHECK( ReadRoute( a, WorldGraph.m_pNodes[a].m_pNextBestNode[k / 2][k % 2], next ) );
					for ( int t : next )
					{
						bool ok = t == a;
						for ( int i = 0; i < WorldGraph.m_pNodes[a].m_cNumLinks; i++ )
							ok = ok || WorldGraph.INodeLink( a, i ) == t;
						if ( !ok ) { printf( "FAIL: byte %d = %d loads with a step from %d to %d\n", (int)( o - l.route ), v, a, t ); s_iFailures++; break; }
					}
				}
			}
		}
	}
	CHECK( cRefused > 100 );
	printf( "  changed route bytes: %d refused, %d loaded without a wrong step\n", cRefused, cLoaded );

	// what 2.4.1 wrote for a far step, the count without the step: refused, built and saved once, loaded after that
	d = good;
	d.erase( d.begin() + r + 13 );
	d.erase( d.begin() + r + 9, d.begin() + r + 12 );
	d.insert( d.begin() + l.hash - 4, 4, 0 );
	WriteFile( PathOf( NOD ), d );
	CHECK( !StartMap() && GraphIsEmpty() );
	WayGraph( 300, w );
	CHECK( WorldGraph.FSaveGraph( (char *)MAP ) );
	CHECK( StartMap() );
	CheckRoutes( "built again" );

	// routes in memory do not go through the check (a graph that was just built): the search stays inside the graph
	for ( int i = 0; i < 3000; i++ )
	{
		s_rng.seed( i );
		CGraph &g = WorldGraph;
		for ( int k = 0; k < g.m_nRouteInfo; k++ )
			g.m_pRouteInfo[k] = s_rng() % 3 ? "\x80\x7f\x00\x01\xff"[ s_rng() % 5 ] : (char)s_rng();
		for ( int k = 0; k < 20; k++ )
		{
			int from = k % 2 ? 0 : s_rng() % g.m_cNodes, next = g.NextNodeInRoute( from, s_rng() % g.m_cNodes, s_rng() % 4, s_rng() % 2 );
			CHECK( next >= 0 && next < g.m_cNodes );
		}
	}
	printf( "bad routes done\n" );
}

// .nod files of real maps, without and with a stamp
static void TestRealFile( const char *path )
{
	bytes_t d;
	if ( !ReadFile( path, d ) )
	{
		printf( "FAIL: cannot read %s\n", path );
		s_iFailures++;
		return;
	}
	s_iCompare = -1;
	s_rng.seed( 7 );
	NOD_STAMP stamp;
	if ( FReadNodStamp( d.data(), (int)d.size(), &stamp ) )
		d.resize( d.size() - sizeof( stamp ) );
	for ( int i = 0; i < 2; i++ )
	{
		if ( i == 1 )
			d.insert( d.end(), s_good.end() - 16, s_good.end() );
		WriteFile( PathOf( NOD ), d );
		if ( !StartMap() || s_log.find( "WARNING" ) != std::string::npos )
		{
			printf( "FAIL: %s does not load: %s\n", path, s_log.c_str() );
			s_iFailures++;
			return;
		}
		UseGraph( WorldGraph.m_cNodes <= 150 ? 0 : 60 );
	}
}

int main( int argc, char **argv )
{
	setvbuf( stdout, NULL, _IOLBF, 0 );
	if ( argc < 3 )
		return 2;
	s_root = argv[1];
	SetupEngine();
	mkdir( PathOf( "maps" ).c_str(), 0777 );
	mkdir( PathOf( "maps/graphs" ).c_str(), 0777 );
	for ( const char *folder : { "addon", "addon/maps", "addon/maps/graphs", "downloads", "downloads/maps", "downloads/maps/graphs" } )
		mkdir( PathOf( folder ).c_str(), 0777 );
	s_bTraceHits = true;
	CHECK( sizeof( void * ) == 4 && sizeof( CGraph ) == 8396 && sizeof( CNode ) == 88 && sizeof( CLink ) == 24 && sizeof( DIST_INFO ) == 16 );

	alarm( s_iTimeLimit );
	TestStamp();	printf( "stamp done\n" );
	TestRules();	printf( "rules done\n" );
	TestFolders();	printf( "folders done\n" );
	TestCutOff();	printf( "cut-off files done\n" );
	TestHostile();	printf( "hostile files done\n" );
	TestSave();		printf( "saving done\n" );
	TestRoutes();
	TestBadRoutes();
	WriteFile( PathOf( BSP ), s_bsp );
	TestMutations( s_good, atoi( argv[2] ) );
	// more nodes than a step in a route can reach (127), so that the steps go round the end of the list
	WorldGraph.InitGraph();
	memset( &s_BspStamp, 0, sizeof( s_BspStamp ) );
	BuildGraph( 20, 15, 6 );
	CHECK( WorldGraph.FSaveGraph( (char *)MAP ) );
	bytes_t large;
	CHECK( ReadFile( PathOf( NOD ), large ) );
	CHECK( StartMap() );
	UseGraph( 0 );
	TestMutations( large, atoi( argv[2] ) );
	for ( int i = 3; i < argc; i++ )
		TestRealFile( argv[i] );
	printf( "%d real .nod files\n", argc - 3 );
	WorldGraph.InitGraph();
	CHECK( s_iOpenFiles == 0 );

	if ( s_iFailures )
	{
		printf( "nodes: %d FAILED\n", s_iFailures );
		return 1;
	}
	printf( "nodes: OK\n" );
	return 0;
}
