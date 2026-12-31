// "facepitch" and "faceyaw" in a .aur script (docs/AURORA.md "The type keys"): the corners a particle is drawn with, with the
// particle editor's engine shim (tools/aurora-editor/core/shim.cpp). The picture must face the script's direction from every
// view, spin in its own plane, and turn with the emitter as the spray does; without the two keys it faces the viewer.

#include <stdio.h>
#include <string.h>
#include <math.h>
#include <string>
#include <vector>

#include "hud.h"
#include "cl_util.h"
#include "cl_entity.h"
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
float *ae_quads( void );
int ae_quad_floats( void );
const char *ae_log( void );
void ae_log_clear( void );
}

enum { MSG_ON = 1, MSG_FOLLOW = 8, MSG_VOLUME = 16 };
enum { P_TIME = 0, P_CAM_X = 1, P_CAM_PITCH = 4, P_CAM_YAW = 5, P_TARGET_VISIBLE = 34, P_TARGET_X = 35, P_TARGET_PITCH = 38,
	P_TARGET_YAW = 39, P_TARGET_ROLL = 40, P_TARGET_STUDIO = 54 };	// shim.cpp

static int s_failures = 0;
#define CHECK( cond, ... ) do { char szWhat[512]; snprintf( szWhat, sizeof( szWhat ), __VA_ARGS__ ); \
	if ( !( cond ) ) { printf( "FAIL %s (%s:%d)\n", szWhat, __FILE__, __LINE__ ); s_failures++; } \
	else printf( "ok   %s\n", szWhat ); } while ( 0 )

static float s_flTime = 100;

static void Reset( void )
{
	Aurora_VidInit();
	ae_init( 7 );
	ae_sprite_add( "sprites/test.spr", 1 );
	ae_sprite_add( "sprites/over.spr", 1 );
	g_ParticleSystems.m_bHasSkyPass = false;
	s_flTime += 10;
	float *p = ae_params();
	p[P_TIME] = s_flTime;
	p[P_CAM_X] = -200;
	p[P_CAM_X + 1] = p[P_CAM_X + 2] = p[P_CAM_PITCH] = p[P_CAM_YAW] = 0;
	p[P_TARGET_VISIBLE] = p[P_TARGET_STUDIO] = 0;
	for ( int i = 0; i < 6; i++ )
		p[P_TARGET_X + i] = 0;
	ae_frame();
	ae_log_clear();
}

static int Frame( float dt )
{
	s_flTime += dt;
	ae_params()[P_TIME] = s_flTime;
	return ae_frame();
}

static Vector Unit( const Vector &v )
{
	const float fl = v.Length();
	return fl > 0 ? v * ( 1 / fl ) : v;
}

static Vector Cross( const Vector &a, const Vector &b )
{
	return Vector( a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x );
}

struct Quad
{
	Vector c[4];		// the picture's upper left, upper right, lower right and lower left corner
	Vector middle, right, up, front;

	explicit Quad( int i )
	{
		const float *q = ae_quads() + i * ae_quad_floats();
		for ( int j = 0; j < 4; j++ )
		{
			const float *v = q + j * 5;
			const int iCorner = v[4] < 0.5f ? ( v[3] < 0.5f ? 0 : 1 ) : ( v[3] < 0.5f ? 3 : 2 );
			c[iCorner] = Vector( v[0], v[1], v[2] );
		}
		middle = ( c[0] + c[1] + c[2] + c[3] ) * 0.25f;
		right = Unit( c[1] - c[0] );
		up = Unit( c[0] - c[3] );
		front = Cross( right, up );	// towards who sees it the right way around
	}
};

static bool Near( const Vector &a, const Vector &b, float fl = 0.002f ) { return ( a - b ).Length() < fl; }

// one particle of the main type that stays where it is, "keys" in its block
static void One( const char *keys, const char *top = "" )
{
	const std::string text = std::string( top ) + "\"particles\" \"4\"\n\"maintype\" \"ring\"\n{\n\"name\" \"ring\"\n"
		"\"sprite\" \"sprites/test.spr\"\n\"startsize\" \"16\"\n" + keys + "}\n";
	ae_file_add( "aurora/one.aur", (const unsigned char *)text.c_str(), (int)text.size() );
}

