// env_static baked vertex light: the maps/<map>.vlt reader (src/cl_dll/static_props_light_file.cpp) with valid,
// truncated, mismatching and hostile files. Built with AddressSanitizer / UBSan by run_test.sh.
#include "static_props_light_file.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

static int s_iFailed;
#define CHECK( c ) do { if ( !( c ) ) { printf( "FAIL %s:%d %s\n", __FILE__, __LINE__, #c ); s_iFailed++; } } while ( 0 )

static void Put32( std::vector<unsigned char> &v, unsigned int x ) { for ( int k = 0; k < 4; k++ ) v.push_back( ( x >> ( 8 * k ) ) & 0xFF ); }
static void Put16( std::vector<unsigned char> &v, int x ) { v.push_back( x & 0xFF ); v.push_back( ( x >> 8 ) & 0xFF ); }
static void PutF( std::vector<unsigned char> &v, float f ) { unsigned int b; memcpy( &b, &f, 4 ); Put32( v, b ); }

static std::vector<unsigned char> File( unsigned int crc, int size, int props, int entries )
{
	std::vector<unsigned char> v = { 'S', 'V', 'L', 'T' };
	Put32( v, 1 ); Put32( v, crc ); Put32( v, (unsigned int)size ); Put32( v, (unsigned int)props );
	for ( int i = 0; i < props; i++ )
	{
		const char *name = "models/apache.mdl";
		Put16( v, i );
		v.push_back( (unsigned char)strlen( name ) );
		v.insert( v.end(), name, name + strlen( name ) );
		PutF( v, 1.5f * i ); PutF( v, 760.0f ); PutF( v, 172.0f );
		Put16( v, 0 );
		Put32( v, (unsigned int)entries );
		for ( int e = 0; e < entries * 3; e++ )
			v.push_back( (unsigned char)( e + i ) );
	}
	return v;
}

// every record a parse returns lies inside the data
static void CheckInside( const unsigned char *data, int len, const vlt_record_t *r, int n )
{
	for ( int i = 0; i < n; i++ )
	{
		CHECK( r[i].entries >= 0 );
		CHECK( r[i].rgb >= data && r[i].rgb + 3 * (size_t)r[i].entries <= data + len );
		CHECK( strlen( r[i].model ) < sizeof( r[i].model ) );
	}
}

static std::vector<unsigned char> ReadAll( const char *path )
{
	std::vector<unsigned char> v;
	FILE *fp = fopen( path, "rb" );
	if ( !fp )
		return v;
	unsigned char buf[65536];
	size_t n;
	while ( ( n = fread( buf, 1, sizeof( buf ), fp ) ) > 0 )
		v.insert( v.end(), buf, buf + n );
	fclose( fp );
	return v;
}

