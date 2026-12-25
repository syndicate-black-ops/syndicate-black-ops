// env_static baked vertex light: how the meshes of a prop are drawn and lit (src/cl_dll/static_props_studio.cpp): the
// rules by texture flag, the walk over the meshes against the bake's (test_mesh_walk.py), the groups of triangles that
// go into buffers, the engine's light, gamma table and chrome coordinates, the view test. Built with AddressSanitizer /
// UBSan by run_test.sh.
//
//   static_props_studio_test                      the checks
//   static_props_studio_test --model <file>       writes a model with every kind of mesh, two body parts and two skins
//   static_props_studio_test --walk <mdl> <body>  prints the walk: "vertex normal" per entry of the baked record
#include "static_props_studio.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

typedef unsigned char byte;
typedef float vec3_t[3];
typedef float vec4_t[4];
#include "studio.h"

static int s_iFailed;
#define CHECK( c ) do { if ( !( c ) ) { printf( "FAIL %s:%d %s\n", __FILE__, __LINE__, #c ); s_iFailed++; } } while ( 0 )
#define NEAR( a, b, d ) CHECK( fabs( (double)( a ) - (double)( b ) ) <= ( d ) )

//--------------------------------------------------------- a model

// flags of its textures, by number
static const int s_Flags[] =
{
	0,
	STUDIO_NF_FULLBRIGHT,
	STUDIO_NF_ADDITIVE,
	STUDIO_NF_MASKED,
	STUDIO_NF_MASKED | STUDIO_NF_FULLBRIGHT,
	STUDIO_NF_ADDITIVE | STUDIO_NF_FULLBRIGHT,
	STUDIO_NF_CHROME | STUDIO_NF_FLATSHADE,
};
#define NUM_TEXTURES	( (int)( sizeof( s_Flags ) / sizeof( s_Flags[0] ) ) )

struct Builder
{
	std::vector<unsigned char> d;
	int Add( const void *p, size_t n ) { const int at = (int)d.size(); d.insert( d.end(), (const byte *)p, (const byte *)p + n ); return at; }
	void Align() { while ( d.size() % 4 ) d.push_back( 0 ); }
	template <typename T> T *At( int o ) { return (T *)&d[o]; }
};

// a submodel of nummesh meshes: mesh j has texture ref ( first + j ), a strip of 3 + j and a fan of 4 vertices
static mstudiomodel_t SubModel( Builder &b, int first, int nummesh )
{
	mstudiomodel_t sub;
	memset( &sub, 0, sizeof( sub ) );
	std::vector<mstudiomesh_t> meshes( nummesh );
	int vert = 0;
	for ( int j = 0; j < nummesh; j++ )
	{
		std::vector<short> cmds;
		for ( int part = 0; part < 2; part++ )
		{
			const int n = part ? 4 : 3 + j;
			cmds.push_back( (short)( part ? -n : n ) );
			for ( int k = 0; k < n; k++ )
			{
				const short v[4] = { (short)vert, (short)( vert % 5 ), (short)k, (short)j };
				cmds.insert( cmds.end(), v, v + 4 );
				vert++;
			}
		}
		cmds.push_back( 0 );
		memset( &meshes[j], 0, sizeof( meshes[j] ) );
		meshes[j].triindex = b.Add( cmds.data(), cmds.size() * sizeof( short ) );
		meshes[j].numtris = 1 + j + 2;
		meshes[j].skinref = ( first + j ) % NUM_TEXTURES;
		b.Align();
	}
	sub.nummesh = nummesh;
	sub.meshindex = b.Add( meshes.data(), meshes.size() * sizeof( mstudiomesh_t ) );
	sub.numverts = vert;
	sub.numnorms = 5;
	return sub;
}