static void Emitter( float pitch = 0, float yaw = 0, float roll = 0, int flags = 0, int target = 0 )
{
	ae_message( MSG_ON | flags, 5, 0, 0, 0, pitch, yaw, roll, target, -1, "aurora/one.aur" );
	Frame( 0.01f );
}

static Vector Forward( float pitch, float yaw )
{
	const float p = pitch * 3.14159265f / 180, y = yaw * 3.14159265f / 180;
	return Vector( cosf( p ) * cosf( y ), cosf( p ) * sinf( y ), -sinf( p ) );
}

static void Directions( void )
{
	// no key: it faces the viewer, whose view is level here
	Reset();
	One( "" );
	Emitter();
	CHECK( Frame( 0.01f ) == 1, "one picture" );
	CHECK( Near( Quad( 0 ).front, Vector( -1, 0, 0 ) ) && Near( Quad( 0 ).up, Vector( 0, 0, 1 ) ), "no key: faces the viewer, upright" );
	ae_params()[P_CAM_YAW] = 90;
	Frame( 0.01f );
	CHECK( Near( Quad( 0 ).front, Vector( 0, -1, 0 ) ), "no key: turns with the view" );

	struct { const char *keys; float pitch, yaw; const char *what; } cases[] = {
		{ "\"facepitch\" \"-90\"\n", -90, 0, "facepitch -90: flat, seen from above" },
		{ "\"facepitch\" \"90\"\n", 90, 0, "facepitch 90: flat, seen from below" },
		{ "\"facepitch\" \"0\"\n", 0, 0, "facepitch 0: upright, to the east" },
		{ "\"faceyaw\" \"0\"\n", 0, 0, "faceyaw 0: upright, to the east" },
		{ "\"faceyaw\" \"90\"\n", 0, 90, "faceyaw 90: upright, to the north" },
		{ "\"faceyaw\" \"-90\"\n", 0, 270, "faceyaw -90: upright, to the south" },
		{ "\"facepitch\" \"-30\"\n\"faceyaw\" \"200\"\n", -30, 200, "both: tilted up, to 200 degrees" },
		{ "\"faceyaw\" \"765\"\n", 0, 45, "faceyaw 765 is 45" },
	};
	for ( size_t i = 0; i < sizeof( cases ) / sizeof( cases[0] ); i++ )
	{
		Reset();
		One( cases[i].keys );
		Emitter();
		const Vector want = Forward( cases[i].pitch, cases[i].yaw );
		bool bFront = true, bSize = true, bSame = true;
		Vector first[4];
		for ( int view = 0; view < 24; view++ )
		{
			float *p = ae_params();
			p[P_CAM_PITCH] = -80.0f + 20 * ( view % 9 );
			p[P_CAM_YAW] = 15.0f * view;
			// the viewer stays where the particle is in front, and behind it
			const Vector eye = Forward( p[P_CAM_PITCH], p[P_CAM_YAW] ) * -200;
			for ( int j = 0; j < 3; j++ )
				p[P_CAM_X + j] = eye[j];
			if ( Frame( 0.01f ) != 1 )
			{
				bFront = false;
				continue;
			}
			const Quad q( 0 );
			bFront = bFront && Near( q.front, want );
			bSize = bSize && Near( q.middle, Vector( 0, 0, 0 ), 0.01f ) && fabs( ( q.c[0] - q.middle ).Length() - 16 ) < 0.01f;
			for ( int j = 0; j < 4; j++ )
			{
				if ( !view )
					first[j] = q.c[j];
				bSame = bSame && Near( q.c[j], first[j], 0.01f );
			}
		}
		CHECK( bFront && bSize && bSame, "%s, the same from 24 views on both sides", cases[i].what );
	}

	// upright pictures stand on their feet, a flat one's top points away from its yaw
	Reset();
	One( "\"facepitch\" \"0\"\n\"faceyaw\" \"130\"\n" );
	Emitter();
	CHECK( Near( Quad( 0 ).up, Vector( 0, 0, 1 ) ), "upright: its top is up" );
	Reset();
	One( "\"facepitch\" \"-90\"\n\"faceyaw\" \"90\"\n" );
	Emitter();
	CHECK( Near( Quad( 0 ).up, Vector( 0, -1, 0 ) ), "flat with faceyaw 90: its top points south" );
}