int main( int argc, char **argv )
{
	static vlt_record_t recs[ 1024 ];
	int status;

	// zlib.crc32( b"123456789" ) = 0xCBF43926
	CHECK( VLT_Crc32( (const unsigned char *)"123456789", 9 ) == 0xCBF43926u );

	std::vector<unsigned char> f = File( 0x12345678u, 1000, 3, 50 );
	int n = VLT_Parse( f.data(), (int)f.size(), 0x12345678u, 1000, recs, 1024, &status );
	CHECK( status == VLT_OK && n == 3 );
	CHECK( n == 3 && recs[2].id == 2 && recs[2].entries == 50 && !strcmp( recs[2].model, "models/apache.mdl" ) );
	CHECK( n == 3 && recs[2].origin[0] == 3.0f && recs[2].rgb[0] == 2 );
	CheckInside( f.data(), (int)f.size(), recs, n );

	// another build of the map, a bad header, a cap on records
	VLT_Parse( f.data(), (int)f.size(), 0x12345679u, 1000, recs, 1024, &status );
	CHECK( status == VLT_OTHER_MAP );
	VLT_Parse( f.data(), (int)f.size(), 0x12345678u, 1001, recs, 1024, &status );
	CHECK( status == VLT_OTHER_MAP );
	std::vector<unsigned char> g = f; g[4] = 2;
	CHECK( VLT_Parse( g.data(), (int)g.size(), 0x12345678u, 1000, recs, 1024, &status ) == 0 && status == VLT_BAD_HEADER );
	CHECK( VLT_Parse( f.data(), (int)f.size(), 0x12345678u, 1000, recs, 2, &status ) == 2 );
	CHECK( VLT_Parse( NULL, 0, 0, 0, recs, 1024, &status ) == 0 && status == VLT_BAD_HEADER );

	// every truncation, each in a buffer of exactly that size (ASan sees a read past it)
	for ( size_t cut = 0; cut <= f.size(); cut++ )
	{
		unsigned char *p = (unsigned char *)malloc( cut ? cut : 1 );
		memcpy( p, f.data(), cut );
		int m = VLT_Parse( p, (int)cut, 0x12345678u, 1000, recs, 1024, &status );
		CHECK( m >= 0 && m <= 3 );
		CheckInside( p, (int)cut, recs, m );
		free( p );
	}

	// hostile counts: a huge prop count, entries past the end, negative entries, a name length over 63
	{
		std::vector<unsigned char> h = File( 1, 1, 1, 4 );
		h[16] = h[17] = h[18] = h[19] = 0xFF;
		CHECK( VLT_Parse( h.data(), (int)h.size(), 1, 1, recs, 1024, &status ) == 1 );
		std::vector<unsigned char> e = File( 1, 1, 1, 4 );
		size_t entriesAt = 20 + 3 + strlen( "models/apache.mdl" ) + 14;
		e[entriesAt] = 0xFF; e[entriesAt + 1] = 0xFF; e[entriesAt + 2] = 0xFF; e[entriesAt + 3] = 0x7F;
		CHECK( VLT_Parse( e.data(), (int)e.size(), 1, 1, recs, 1024, &status ) == 0 );
		e[entriesAt + 3] = 0xFF;	// -1 as an int
		CHECK( VLT_Parse( e.data(), (int)e.size(), 1, 1, recs, 1024, &status ) == 0 );
		std::vector<unsigned char> l = File( 1, 1, 1, 4 );
		l[22] = 200;
		CHECK( VLT_Parse( l.data(), (int)l.size(), 1, 1, recs, 1024, &status ) == 0 );
	}

	// random bytes after a valid header, fixed seed
	srand( 1234 );
	for ( int iter = 0; iter < 20000; iter++ )
	{
		std::vector<unsigned char> r = File( 7, 7, 2, 10 );
		int flips = 1 + rand() % 8;
		for ( int k = 0; k < flips; k++ )
			r[ 16 + rand() % ( r.size() - 16 ) ] = (unsigned char)rand();
		size_t cut = 16 + rand() % ( r.size() - 15 );
		unsigned char *p = (unsigned char *)malloc( cut );
		memcpy( p, r.data(), cut );
		int m = VLT_Parse( p, (int)cut, 7, 7, recs, 1024, &status );
		CheckInside( p, (int)cut, recs, m );
		free( p );
	}

	// a file the bake tool wrote, against its map (run_test.sh <map.bsp> <gamedir>...)
	if ( argc >= 3 )
	{
		std::vector<unsigned char> vlt = ReadAll( argv[1] ), bsp = ReadAll( argv[2] );
		CHECK( !vlt.empty() && !bsp.empty() );
		int m = VLT_Parse( vlt.data(), (int)vlt.size(), VLT_Crc32( bsp.data(), (int)bsp.size() ), (int)bsp.size(), recs, 1024, &status );
		CHECK( status == VLT_OK && m > 0 );
		CheckInside( vlt.data(), (int)vlt.size(), recs, m );
		printf( "%s: %d props read\n", argv[1], m );
	}

	printf( s_iFailed ? "static_props_light: %d FAILED\n" : "static_props_light: all passed\n", s_iFailed );
	return s_iFailed ? 1 : 0;
}