// body parts: 0 has one submodel with every texture, 1 has two (body / 1 % 2), 2 has none; skin 1 swaps the first two
// textures
static std::vector<unsigned char> Model()
{
	Builder b;
	studiohdr_t hdr;
	memset( &hdr, 0, sizeof( hdr ) );
	memcpy( &hdr.id, "IDST", 4 );
	hdr.version = 10;
	b.Add( &hdr, sizeof( hdr ) );

	mstudiotexture_t tex[ NUM_TEXTURES ];
	memset( tex, 0, sizeof( tex ) );
	for ( int i = 0; i < NUM_TEXTURES; i++ )
	{
		tex[i].flags = s_Flags[i];
		tex[i].width = tex[i].height = 64;
	}
	const int textures = b.Add( tex, sizeof( tex ) );
	short skins[ 2 ][ NUM_TEXTURES ];
	for ( int i = 0; i < NUM_TEXTURES; i++ )
		skins[0][i] = skins[1][i] = (short)i;
	skins[1][0] = 1;
	skins[1][1] = 0;
	const int skinindex = b.Add( skins, sizeof( skins ) );
	b.Align();

	mstudiomodel_t part0 = SubModel( b, 0, NUM_TEXTURES ), part1[2] = { SubModel( b, 2, 1 ), SubModel( b, 5, 3 ) };
	mstudiobodyparts_t bp[3];
	memset( bp, 0, sizeof( bp ) );
	bp[0].nummodels = 1;
	bp[0].base = 1;
	bp[0].modelindex = b.Add( &part0, sizeof( part0 ) );
	bp[1].nummodels = 2;
	bp[1].base = 1;
	bp[1].modelindex = b.Add( part1, sizeof( part1 ) );
	const int parts = b.Add( bp, sizeof( bp ) );

	studiohdr_t *h = b.At<studiohdr_t>( 0 );
	h->length = (int)b.d.size();
	h->numtextures = NUM_TEXTURES;
	h->textureindex = textures;
	h->numskinref = NUM_TEXTURES;
	h->numskinfamilies = 2;
	h->skinindex = skinindex;
	h->numbodyparts = 3;
	h->bodypartindex = parts;
	return b.d;
}

static void TestWalk()
{
	const std::vector<unsigned char> model = Model();
	const void *hdr = model.data();

	// every mesh of the body, whatever its texture, one after the other in the baked record
	for ( int body = 0; body < 2; body++ )
	{
		const int count = NUM_TEXTURES + ( body ? 3 : 1 );
		sps_mesh_t m;
		int n = 0, entries = 0;
		SPS_FirstMesh( &m );
		while ( SPS_NextMesh( hdr, hdr, body, 0, true, &m ) )
		{
			CHECK( m.entry == entries );
			CHECK( m.entries == 3 + m.index + 4 );
			CHECK( m.triangles == 1 + m.index + 2 );
			const int ref = m.part == 0 ? m.index : ( ( body ? 5 : 2 ) + m.index ) % NUM_TEXTURES;
			CHECK( m.texture == ref && m.flags == s_Flags[ ref ] );
			CHECK( m.tricmds[0] == 3 + m.index );
			entries += m.entries;
			n++;
		}
		CHECK( n == count );
		CHECK( SPS_BodyEntries( hdr, body ) == entries );
		CHECK( !SPS_NextMesh( hdr, hdr, body, 0, true, &m ) );	// and stays at the end
	}

	// the skin changes the texture, not the walk; a skin the model does not have is skin 0
	sps_mesh_t a, s1, s9;
	SPS_FirstMesh( &a );
	SPS_FirstMesh( &s1 );
	SPS_FirstMesh( &s9 );
	SPS_NextMesh( hdr, hdr, 0, 0, true, &a );
	SPS_NextMesh( hdr, hdr, 0, 1, true, &s1 );
	SPS_NextMesh( hdr, hdr, 0, 9, true, &s9 );
	CHECK( a.draw.light == SPS_LIGHT_BAKED && s1.texture == 1 && s1.draw.light == SPS_LIGHT_FULL );
	CHECK( s1.entries == a.entries && s1.tricmds == a.tricmds && s9.texture == a.texture );

	// a skin reference outside the table: texture 0
	std::vector<unsigned char> bad = model;
	SPS_FirstMesh( &a );
	SPS_NextMesh( bad.data(), bad.data(), 0, 0, true, &a );
	const_cast<mstudiomesh_t *>( (const mstudiomesh_t *)a.mesh )->skinref = 1000;
	SPS_FirstMesh( &a );
	SPS_NextMesh( bad.data(), bad.data(), 0, 0, true, &a );
	CHECK( a.texture == 0 );
}

