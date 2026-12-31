// The map's flame and smoke emitters (src/cl_dll/particules.cpp: Flamme_particules, Fumee_particules) on a stub engine
// (stub/hud.h), built by run_test.sh. An emitter's life is the map key iHauteur, a short in the server's message: with 0
// (the key is 0 or not set) the client divided by zero in the first frame and closed. Such an emitter draws nothing now,
// and the emitters after it in the list are drawn as before.
#include <stdint.h>
#include <stdio.h>
#include "hud.h"
#include "cl_util.h"
#include "mirror.h"

static int s_iFailures;
#define CHECK( x, ... ) do { if ( !( x ) ) { printf( "FAIL %s:%d: %s: ", __FILE__, __LINE__, #x ); printf( __VA_ARGS__ ); printf( "\n" ); s_iFailures++; } } while ( 0 )

//--------------------------------------------------------- the engine: what is drawn goes into a count and a checksum

static int s_iQuads;
static uint64_t s_Sum;
static uint32_t s_Random;
static int s_iMirrors;

static void Add( const void *data, size_t size )
{
	for ( size_t i = 0; i < size; i++ )
		s_Sum = ( s_Sum ^ ( (const unsigned char *)data )[i] ) * 1099511628211ull;
}
static void AddFloat( float f ) { Add( &f, sizeof( f ) ); }
static void AddInt( int i ) { Add( &i, sizeof( i ) ); }

static void Tri_RenderMode( int mode ) { AddInt( mode ); }
static void Tri_Begin( int ) { s_iQuads++; }
static void Tri_End( void ) {}
static void Tri_Color4f( float r, float g, float b, float a ) { AddFloat( r ); AddFloat( g ); AddFloat( b ); AddFloat( a ); }
static void Tri_TexCoord2f( float u, float v ) { AddFloat( u ); AddFloat( v ); }
static void Tri_Vertex3fv( float *p ) { Add( p, 3 * sizeof( float ) ); }
static void Tri_Brightness( float f ) { AddFloat( f ); }
static void Tri_CullFace( TRICULLSTYLE style ) { AddInt( style ); }
static int Tri_SpriteTexture( struct model_s *, int frame ) { AddInt( frame ); return 1; }

static float RandomFloat( float low, float high )
{
	s_Random = s_Random * 1664525u + 1013904223u;
	return low + ( high - low ) * ( ( s_Random >> 8 ) / 16777216.0f );
}
static const struct model_s *GetSpritePointer( HSPRITE ) { return NULL; }

pe_stub_enginefuncs_t gEngfuncs;
pe_stub_hud_t gHUD;
HSPRITE SPR_Load( const char * ) { return 1; }
int SPR_Frames( HSPRITE ) { return 16; }

void VectorMA( const float *a, float scale, const float *b, float *c ) { for ( int i = 0; i < 3; i++ ) c[i] = a[i] + scale * b[i]; }
void AngleVectors( const float *, float *f, float *r, float *u )
{
	VectorClear( f ); VectorClear( r ); VectorClear( u );
	f[0] = 1; r[1] = -1; u[2] = 1;
}
void HUD_GetEffectAngles( float *angles ) { VectorClear( angles ); }

// one mirror that reflects everything, when s_iMirrors is 1
static sbo_mirror_t s_Mirror;
const sbo_mirror_t *Mirror_Get( int ) { return &s_Mirror; }
bool Mirror_Reflects( const sbo_mirror_t *, const float *, const float * ) { return true; }
void Mirror_ReflectPoint( const sbo_mirror_t *, const float *in, float *out ) { out[0] = -in[0]; out[1] = in[1]; out[2] = in[2]; }
const float *Mirror_EffectViewOrigin( void ) { static float origin[3]; return origin; }
int Mirror_EffectMirrors( int *list ) { list[0] = 0; return s_iMirrors; }
void Mirror_EffectBegin( const sbo_mirror_t * ) {}
void Mirror_EffectEnd( void ) {}

static void Start( void )
{
	static triangleapi_t tri;
	tri.RenderMode = Tri_RenderMode;
	tri.Begin = Tri_Begin;
	tri.End = Tri_End;
	tri.Color4f = Tri_Color4f;
	tri.TexCoord2f = Tri_TexCoord2f;
	tri.Vertex3fv = Tri_Vertex3fv;
	tri.Brightness = Tri_Brightness;
	tri.CullFace = Tri_CullFace;
	tri.SpriteTexture = Tri_SpriteTexture;
	gEngfuncs.pTriAPI = &tri;
	gEngfuncs.pfnRandomFloat = RandomFloat;
	gEngfuncs.GetSpritePointer = GetSpritePointer;
	s_iQuads = 0;
	s_Sum = 14695981039346656037ull;
	s_Random = 1;
	gHUD.m_flTime = 10;
}

