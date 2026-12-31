// env_static: the props of the "StaticProp" message (src/game_shared/static_props_shared.h), written by the server and
// read by the client: every field comes back as it was, a message that is cut off is refused and nothing is read
// behind its end, a message holds as many props as fit, each with the zones that differ from the prop before it. Built
// with AddressSanitizer / UBSan by run_test.sh.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include "static_props_shared.h"
#include "../../src/cl_dll/static_prop_preload.h"

static int s_iFailed = 0;
#define CHECK( x )	do { if ( !( x ) ) { printf( "FAILED %s:%d: %s\n", __FILE__, __LINE__, #x ); s_iFailed++; } } while ( 0 )

static int Pick( int lo, int hi ) { return lo + (int)( ( (unsigned int)rand() * 32768u + (unsigned int)rand() ) % (unsigned int)( hi - lo + 1 ) ); }
// often one of the ends
static int Value( int lo, int hi ) { const int k = rand() % 6; return k == 0 ? lo : k == 1 ? hi : Pick( lo, hi ); }
static int Some( int lo, int hi ) { return rand() % 2 ? 0 : Value( lo, hi ); }
static int Number( void ) { static const int s[] = { -1, 0, 1, 253, 254, 255, 256, 257, 1023 }; return s[ rand() % 9 ]; }

static static_zones_t None( void )
{
	static_zones_t z;
	z.Clear();
	return z;
}

// no zones, a few, ids that lie close together, all; often those of the prop before with a few changes
static static_zones_t Zones( const static_zones_t &before )
{
	static_zones_t z = None();
	switch ( rand() % 6 )
	{
	case 0:
		break;
	case 1:
		for ( int i = rand() % 4; i >= 0; i-- )
			z.Add( Value( 0, STATICPROP_MAX_ZONES - 1 ) );
		break;
	case 2:
		for ( int first = Pick( 0, STATICPROP_MAX_ZONES - 1 ), i = first; i < STATICPROP_MAX_ZONES && i < first + 64; i++ )
		{
			if ( rand() % 4 )
				z.Add( i );
		}
		break;
	case 3:
		for ( int i = 0; i < STATICPROP_MAX_ZONES; i++ )
			z.Add( i );
		break;
	default:
		z = before;
		for ( int i = rand() % 3; i > 0; i-- )
			z.Add( Pick( 0, STATICPROP_MAX_ZONES - 1 ) );
	}
	return z;
}

static static_prop_msg_t Random( const static_zones_t &before )
{
	static_prop_msg_t p;
	memset( &p, 0, sizeof( p ) );
	p.id = Value( 0, STATICPROP_MAX_PROPS - 1 );
	p.model = Value( 0, STATICPROP_MAX_MODELS - 1 );
	p.visible = rand() % 2;
	p.sky = rand() % 2;
	const int angles = rand() % 3;	// none, yaw, all
	const bool render = rand() % 2;
	for ( int i = 0; i < 3; i++ )
	{
		p.origin[i] = Value( -0x800000, 0x7fffff );
		p.angles[i] = angles == 2 || ( angles == 1 && i == 1 ) ? Value( 0, 255 ) : 0;
	}
	for ( int i = 0; i < 6; i++ )
		p.render[i] = render ? Some( 0, 255 ) : 0;
	p.body = Some( 0, 255 );
	p.skin = Some( 0, 255 );
	p.sequence = Some( 0, 32767 );
	p.framerate = rand() % 2 ? STATICPROP_ONE : Some( -32768, 32767 );
	p.scale = rand() % 2 ? STATICPROP_ONE : Some( 0, 32767 );
	p.light = Number();
	p.zones = Zones( before );
	p.fade = Some( 0, 1000000 );
	return p;
}

static bool Same( const static_prop_msg_t &a, const static_prop_msg_t &b )
{
	return a.id == b.id && a.model == b.model && a.visible == b.visible && a.sky == b.sky && !memcmp( a.origin, b.origin, sizeof( a.origin ) ) &&
		!memcmp( a.angles, b.angles, sizeof( a.angles ) ) && !memcmp( a.render, b.render, sizeof( a.render ) ) && a.body == b.body &&
		a.skin == b.skin && a.sequence == b.sequence && a.framerate == b.framerate && a.scale == b.scale && a.light == b.light &&
		!memcmp( &a.zones, &b.zones, sizeof( a.zones ) ) && a.fade == b.fade;
}