static void TestFlags()
{
	for ( int flags = 0; flags < 128; flags++ )
	{
		sps_draw_t d;
		SPS_MeshDraw( flags, true, &d );
		CHECK( d.masked == ( ( flags & STUDIO_NF_MASKED ) != 0 ) );
		CHECK( d.chrome == ( ( flags & STUDIO_NF_CHROME ) != 0 ) );
		CHECK( d.additive == ( ( flags & STUDIO_NF_ADDITIVE ) != 0 ) );
		if ( flags & STUDIO_NF_FULLBRIGHT )
			CHECK( d.light == SPS_LIGHT_FULL );
		else
			CHECK( d.light == ( d.additive ? SPS_LIGHT_ENGINE : SPS_LIGHT_BAKED ) );
		// full light and the engine's light have the dynamic lights in them already
		CHECK( d.dynamic == ( d.light == SPS_LIGHT_BAKED ) );
		// with a bake the additive meshes come last, without one the fullbright ones (the engine's second pass)
		CHECK( d.pass == ( d.additive ? 1 : 0 ) );
		SPS_MeshDraw( flags, false, &d );
		CHECK( d.light == ( flags & STUDIO_NF_FULLBRIGHT ? SPS_LIGHT_FULL : SPS_LIGHT_ENGINE ) && !d.dynamic );
		CHECK( d.pass == ( flags & STUDIO_NF_FULLBRIGHT ? 1 : 0 ) );
	}
}

//--------------------------------------------------------- triangles and groups

static void TestIndices()
{
	// a strip of 5 turns every other triangle around, a fan of 4 keeps its first corner, 2 vertices make nothing
	const short cmds[] = { 5, 0,0,0,0, 1,0,0,0, 2,0,0,0, 3,0,0,0, 4,0,0,0, 2, 0,0,0,0, 1,0,0,0,
		-4, 0,0,0,0, 1,0,0,0, 2,0,0,0, 3,0,0,0, 0 };
	const unsigned short want[] = { 10,11,12, 12,11,13, 12,13,14, 17,18,19, 17,19,20 };
	unsigned short out[ 15 ];
	CHECK( SPS_MeshIndices( cmds, 10, out ) == 15 );
	CHECK( !memcmp( out, want, sizeof( want ) ) );
	const short none[] = { 0 };
	CHECK( SPS_MeshIndices( none, 0, out ) == 0 );
}

// the textures of the groups in their order, e.g. "0 1f 2a": f flat, a additive, m masked, c chrome
static std::string Groups( const void *hdr, const void *texhdr, int body, int skin, bool baked )
{
	unsigned short indices[ 1024 ];
	sps_group_t g[ 16 ];
	int numIndices = -1;
	const int n = SPS_BuildGroups( hdr, texhdr, body, skin, baked, indices, &numIndices, g, 16 );
	std::string s;
	int first = 0;
	const int entries = SPS_BodyEntries( hdr, body );
	for ( int i = 0; i < n; i++ )
	{
		CHECK( g[i].first == first && g[i].count % 3 == 0 && ( g[i].count == 0 ) == g[i].chrome );
		first += g[i].count;
		s += ( s.empty() ? "" : " " ) + std::to_string( g[i].texture ) + ( g[i].flat ? "f" : "" ) + ( g[i].additive ? "a" : "" ) +
			( g[i].masked ? "m" : "" ) + ( g[i].chrome ? "c" : "" ) + ( g[i].dynamic ? "+" : "" );
	}
	CHECK( first == numIndices );
	for ( int i = 0; i < numIndices; i++ )
		CHECK( indices[i] < entries );
	return s;
}