//--------------------------------------------------------- the emitters, with the FGD's default values

static CParticulesEmetteur *Flame( int life, int speed = 150, int size = 8, int count = 40, int on = 1 )
{
	CParticulesEmetteur *p = new CParticulesEmetteur;
	p->SetEmetteur( count, size, Vector( 100, 200, 300 ), speed, life, 7, 255, 255, 255, 50, on );
	p->m_iId = 0;
	return p;
}

static CSmokeEmit *Smoke( int life, int speed = 120, int size = 8, int count = 50, int on = 1, int maxsize = 26 )
{
	CSmokeEmit *p = new CSmokeEmit;
	p->SetEmetteur( count, size, Vector( 100, 200, 300 ), speed, life, 7, 109, 1, 17, maxsize, 1, 1, 2, 2, 20, on );
	p->m_iId = 0;
	return p;
}

// the frames of tri.cpp: every list once per frame; the emitters are switched in the middle (Use)
template<class LIST> static void Frames( LIST &list, int frames, float frametime )
{
	for ( int i = 0; i < frames; i++ )
	{
		if ( i == frames / 2 )
			list.ChangeState( 0 );
		list.Afficher( frametime );
		gHUD.m_flTime += frametime;
	}
}

template<class LIST, class EMITTER> static int Quads( EMITTER *first, EMITTER *second = NULL, float frametime = 0.01f )
{
	LIST list;
	list.Ajouter( first );
	if ( second )
		list.Ajouter( second );
	s_iQuads = 0;
	Frames( list, 400, frametime );
	return s_iQuads;
}

#ifndef PARTICLE_EMITTERS_NO_MAIN
int main( void )
{
	Start();
	for ( s_iMirrors = 0; s_iMirrors <= 1; s_iMirrors++ )
	{
		// life 0: nothing is drawn, on or off, whatever the other keys are
		for ( int on = 0; on <= 1; on++ )
		{
			for ( int speed = -1; speed <= 1; speed++ )
			{
				int n = Quads<CListeEmetteur>( Flame( 0, speed * 150, 8, 40, on ) );
				CHECK( n == 0, "flame, life 0, on %d, speed %d: %d quads", on, speed * 150, n );
				n = Quads<CListeFumee>( Smoke( 0, speed * 120, 8, 50, on ) );
				CHECK( n == 0, "smoke, life 0, on %d, speed %d: %d quads", on, speed * 120, n );
			}
		}

		// every other life draws, the shortest ones and negative ones too
		static const int s_Lives[] = { 1, 2, 72, 200, 32767, -1, -200, -32768 };
		for ( int life : s_Lives )
		{
			int n = Quads<CListeEmetteur>( Flame( life ) );
			CHECK( n > 0, "flame, life %d", life );
			n = Quads<CListeFumee>( Smoke( life ) );
			CHECK( n > 0, "smoke, life %d", life );
		}

		// an emitter of life 0 leaves the next one in the list alone
		s_Random = 1;
		int alone = Quads<CListeFumee>( Smoke( 200 ) );
		s_Random = 1;
		int after = Quads<CListeFumee>( Smoke( 0 ), Smoke( 200 ) );
		CHECK( after >= alone && alone > 0, "smoke after one of life 0: %d quads, alone %d", after, alone );
		alone = Quads<CListeEmetteur>( Flame( 200 ) );
		after = Quads<CListeEmetteur>( Flame( 0 ), Flame( 200 ) );
		CHECK( after >= alone && alone > 0, "flame after one of life 0: %d quads, alone %d", after, alone );
	}

	// a negative particle count (as before) and none at all
	CHECK( Quads<CListeEmetteur>( Flame( 200, 150, 8, -1 ) ) == 0 && Quads<CListeEmetteur>( Flame( 0, 150, 8, 0 ) ) == 0, "flame without particles" );
	CHECK( Quads<CListeFumee>( Smoke( 200, 120, 8, -1 ) ) == 0 && Quads<CListeFumee>( Smoke( 0, 120, 8, 0 ) ) == 0, "smoke without particles" );

	if ( s_iFailures )
		return 1;
	printf( "particle emitters: all passed\n" );
	return 0;
}
#endif