static void Spin( void )
{
	Reset();
	One( "\"facepitch\" \"-90\"\n\"startangle\" \"45\"\n\"angledelta\" \"90\"\n" );
	Emitter();
	const Vector up = Quad( 0 ).up;
	bool bFlat = true;
	for ( int i = 0; i < 100; i++ )
	{
		Frame( 0.01f );
		bFlat = bFlat && Near( Quad( 0 ).front, Vector( 0, 0, 1 ) );
	}
	CHECK( bFlat, "spinning: it stays flat" );
	CHECK( fabs( DotProduct( Quad( 0 ).up, up ) ) < 0.05f, "spinning 90 degrees a second: a quarter turn after a second" );
}

static void Random( void )
{
	Reset();
	const char *text = "\"particles\" \"400\"\n\"maintype\" \"src\"\n{\n\"name\" \"src\"\n\"spraytype\" \"leaf\"\n\"sprayrate\" \"200\"\n"
		"\"sprayforce\" \"50\"\n\"spraypitch\" \"-90..90\"\n\"sprayyaw\" \"0..360\"\n}\n{\n\"name\" \"leaf\"\n\"sprite\" \"sprites/test.spr\"\n"
		"\"lifetime\" \"2\"\n\"startsize\" \"4\"\n\"facepitch\" \"-90..-60\"\n\"faceyaw\" \"0..360\"\n}\n";
	ae_file_add( "aurora/one.aur", (const unsigned char *)text, (int)strlen( text ) );
	Emitter();
	for ( int i = 0; i < 150; i++ )
		Frame( 0.01f );
	const int n = Frame( 0.01f );
	float flLow = 2, flHigh = -2;
	int iQuarter[4] = { 0, 0, 0, 0 };
	for ( int i = 0; i < n; i++ )
	{
		const Quad q( i );
		flLow = fmin( flLow, q.front.z );
		flHigh = fmax( flHigh, q.front.z );
		iQuarter[( q.front.x > 0 ) + 2 * ( q.front.y > 0 )]++;
	}
	CHECK( n > 200 && flLow > 0.865f && flLow < 0.89f && flHigh > 0.995f, "facepitch -90..-60: %d particles, each its own, all within it", n );
	CHECK( iQuarter[0] > n / 8 && iQuarter[1] > n / 8 && iQuarter[2] > n / 8 && iQuarter[3] > n / 8, "faceyaw 0..360: to every side" );
}