static void TestGroups()
{
	const std::vector<unsigned char> model = Model();
	const void *hdr = model.data();

	// textures 0 plain, 1 full, 2 additive, 3 masked, 4 masked full, 5 additive full, 6 chrome; body 1 shows 5, 6, 0 after
	// them. With a bake: the additive ones last, and dynamic light on those with baked colors (+). Without: the lit ones,
	// flat shaded after an additive one as the engine draws them, then the full ones
	CHECK( Groups( hdr, hdr, 1, 0, true ) == "0+ 1 3m+ 4m 6c+ 6c+ 0+ 2a 5a" );
	CHECK( Groups( hdr, hdr, 1, 0, false ) == "0 2a 3fm 6fc 6fc 0f 1 4m 5a" );
	CHECK( Groups( hdr, hdr, 0, 1, false ) == "0 2a 3fm 6fc 2a 1 4m 5a" );
	// textures in <model>T.mdl and no bake: nothing is full
	const std::vector<unsigned char> other = model;
	CHECK( Groups( hdr, other.data(), 1, 0, false ) == "0 1 2a 3fm 4fm 5a 6fc 5a 6fc 0f" );
	CHECK( Groups( hdr, other.data(), 1, 0, true ) == Groups( hdr, hdr, 1, 0, true ) );

	// the same texture twice in a row is one group; its triangles are those of both meshes
	std::vector<unsigned char> twice = model;
	sps_mesh_t m;
	SPS_FirstMesh( &m );
	SPS_NextMesh( twice.data(), twice.data(), 0, 0, true, &m );
	const int entries = m.entries, triangles = m.triangles;
	SPS_NextMesh( twice.data(), twice.data(), 0, 0, true, &m );
	const_cast<mstudiomesh_t *>( (const mstudiomesh_t *)m.mesh )->skinref = 0;
	CHECK( Groups( twice.data(), twice.data(), 0, 0, true ) == "0+ 3m+ 4m 6c+ 2a 5a 2a" );
	unsigned short indices[ 1024 ];
	sps_group_t g[ 16 ];
	int numIndices;
	CHECK( SPS_BuildGroups( twice.data(), twice.data(), 0, 0, true, indices, &numIndices, g, 7 ) == 7 );
	CHECK( g[0].count == 3 * ( triangles + m.triangles ) && indices[ 3 * triangles ] == entries );
	CHECK( SPS_BuildGroups( twice.data(), twice.data(), 0, 0, true, indices, &numIndices, g, 6 ) == -1 );
}

//--------------------------------------------------------- light

static void TestLight()
{
	int table[ SPS_GAMMA_ENTRIES ];
	SPS_BuildGammaTable( 2.5f, 2.5f, 1.0f, table );
	CHECK( table[0] == 0 && table[1023] == 1023 );
	for ( int i = 1; i < SPS_GAMMA_ENTRIES; i++ )
		CHECK( table[i] >= table[i - 1] );

	// a higher brightness lifts the dark end; no gamma counts as 2.5
	int bright[ SPS_GAMMA_ENTRIES ], dark[ SPS_GAMMA_ENTRIES ], nogamma[ SPS_GAMMA_ENTRIES ];
	SPS_BuildGammaTable( 2.5f, 2.5f, 2.0f, bright );
	SPS_BuildGammaTable( 2.5f, 2.5f, 0.0f, dark );
	SPS_BuildGammaTable( 0.0f, 2.5f, 1.0f, nogamma );
	CHECK( bright[200] > table[200] && table[200] > dark[200] );
	CHECK( bright[1023] == 1023 && !memcmp( nogamma, table, sizeof( table ) ) );

	// the normal faces the light (the light's direction points away from it): ambient and shade; away from it: ambient
	NEAR( SPS_EngineLight( table, 50, 100.0f, false, -1.0f ), table[600] / 1023.0, 1e-6 );
	NEAR( SPS_EngineLight( table, 50, 100.0f, false, 1.0f ), table[200] / 1023.0, 1e-6 );
	NEAR( SPS_EngineLight( table, 50, 100.0f, false, 7.0f ), table[200] / 1023.0, 1e-6 );
	// in between: shade * ( 1 - ( cos + 0.4953 ) / 1.4953 )
	NEAR( SPS_EngineLight( table, 0, 200.0f, false, 0.0f ), table[ (int)( 200.0 * ( 1.0 - 0.4953241 / 1.4953241 ) * 4.0 ) ] / 1023.0, 1e-6 );
	// flat shaded: the same for every normal
	NEAR( SPS_EngineLight( table, 50, 100.0f, true, -1.0f ), table[520] / 1023.0, 1e-6 );
	NEAR( SPS_EngineLight( table, 50, 100.0f, true, 1.0f ), table[520] / 1023.0, 1e-6 );
	// the ends of the table
	CHECK( SPS_EngineLight( table, 0, 0.0f, false, 0.0f ) == 0.0f );
	NEAR( SPS_EngineLight( table, 255, 255.0f, false, -1.0f ), table[1020] / 1023.0, 1e-6 );
	// full light is what ambient 128, shade 192 and no direction give (StudioRenderFullbright), in both shadings
	CHECK( SPS_FullLight( table ) == SPS_EngineLight( table, 128, 192.0f, false, 0.0f ) );
	CHECK( SPS_FullLight( table ) == SPS_EngineLight( table, 128, 192.0f, true, 0.0f ) );
	CHECK( SPS_FullLight( table ) > 0.99f && SPS_FullLight( table ) <= 1.0f );
}

//--------------------------------------------------------- bones and chrome