// what the fields of a prop take in the message
static int Size( const static_prop_msg_t &p, const static_zones_t &before )
{
	int n = 13;
	n += p.angles[0] || p.angles[2] ? 3 : p.angles[1] ? 1 : 0;
	bool render = false;
	for ( int i = 0; i < 6; i++ )
		render |= p.render[i] != 0;
	n += ( render ? 6 : 0 ) + ( p.body ? 1 : 0 ) + ( p.skin ? 1 : 0 ) + ( p.sequence ? 2 : 0 );
	n += ( p.framerate != 256 ? 2 : 0 ) + ( p.scale != 256 ? 2 : 0 );
	n += ( p.light < 0 ? 0 : p.light < 255 ? 1 : 3 ) + ( p.fade ? 3 : 0 );
	int zones = 0;
	for ( int i = 0; i < STATICPROP_MAX_ZONES; i += 8 )
	{
		int differ = 0;
		for ( int k = i; k < i + 8; k++ )
			differ |= p.zones.Has( k ) != before.Has( k );
		zones += differ;
	}
	return n + ( zones ? 4 + zones : 0 );
}

// the bytes on the heap, so that a read behind them is seen
static int Unpack( const unsigned char *data, int size, const static_zones_t &before, static_prop_msg_t *out )
{
	std::vector<unsigned char> copy( data, data + size );
	out->zones = before;
	return StaticProp_Unpack( copy.data(), size, out );
}

static void TestZones( void )
{
	static_zones_t a = None(), b = None();
	CHECK( a.Empty() && !a.Meets( b ) );
	a.Add( 0 );
	a.Add( 31 );
	a.Add( 32 );
	a.Add( 255 );
	CHECK( !a.Empty() && a.Has( 0 ) && a.Has( 31 ) && a.Has( 32 ) && a.Has( 255 ) && !a.Has( 1 ) && !a.Has( 254 ) );
	CHECK( !a.Meets( b ) && !b.Meets( a ) );
	b.Add( 1 );
	b.Add( 33 );
	b.Add( 254 );
	CHECK( !a.Meets( b ) );
	b.Add( 255 );
	CHECK( a.Meets( b ) && b.Meets( a ) );
}

static void TestBytes( void )
{
	// a lamp post: only turned, with a body and a list of zones
	static_prop_msg_t p, q;
	memset( &p, 0, sizeof( p ) );
	p.id = 0x305;
	p.model = 7;
	p.visible = true;
	p.origin[0] = 0x012345;
	p.origin[1] = -1;
	p.origin[2] = -0x800000;
	p.angles[1] = 64;
	p.body = 3;
	p.framerate = p.scale = 256;
	p.light = -1;
	p.zones.Add( 9 );
	p.zones.Add( 16 );
	p.zones.Add( 250 );
	static const unsigned char bytes[] = { 0x05, 0x97, 0x20, 7, 0x45, 0x23, 0x01, 0xff, 0xff, 0xff, 0x00, 0x00, 0x80, 64, 3,
		0x06, 0x00, 0x00, 0x80, 0x02, 0x01, 0x04 };
	unsigned char data[ STATICPROP_PROP_MAX_BYTES ];
	CHECK( StaticProp_Pack( p, None(), data ) == (int)sizeof( bytes ) );
	CHECK( !memcmp( data, bytes, sizeof( bytes ) ) );
	CHECK( Unpack( bytes, sizeof( bytes ), None(), &q ) == (int)sizeof( bytes ) && Same( p, q ) );

	// the next one stands in the same zones, but not in 16: one byte of the set
	const static_zones_t before = p.zones;
	p.zones = None();
	p.zones.Add( 9 );
	p.zones.Add( 250 );
	CHECK( StaticProp_Pack( p, before, data ) == 20 && data[15] == 0x04 && data[19] == 0x01 );
	CHECK( Unpack( data, 20, before, &q ) == 20 && Same( p, q ) );
	CHECK( StaticProp_Pack( p, p.zones, data ) == 15 );	// the same ones: nothing
	CHECK( Unpack( data, 15, p.zones, &q ) == 15 && Same( p, q ) );
	p.zones = None();	// none any more: those of the prop before
	CHECK( StaticProp_Pack( p, before, data ) == 22 && Unpack( data, 22, before, &q ) == 22 && Same( p, q ) );
}