static void Emitters( void )
{
	// the entity's angles turn the direction as they turn the spray
	Reset();
	One( "\"faceyaw\" \"30\"\n" );
	Emitter( -20, 60 );
	CHECK( Near( Quad( 0 ).front, Forward( -20, 90 ) ), "an env_particle with angles -20 60: added to the script's" );

	// one that is followed: its turn, every frame for the main particle
	Reset();
	One( "\"facepitch\" \"0\"\n" );
	float *p = ae_params();
	p[P_TARGET_VISIBLE] = 1;
	ae_frame();
	Emitter( 0, 0, 0, MSG_FOLLOW, 2 );
	bool bTurned = true;
	for ( int i = 1; i <= 90; i++ )
	{
		p[P_TARGET_YAW] = (float)i;
		bTurned = bTurned && Frame( 0.01f ) == 1 && Near( Quad( 0 ).front, Forward( 0, (float)i ) );
	}
	CHECK( bTurned, "following an entity that turns: the main particle turns with it" );

	// sprayed along its own direction: a ring stays square to its way, those in the air keep theirs
	Reset();
	const char *text = "\"particles\" \"60\"\n\"maintype\" \"src\"\n{\n\"name\" \"src\"\n\"spraytype\" \"ring\"\n\"sprayrate\" \"10\"\n"
		"\"sprayforce\" \"100\"\n\"spraypitch\" \"-10\"\n\"sprayyaw\" \"20\"\n}\n{\n\"name\" \"ring\"\n\"sprite\" \"sprites/test.spr\"\n"
		"\"lifetime\" \"3\"\n\"startsize\" \"4\"\n\"facepitch\" \"-10\"\n\"faceyaw\" \"20\"\n}\n";
	ae_file_add( "aurora/one.aur", (const unsigned char *)text, (int)strlen( text ) );
	p[P_TARGET_VISIBLE] = 1;
	ae_frame();
	Emitter( 0, 0, 0, MSG_FOLLOW, 2 );
	for ( int i = 1; i <= 200; i++ )
	{
		p[P_TARGET_YAW] = (float)i;
		p[P_TARGET_PITCH] = i * 0.1f;
		Frame( 0.01f );
	}
	int iRings = 0, iSquare = 0;
	for ( particle *part = g_ParticleSystems.FindSystem( 5 )->m_pActiveParticle; part; part = part->nextpart )
	{
		if ( part->m_bBound )
			continue;
		iRings++;
		iSquare += Near( Cross( part->m_vecFaceRight, part->m_vecFaceUp ), Unit( part->velocity ), 0.025f );	// the spray takes whole degrees
	}
	CHECK( iRings >= 15 && iSquare == iRings, "rings sprayed by a turning emitter: %d of %d face the way they fly", iSquare, iRings );
}

static model_s s_Box;
static model_s *ModelByIndex( int i ) { return i == 1 ? &s_Box : NULL; }

static void Volumes( void )
{
	// a brush of 512 x 512 x 128
	static dclipnode_t nodes[6];
	static mplane_t planes[6];
	const float dist[6] = { 512, 0, 512, 0, 128, 0 };
	memset( (void *)&s_Box, 0, sizeof( s_Box ) );
	for ( int i = 0; i < 6; i++ )
	{
		memset( &planes[i], 0, sizeof( planes[i] ) );
		planes[i].normal[i / 2] = 1;
		planes[i].type = (byte)( i / 2 );
		planes[i].dist = dist[i];
		nodes[i].planenum = i;
		nodes[i].children[i & 1] = CONTENTS_EMPTY;
		nodes[i].children[!( i & 1 )] = (short)( i < 5 ? i + 1 : CONTENTS_SOLID );
	}
	s_Box.type = mod_brush;
	s_Box.mins = Vector( -1, -1, -1 );
	s_Box.maxs = Vector( 513, 513, 129 );
	s_Box.hulls[0].clipnodes = nodes;
	s_Box.hulls[0].planes = planes;
	s_Box.hulls[0].lastclipnode = 5;

	const char *text = "\"particles\" \"200\"\n\"maintype\" \"src\"\n{\n\"name\" \"src\"\n\"spraytype\" \"fog\"\n\"sprayrate\" \"50\"\n}\n"
		"{\n\"name\" \"fog\"\n\"sprite\" \"sprites/test.spr\"\n\"lifetime\" \"1\"\n\"startsize\" \"8\"\n\"facepitch\" \"-90\"\n}\n";
	Reset();
	gEngfuncs.hudGetModelByIndex = ModelByIndex;
	ae_file_add( "aurora/one.aur", (const unsigned char *)text, (int)strlen( text ) );
	ae_message_volume( MSG_ON | MSG_VOLUME, 5, 0, 0, 0, 0, 0, 0, 0, -1, 1, 100, "aurora/one.aur" );
	int n = 0;
	for ( int i = 0; i < 50; i++ )
		n = Frame( 0.01f );
	bool bFlat = n > 15;
	for ( int i = 0; i < n; i++ )
		bFlat = bFlat && Near( Quad( i ).front, Vector( 0, 0, 1 ) );
	CHECK( bFlat, "in a brush: %d pictures, all flat", n );

	// on a parent that lies on its side: flat on the brush, which stands
	Reset();
	gEngfuncs.hudGetModelByIndex = ModelByIndex;
	ae_file_add( "aurora/one.aur", (const unsigned char *)text, (int)strlen( text ) );
	float *p = ae_params();
	p[P_TARGET_VISIBLE] = 1;
	p[P_TARGET_ROLL] = 90;
	ae_frame();
	ae_message_volume( MSG_ON | MSG_VOLUME | MSG_FOLLOW, 5, 0, 0, 0, 0, 0, 0, 2, -1, 1, 100, "aurora/one.aur" );
	for ( int i = 0; i < 50; i++ )
		n = Frame( 0.01f );
	bFlat = n > 15;
	for ( int i = 0; i < n; i++ )
		bFlat = bFlat && Near( Quad( i ).front, Vector( 0, -1, 0 ), 0.01f );
	CHECK( bFlat, "in a brush rolled by 90 degrees: %d pictures, all turned with it", n );
}