static void Rotation( float yaw, float pitch, float roll, const float *origin, float m[3][4] )
{
	const float cy = cosf( yaw ), sy = sinf( yaw ), cp = cosf( pitch ), sp = sinf( pitch ), cr = cosf( roll ), sr = sinf( roll );
	const float r[3][3] = { { cp * cy, sr * sp * cy - cr * sy, cr * sp * cy + sr * sy },
		{ cp * sy, sr * sp * sy + cr * cy, cr * sp * sy - sr * cy }, { -sp, sr * cp, cr * cp } };
	for ( int i = 0; i < 3; i++ )
	{
		for ( int k = 0; k < 3; k++ )
			m[i][k] = r[i][k];
		m[i][3] = origin[i];
	}
}

static void TestChrome()
{
	// a bone straight ahead of a view that looks along +x: its right is -y
	const float bone[3][4] = { { 1, 0, 0, 100 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } };
	const float vieworg[3] = { 0, 0, 0 }, viewright[3] = { 0, -1, 0 };
	float right[3], up[3], st[2];
	SPS_ChromeAxes( bone, vieworg, viewright, right, up );
	const float toview[3] = { -1, 0, 0 }, side[3] = { 0, -1, 0 }, down[3] = { 0, 0, -1 }, top[3] = { 0, 0, 1 };
	SPS_ChromeCoords( toview, right, up, st );		// the middle of a 64 x 64 texture
	NEAR( st[0], 32, 0.01 );
	NEAR( st[1], 32, 0.01 );
	SPS_ChromeCoords( side, right, up, st );
	NEAR( st[0], 64, 0.01 );
	NEAR( st[1], 32, 0.01 );
	SPS_ChromeCoords( down, right, up, st );
	NEAR( st[1], 64, 0.01 );
	SPS_ChromeCoords( top, right, up, st );
	NEAR( st[1], 0, 0.01 );

	// a turned bone: the same picture for the same normal in the world, and the light turns with it
	srand( 4321 );
	for ( int i = 0; i < 2000; i++ )
	{
		const float at[3] = { (float)( rand() % 2000 - 1000 ) + 0.5f, (float)( rand() % 2000 - 1000 ), (float)( rand() % 2000 - 1000 ) };
		float turned[3][4], plain[3][4];
		Rotation( rand() % 628 / 100.0f, rand() % 628 / 100.0f, rand() % 628 / 100.0f, at, turned );
		Rotation( 0, 0, 0, at, plain );
		float n[3] = { (float)( rand() % 200 - 100 ), (float)( rand() % 200 - 100 ), (float)( rand() % 200 - 99 ) + 0.5f };
		const float len = sqrtf( n[0] * n[0] + n[1] * n[1] + n[2] * n[2] );
		for ( int k = 0; k < 3; k++ )
			n[k] /= len;
		float local[3];
		SPS_BoneLight( turned, n, local );	// the world's normal as the bone has it

		float r2[3], u2[3], st2[2];
		SPS_ChromeAxes( plain, vieworg, viewright, right, up );
		SPS_ChromeAxes( turned, vieworg, viewright, r2, u2 );
		SPS_ChromeCoords( n, right, up, st );
		SPS_ChromeCoords( local, r2, u2, st2 );
		NEAR( st[0], st2[0], 0.02 );
		NEAR( st[1], st2[1], 0.02 );
		CHECK( st[0] >= -0.01f && st[0] <= 64.01f && st[1] >= -0.01f && st[1] <= 64.01f );

		const float light[3] = { 0.6f, 0.0f, -0.8f };
		float bonelight[3];
		SPS_BoneLight( turned, light, bonelight );
		NEAR( bonelight[0] * local[0] + bonelight[1] * local[1] + bonelight[2] * local[2],
			light[0] * n[0] + light[1] * n[1] + light[2] * n[2], 1e-5 );
	}
}

//--------------------------------------------------------- view

static float Random( float from, float to ) { return from + ( to - from ) * ( rand() % 10001 ) / 10000.0f; }

static bool InBox( const sps_box_t &b, const float *p, double slack )
{
	for ( int a = 0; a < 3; a++ )
	{
		double d = 0, len = 0;
		for ( int k = 0; k < 3; k++ )
		{
			d += ( p[k] - b.center[k] ) * (double)b.axis[a][k];
			len += (double)b.axis[a][k] * b.axis[a][k];
		}
		if ( fabs( d ) > len + slack * sqrt( len ) )
			return false;
	}
	return true;
}