static void TestProps( void )
{
	int largest = 0;
	for ( int i = 0; i < 200000; i++ )
	{
		const static_zones_t before = Zones( None() );
		const static_prop_msg_t p = Random( before );
		unsigned char data[ STATICPROP_PROP_MAX_BYTES ];
		const int size = StaticProp_Pack( p, before, data );
		CHECK( size == Size( p, before ) && size <= STATICPROP_PROP_MAX_BYTES );
		largest = size > largest ? size : largest;
		static_prop_msg_t q;
		memset( &q, 0x55, sizeof( q ) );
		CHECK( Unpack( data, size, before, &q ) == size && Same( p, q ) );
		if ( i < 2000 )
		{
			for ( int cut = 0; cut < size; cut++ )
				CHECK( Unpack( data, cut, before, &q ) == 0 );
		}
	}
	CHECK( largest == STATICPROP_PROP_MAX_BYTES );	// with everything
}

// random bytes: no field out of its range
static void TestGarbage( void )
{
	for ( int i = 0; i < 200000; i++ )
	{
		unsigned char data[ STATICPROP_PROP_MAX_BYTES ];
		const int size = rand() % ( STATICPROP_PROP_MAX_BYTES + 1 );
		for ( int k = 0; k < size; k++ )
			data[k] = (unsigned char)rand();
		static_prop_msg_t p;
		const int used = Unpack( data, size, None(), &p );
		CHECK( used >= 0 && used <= size );
		CHECK( p.id >= 0 && p.id < STATICPROP_MAX_PROPS && p.model >= 0 && p.model < STATICPROP_MAX_MODELS );
		CHECK( p.light >= -1 && p.light < 65536 );
	}
}

// the props of one message, as the server fills it and the client reads it
static void TestMessage( void )
{
	for ( int i = 0; i < 2000; i++ )
	{
		std::vector<static_prop_msg_t> sent;
		unsigned char message[ STATICPROP_MAX_MESSAGE ];
		int size = 1;
		message[0] = STATICPROP_PROP;
		static_zones_t zones = None();
		while ( true )
		{
			const static_prop_msg_t p = Random( zones );
			unsigned char data[ STATICPROP_PROP_MAX_BYTES ];
			const int n = StaticProp_Pack( p, zones, data );
			if ( size + n > STATICPROP_MAX_MESSAGE )
				break;
			memcpy( message + size, data, n );
			size += n;
			zones = p.zones;
			sent.push_back( p );
		}
		size_t got = 0;
		static_prop_msg_t q;
		int n, at = 1;
		zones = None();
		for ( ; at < size && ( n = Unpack( message + at, size - at, zones, &q ) ) > 0; at += n, got++ )
		{
			CHECK( got < sent.size() && Same( sent[got], q ) );
			zones = q.zones;
		}
		CHECK( got == sent.size() && at == size && got >= 2 );
	}
}

static void TestPreload()
{
	char paths[2][64];
	const char *text = R"(
	{ "classname" "env_model" "model" "models/skip.mdl" }
	{ "model" "models/a.mdl" "classname" "env_static" }
	{ "classname" "env_static" "model" "models/a.mdl" }
	{ "classname" "env_static" "model" "models/../bad.mdl" }
	{ "classname" "env_static" "model" "models/12345678901234567890123456789012345678901234567890123456789.mdl" }
	{ "classname" "env_static" "model" "models/test/b-2.mdl" }
	{ "classname" "env_static" "model" "models/c.mdl" }
	)";
	CHECK( prop_preload::Collect( text, paths, 3 ) == 1 );
	CHECK( prop_preload::Collect( text, paths, 1024 ) == 2 );
	CHECK( !strcmp( paths[0], "models/a.mdl" ) && !strcmp( paths[1], "models/test/b-2.mdl" ) );
	CHECK( !prop_preload::ModelPath( "models//a.mdl" ) );
	CHECK( !prop_preload::ModelPath( "models/b.wav" ) );
	CHECK( !prop_preload::ModelPath( "/models/b.mdl" ) );
	CHECK( !prop_preload::ModelPath( "models/editor/a.mdl" ) );
	char copy[1024];
	for ( size_t i = 0; i <= strlen( text ); ++i )
	{
		memcpy( copy, text, i );
		copy[i] = 0;
		int count = prop_preload::Collect( copy, paths, 1024 );
		CHECK( count >= 0 && count <= 2 );
	}
}

int main( void )
{
	srand( 12345 );
	TestPreload();
	TestZones();
	TestBytes();
	TestProps();
	TestGarbage();
	TestMessage();
	printf( s_iFailed ? "static_props_message: %d FAILED\n" : "static_props_message: all passed\n", s_iFailed );
	return s_iFailed ? 1 : 0;
}