static void Mixed( void )
{
	// flat and normal ones in one script, and an overlay: it lies on its particle
	Reset();
	const char *text = "\"particles\" \"100\"\n\"maintype\" \"src\"\n{\n\"name\" \"src\"\n\"spraytype\" \"drop\"\n\"sprayrate\" \"50\"\n}\n"
		"{\n\"name\" \"drop\"\n\"sprite\" \"sprites/test.spr\"\n\"lifetime\" \"1\"\n\"startsize\" \"4\"\n\"spraytype\" \"ripple\"\n\"sprayrate\" \"20\"\n}\n"
		"{\n\"name\" \"ripple\"\n\"sprite\" \"sprites/test.spr\"\n\"lifetime\" \"1\"\n\"startsize\" \"8\"\n\"facepitch\" \"-90\"\n\"overlaytype\" \"glow\"\n}\n"
		"{\n\"name\" \"glow\"\n\"sprite\" \"sprites/over.spr\"\n\"lifetime\" \"1\"\n\"startsize\" \"8\"\n}\n";
	ae_file_add( "aurora/one.aur", (const unsigned char *)text, (int)strlen( text ) );
	Emitter();
	int n = 0;
	for ( int i = 0; i < 80; i++ )
		n = Frame( 0.01f );
	int iViewer = 0, iFlat = 0, iOther = 0;
	for ( int i = 0; i < n; i++ )
	{
		const Quad q( i );
		if ( Near( q.front, Vector( 0, 0, 1 ) ) )
			iFlat++;
		else if ( Near( q.front, Vector( -1, 0, 0 ) ) )
			iViewer++;
		else
			iOther++;
	}
	CHECK( iViewer > 10 && iFlat > 20 && !iOther && !( iFlat & 1 ), "one script: %d to the viewer, %d flat (their overlays too)", iViewer, iFlat );
}

static void Broken( void )
{
	const char *values[] = { "", "abc", "nan", "inf", "-inf", "1e38", "-1e38..1e38", "..", "90..", "nan..nan" };
	for ( size_t i = 0; i < sizeof( values ) / sizeof( values[0] ); i++ )
	{
		Reset();
		One( ( std::string( "\"facepitch\" \"" ) + values[i] + "\"\n\"faceyaw\" \"" + values[i] + "\"\n" ).c_str() );
		Emitter();
		const int n = Frame( 0.01f );
		bool bNumbers = n == 1;
		for ( int j = 0; j < 20 && n == 1; j++ )
			bNumbers = bNumbers && isfinite( ae_quads()[j] ) && fabs( ae_quads()[j] ) < 100;
		CHECK( bNumbers, "a value of \"%s\": still one picture with real corners", values[i] );
	}
}

int main( void )
{
	setvbuf( stdout, NULL, _IOLBF, 0 );
	ae_init( 7 );
	Directions();
	Spin();
	Random();
	Emitters();
	Volumes();
	Mixed();
	Broken();
	printf( "RESULT: %s\n", s_failures ? "FAIL" : "PASS" );
	return s_failures ? 1 : 0;
}