static void TestView()
{
	srand( 99 );
	int outside = 0, seen = 0;
	for ( int i = 0; i < 3000; i++ )
	{
		// a prop: turned, scaled, its points anywhere around its origin
		const float at[3] = { Random( -2000, 2000 ), Random( -2000, 2000 ), Random( -500, 500 ) };
		float bone[3][4], points[ 40 ][5];
		Rotation( Random( 0, 6.28f ), Random( 0, 6.28f ), Random( 0, 6.28f ), at, bone );
		const float scale = i % 3 ? 1.0f : Random( 0.03f, 4.0f );
		for ( int a = 0; a < 3; a++ )
			for ( int k = 0; k < 3; k++ )
				bone[a][k] *= scale;
		for ( int n = 0; n < 40; n++ )
		{
			const float v[3] = { Random( -200, 300 ), Random( -10, 40 ), Random( 0, 128 ) };
			for ( int k = 0; k < 3; k++ )
				points[n][k] = v[0] * bone[k][0] + v[1] * bone[k][1] + v[2] * bone[k][2] + bone[k][3];
		}
		sps_box_t box, mirrored, back;
		SPS_BoxAround( points[0], 40, 5, bone, &box );
		for ( int n = 0; n < 40; n++ )
			CHECK( InBox( box, points[n], 0.02 ) );
		CHECK( sqrtf( box.axis[1][0] * box.axis[1][0] + box.axis[1][1] * box.axis[1][1] + box.axis[1][2] * box.axis[1][2] ) <= 25.1f * scale );

		// a view (OpenGL's matrices, columns first): what a plane test leaves out has no point in the view
		const float eye[3] = { Random( -500, 500 ), Random( -500, 500 ), Random( -100, 100 ) };
		float look[3][4];
		Rotation( Random( 0, 6.28f ), Random( -1, 1 ), 0, eye, look );	// columns: forward, left, up
		float modelview[16] = { 0 }, projection[16] = { 0 };
		for ( int k = 0; k < 3; k++ )
		{
			modelview[ k * 4 ] = -look[k][1];
			modelview[ k * 4 + 1 ] = look[k][2];
			modelview[ k * 4 + 2 ] = -look[k][0];
			modelview[ 12 ] += look[k][1] * eye[k];
			modelview[ 13 ] -= look[k][2] * eye[k];
			modelview[ 14 ] += look[k][0] * eye[k];
		}
		modelview[15] = 1;
		projection[0] = 1.0f / 1.2f;
		projection[5] = 1.0f / 0.7f;
		projection[10] = -( 4096.0f + 4.0f ) / ( 4096.0f - 4.0f );
		projection[11] = -1;
		projection[14] = -2.0f * 4096.0f * 4.0f / ( 4096.0f - 4.0f );
		float view[16], planes[5][4];
		SPS_ViewMatrix( projection, modelview, view );
		SPS_ViewPlanes( view, planes );
		const bool out = SPS_BoxOutside( planes, &box );
		outside += out;
		bool any = false;
		for ( int n = 0; n < 40; n++ )
		{
			double e[3];
			for ( int r = 0; r < 3; r++ )
				e[r] = modelview[r] * (double)points[n][0] + modelview[ 4 + r ] * (double)points[n][1] + modelview[ 8 + r ] * (double)points[n][2] + modelview[ 12 + r ];
			any |= -e[2] > 4.01 && fabs( e[0] ) < -e[2] * 1.2 * 0.9999 && fabs( e[1] ) < -e[2] * 0.7 * 0.9999;
		}
		seen += any;
		CHECK( !( any && out ) );

		// a mirror: the reflected points are in the reflected box, twice is the box again
		const int axis = i % 3;
		const float plane = Random( -300, 300 );
		SPS_BoxReflect( &box, axis, plane, &mirrored );
		points[0][axis] = 2 * plane - points[0][axis];
		CHECK( InBox( mirrored, points[0], 0.05 ) );
		SPS_BoxReflect( &mirrored, axis, plane, &back );
		NEAR( back.center[axis], box.center[axis], 0.01 );
		CHECK( back.axis[2][axis] == box.axis[2][axis] );
	}
	CHECK( outside > 1000 && seen > 300 );	// all of it happens
}

//--------------------------------------------------------- the parts outside a box

static bool Anywhere( const float * ) { return true; }
static bool Nowhere( const float * ) { return false; }
static bool East( const float *p ) { return p[0] > 0; }

struct outside_test_t { float points[ 256 ][3]; int count; };

static void Outside( const std::vector<float> &v, bool ( *open )( const float * ), int max, outside_test_t *o )
{
	static const float mins[3] = { -64, -64, -64 }, maxs[3] = { 64, 64, 64 };
	std::vector<unsigned short> indices;
	for ( size_t i = 0; i < v.size() / 3; i++ )
		indices.push_back( (unsigned short)i );
	// exactly its room: AddressSanitizer sees a point too many
	std::vector<float> out( 3 * max );
	out.shrink_to_fit();
	o->count = SPS_PointsOutside( v.data(), 3, indices.data(), (int)indices.size(), mins, maxs, open, out.data(), max );
	CHECK( o->count >= 0 && o->count <= max );
	for ( int i = 0; i < o->count; i++ )
	{
		bool inside = true;
		for ( int k = 0; k < 3; k++ )
		{
			o->points[i][k] = out[ 3 * i + k ];
			inside &= o->points[i][k] >= mins[k] && o->points[i][k] <= maxs[k];
		}
		CHECK( !inside && open( o->points[i] ) );
	}
}

static void TestOutside()
{
	outside_test_t o;

	// nothing of it is outside
	Outside( { -64, 0, -64, 64, 0, -64, 64, 0, 64 }, Anywhere, 128, &o );
	CHECK( o.count == 0 );

	// a wing across the box: a strip 32 units wide from -400 to 400
	const std::vector<float> wing = { -400, 0, 10, 400, 0, 10, 400, 32, 10, -400, 0, 10, 400, 32, 10, -400, 32, 10 };
	Outside( wing, Anywhere, 128, &o );
	for ( float x = -399; x < 400; x += 6 )
	{
		if ( fabsf( x ) < 70 )
			continue;
		bool near = false;	// one near every place of it, all of them on it
		for ( int i = 0; i < o.count; i++ )
			near |= fabsf( o.points[i][0] - x ) <= 40;
		CHECK( near );
	}
	for ( int i = 0; i < o.count; i++ )
		CHECK( fabsf( o.points[i][2] - 10 ) < 0.01f && o.points[i][1] > -0.01f && o.points[i][1] < 32.01f );
	CHECK( o.count >= 20 && o.count <= 60 );
	const int all = o.count;
	Outside( wing, East, 128, &o );
	CHECK( o.count > all / 3 && o.count < all );
	Outside( wing, Nowhere, 128, &o );
	CHECK( o.count == 0 );

	// a large one: fewer points, still all over it
	std::vector<float> hall;
	for ( int x = -8; x < 8; x++ )
	{
		for ( int y = -8; y < 8; y++ )
		{
			const float a = x * 500.0f, b = y * 500.0f;
			const float quad[] = { a, b, 300, a + 500, b, 300, a + 500, b + 500, 300, a, b, 300, a + 500, b + 500, 300, a, b + 500, 300 };
			hall.insert( hall.end(), quad, quad + 18 );
		}
	}
	for ( int max : { 128, 64, 16 } )
	{
		Outside( hall, Anywhere, max, &o );
		CHECK( o.count > max / 8 );
		int quarters = 0;
		for ( int i = 0; i < o.count; i++ )
			quarters |= 1 << ( ( o.points[i][0] > 0 ) + 2 * ( o.points[i][1] > 0 ) );
		CHECK( quarters == 15 );
	}
	Outside( hall, Nowhere, 128, &o );
	CHECK( o.count == 0 );

	// what no model has: no size, no number, too far out, an index list that is cut off
	const float inf = INFINITY, nan = NAN;
	Outside( { 200, 0, 0, 200, 0, 0, 200, 0, 0 }, Anywhere, 128, &o );
	CHECK( o.count == 1 );
	Outside( { nan, 0, 0, 200, 0, 0, 200, 5, 0, inf, 0, 0, 200, 0, 0, 200, 5, 0, 1e30f, 0, 0, -1e30f, 0, 0, 200, 5, 0 }, Anywhere, 128, &o );
	CHECK( o.count == 0 );
	Outside( { -65000, -65000, 100, 65000, -65000, 100, 0, 65000, 100 }, Anywhere, 128, &o );
	CHECK( o.count > 16 );
	Outside( { 200, 0, 0, 220, 0, 0 }, Anywhere, 128, &o );
	CHECK( o.count == 0 );
}

// a wall 10 units thick at x 90: solid below y 0, a sky brush up to y 50, open over it; and behind it a slanted floor
static void TestSight()
{
	const sps_plane_t planes[] = {
		{ { 1, 0, 0 }, 100, 0, {} }, { { 1, 0, 0 }, 90, 0, {} }, { { 0, 1, 0 }, 0, 1, {} }, { { 0, 1, 0 }, 50, 1, {} },
		{ { 0, 0.6f, 0.8f }, -80, 3, {} } };
	const sps_node_t nodes[] = { { 0, { 4, 1 } }, { 1, { 2, -1 } }, { 2, { 3, -2 } }, { 3, { -1, -6 } }, { 4, { -3, -2 } } };
	const auto sight = [&]( float ax, float ay, float az, float bx, float by, float bz )
	{
		const float a[3] = { ax, ay, az }, b[3] = { bx, by, bz };
		const bool r = SPS_InSight( nodes, 0, 4, planes, a, b );
		CHECK( r == SPS_InSight( nodes, 0, 4, planes, b, a ) );
		return r;
	};
	CHECK( sight( 0, 60, 0, 200, 60, 0 ) );		// over the wall, into water
	CHECK( !sight( 0, 25, 0, 200, 25, 0 ) );	// through the sky brush
	CHECK( !sight( 0, -10, 0, 200, -10, 0 ) );	// through the wall
	CHECK( sight( 0, -10, 0, 85, 25, 0 ) );		// before it
	CHECK( sight( 0, 20, 0, 200, 100, 0 ) );	// over it: at x 90 it is at y 56
	CHECK( !sight( 0, 0, 0, 200, 100, 0 ) );	// at x 90 it is at y 45, at 100 at 50
	CHECK( !sight( 95, 25, 0, 0, 25, 0 ) );		// from inside the sky brush
	CHECK( !sight( 150, 0, -101, 0, 60, 0 ) );	// from under the slanted floor
	CHECK( sight( 150, 0, -99, 150, 90, -99 ) );
	CHECK( sight( 30, 30, 30, 30, 30, 30 ) );	// one point
	const float a[3] = { 0, 60, 0 }, b[3] = { 200, 60, 0 };
	CHECK( !SPS_InSight( nodes, 0, 3, planes, a, b ) );	// a node that is not there
}

int main( int argc, char **argv )
{
	if ( argc == 3 && !strcmp( argv[1], "--model" ) )
	{
		const std::vector<unsigned char> model = Model();
		FILE *fp = fopen( argv[2], "wb" );
		if ( !fp || fwrite( model.data(), 1, model.size(), fp ) != model.size() )
			return 1;
		fclose( fp );
		return 0;
	}
	if ( argc == 4 && !strcmp( argv[1], "--walk" ) )
	{
		std::vector<unsigned char> d;
		FILE *fp = fopen( argv[2], "rb" );
		if ( !fp )
			return 1;
		unsigned char buf[65536];
		size_t n;
		while ( ( n = fread( buf, 1, sizeof( buf ), fp ) ) > 0 )
			d.insert( d.end(), buf, buf + n );
		fclose( fp );
		sps_mesh_t m;
		SPS_FirstMesh( &m );
		// the model itself holds the textures; a <model>T.mdl changes flags, never the walk
		std::vector<unsigned char> t = Model();
		const void *texhdr = ( (const studiohdr_t *)d.data() )->numtextures > 0 ? d.data() : t.data();
		while ( SPS_NextMesh( d.data(), texhdr, atoi( argv[3] ), 0, true, &m ) )
		{
			const short *cmd = m.tricmds;
			int c, k = 0;
			while ( ( c = *cmd++ ) != 0 )
				for ( c = abs( c ); c > 0; c--, cmd += 4, k++ )
					printf( "%d %d %d\n", m.entry + k, cmd[0], cmd[1] );
			if ( k != m.entries )
				return 1;
		}
		return 0;
	}

	TestFlags();
	TestWalk();
	TestIndices();
	TestGroups();
	TestView();
	TestOutside();
	TestSight();
	TestLight();
	TestChrome();
	printf( s_iFailed ? "static_props_studio: %d FAILED\n" : "static_props_studio: all passed\n", s_iFailed );
	return s_iFailed ? 1 : 0;
}
