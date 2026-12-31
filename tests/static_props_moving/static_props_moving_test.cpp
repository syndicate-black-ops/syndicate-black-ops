// env_static animated props (src/cl_dll/static_props_moving.cpp): their triangles, texture coordinates and colors are
// those of the model's triangle commands, in the same order, whatever bones they are on; a view leaves out only what is
// outside of it; colors are made again when they change and only then. Monsters and players (studio_buffers.cpp) have the
// same vertices and colors made in one go, and their chrome meshes. Random models, and the model files given. Built
// with AddressSanitizer / UBSan by run_test.sh.
#include "static_props_moving.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char byte;
typedef float vec3_t[3];
typedef float vec4_t[4];
#include "studio.h"

static int s_iFailed;
#define CHECK( c ) do { if ( !( c ) ) { printf( "FAIL %s:%d %s\n", __FILE__, __LINE__, #c ); if ( ++s_iFailed > 20 ) exit( 1 ); } } while ( 0 )

static unsigned int s_iSeed = 1;
static int Random( int n ) { s_iSeed = s_iSeed * 1103515245u + 12345u; return (int)( ( s_iSeed >> 8 ) % (unsigned int)n ); }
static float RandomFloat( float a, float b ) { return a + ( b - a ) * Random( 100000 ) / 100000.0f; }

//--------------------------------------------------------- a model

struct Builder
{
	std::vector<unsigned char> d;
	void Align() { while ( d.size() % 4 ) d.push_back( 0 ); }
	int Add( const void *p, size_t n ) { Align(); const int at = (int)d.size(); d.insert( d.end(), (const byte *)p, (const byte *)p + n ); return at; }
	template <typename T> int Add( const std::vector<T> &v ) { return v.empty() ? 0 : Add( &v[0], v.size() * sizeof( T ) ); }
};

// rigid: a strip or fan is on one bone
static std::vector<unsigned char> Model( int bones, bool rigid )
{
	static const int flags[] = { 0, STUDIO_NF_FULLBRIGHT, STUDIO_NF_ADDITIVE, STUDIO_NF_MASKED, STUDIO_NF_FLATSHADE,
		STUDIO_NF_CHROME, STUDIO_NF_ADDITIVE | STUDIO_NF_FULLBRIGHT, 0 };
	const int textures = 8;
	Builder b;
	studiohdr_t hdr;
	memset( &hdr, 0, sizeof( hdr ) );
	b.Add( &hdr, sizeof( hdr ) );
	hdr.numbones = bones;

	std::vector<mstudiotexture_t> tex( textures );
	std::vector<short> refs;
	for ( int i = 0; i < textures; i++ )
	{
		memset( &tex[i], 0, sizeof( tex[i] ) );
		tex[i].flags = flags[i];
		tex[i].width = 64;
		tex[i].height = i == 3 ? 0 : 32;
		refs.push_back( (short)i );
	}
	hdr.numtextures = hdr.numskinref = textures;
	hdr.numskinfamilies = 1;
	hdr.textureindex = b.Add( tex );
	hdr.skinindex = b.Add( refs );

	std::vector<mstudiobodyparts_t> parts( 2 );
	int base = 1;
	for ( int p = 0; p < 2; p++ )
	{
		std::vector<mstudiomodel_t> subs( 2 );
		for ( int s = 0; s < 2; s++ )
		{
			mstudiomodel_t &sub = subs[s];
			memset( &sub, 0, sizeof( sub ) );
			std::vector<float> verts, norms;
			std::vector<byte> vertbone, normbone;
			sub.numverts = 12 + Random( 60 );
			sub.numnorms = 5 + Random( 30 );
			for ( int i = 0; i < sub.numverts; i++ )
			{
				for ( int k = 0; k < 3; k++ )
					verts.push_back( RandomFloat( -40, 40 ) );
				vertbone.push_back( (byte)( i * bones / sub.numverts ) );
			}
			for ( int i = 0; i < sub.numnorms; i++ )
			{
				float n[3] = { RandomFloat( -1, 1 ), RandomFloat( -1, 1 ), RandomFloat( 0.1f, 1 ) };
				const float l = sqrtf( n[0] * n[0] + n[1] * n[1] + n[2] * n[2] );
				for ( int k = 0; k < 3; k++ )
					norms.push_back( n[k] / l );
				normbone.push_back( (byte)Random( bones ) );
			}
			std::vector<mstudiomesh_t> meshes( Random( 7 ) );
			for ( size_t j = 0; j < meshes.size(); j++ )
			{
				std::vector<short> cmds;
				for ( int part = Random( 5 ); part > 0; part-- )
				{
					const int n = 3 + Random( 6 ), bone = vertbone[ Random( sub.numverts ) ];
					cmds.push_back( (short)( Random( 2 ) ? n : -n ) );
					for ( int i = 0; i < n; i++ )
					{
						int v = Random( sub.numverts );
						while ( rigid && vertbone[v] != bone )
							v = Random( sub.numverts );
						cmds.push_back( (short)v );
						cmds.push_back( (short)Random( sub.numnorms ) );
						cmds.push_back( (short)( Random( 4 ) * 16 ) );
						cmds.push_back( (short)( Random( 4 ) * 8 ) );
					}
				}
				cmds.push_back( 0 );
				memset( &meshes[j], 0, sizeof( meshes[j] ) );
				meshes[j].skinref = Random( textures );
				meshes[j].triindex = b.Add( cmds );
			}
			sub.nummesh = (int)meshes.size();
			sub.vertindex = b.Add( verts );
			sub.normindex = b.Add( norms );
			sub.vertinfoindex = b.Add( vertbone );
			sub.norminfoindex = b.Add( normbone );
			sub.meshindex = b.Add( meshes );
		}
		memset( &parts[p], 0, sizeof( parts[p] ) );
		parts[p].nummodels = 2;
		parts[p].base = base;
		base *= 2;
		parts[p].modelindex = b.Add( subs );
	}
	hdr.numbodyparts = 2;
	hdr.bodypartindex = b.Add( parts );
	b.Align();
	memcpy( &b.d[0], &hdr, sizeof( hdr ) );
	return b.d;
}

//--------------------------------------------------------- the check

struct corner_t
{
	float point[3], st[2], color[3];
};
// the triangles of a group as the model has them
struct drawn_t
{
	unsigned int texture;
	bool masked, additive, flat, chrome;
	std::vector<corner_t> corners;
};

static void Transform( const float m[3][4], const float *in, float *out )
{
	for ( int k = 0; k < 3; k++ )
		out[k] = in[0] * m[k][0] + in[1] * m[k][1] + in[2] * m[k][2] + m[k][3];
}

static const float s_ViewOrigin[3] = { 500, -200, 64 }, s_ViewRight[3] = { 0.6f, -0.8f, 0 };

// every triangle, corner by corner, from the triangle commands themselves; chrome: the chrome meshes too
static std::vector<drawn_t> Expected( const byte *hdr, int body, const float bones[][3][4], const spm_light_t &light, bool chrome = false )
{
	const mstudiotexture_t *tex = (const mstudiotexture_t *)( hdr + ( (const studiohdr_t *)hdr )->textureindex );
	std::vector<corner_t> entries;
	int triangles = 0, meshes = 0;
	sps_mesh_t m;
	SPS_FirstMesh( &m );
	while ( SPS_NextMesh( hdr, hdr, body, 0, false, &m ) )
	{
		const mstudiomodel_t *sub = (const mstudiomodel_t *)m.submodel;
		const vec3_t *verts = (const vec3_t *)( hdr + sub->vertindex ), *norms = (const vec3_t *)( hdr + sub->normindex );
		const byte *vertbone = hdr + sub->vertinfoindex, *normbone = hdr + sub->norminfoindex;
		const short *cmds = m.tricmds;
		int n;
		while ( ( n = *cmds++ ) != 0 )
		{
			for ( n = abs( n ); n > 0; n--, cmds += 4 )
			{
				corner_t c;
				Transform( bones[ vertbone[ cmds[0] ] ], verts[ cmds[0] ], c.point );
				c.st[0] = cmds[2] * ( tex[ m.texture ].width > 0 ? 1.0f / tex[ m.texture ].width : 1.0f );
				c.st[1] = cmds[3] * ( tex[ m.texture ].height > 0 ? 1.0f / tex[ m.texture ].height : 1.0f );
				float dir[3];
				SPS_BoneLight( bones[ normbone[ cmds[1] ] ], light.vec, dir );
				const float *normal = norms[ cmds[1] ];
				if ( m.draw.chrome )
				{
					float right[3], up[3];
					SPS_ChromeAxes( bones[ normbone[ cmds[1] ] ], s_ViewOrigin, s_ViewRight, right, up );
					SPS_ChromeCoords( normal, right, up, c.st );
					c.st[0] *= tex[ m.texture ].width > 0 ? 1.0f / tex[ m.texture ].width : 1.0f;
					c.st[1] *= tex[ m.texture ].height > 0 ? 1.0f / tex[ m.texture ].height : 1.0f;
				}
				const float l = SPS_EngineLight( light.table, light.ambient, (float)light.shade, ( m.flags & STUDIO_NF_FLATSHADE ) != 0,
					normal[0] * dir[0] + normal[1] * dir[1] + normal[2] * dir[2] );
				for ( int k = 0; k < 3; k++ )
					c.color[k] = m.draw.light == SPS_LIGHT_FULL ? SPS_FullLight( light.table ) : l * light.color[k];
				entries.push_back( c );
			}
		}
		triangles += m.triangles;
		meshes++;
	}
	std::vector<unsigned short> indices( triangles * 3 + 1 );
	std::vector<sps_group_t> groups( meshes + 1 );
	int numIndices = 0;
	const int n = SPS_BuildGroups( hdr, hdr, body, 0, false, &indices[0], &numIndices, &groups[0], meshes, chrome );
	std::vector<drawn_t> out;
	for ( int i = 0; i < n; i++ )
	{
		drawn_t d;
		d.texture = groups[i].texture;
		d.masked = groups[i].masked;
		d.additive = groups[i].additive;
		d.flat = groups[i].flat;
		d.chrome = groups[i].chrome;
		for ( int k = 0; k < groups[i].count; k++ )
			d.corners.push_back( entries[ indices[ groups[i].first + k ] ] );
		out.push_back( d );
	}
	return out;
}

static void RandomBones( float ( *bones )[3][4], int n )
{
	for ( int i = 0; i < n; i++ )
	{
		const float a = RandomFloat( 0, 6.2831853f ), b = RandomFloat( 0, 6.2831853f );
		const float m[3][3] = { { cosf( a ) * cosf( b ), -sinf( a ), cosf( a ) * sinf( b ) }, { sinf( a ) * cosf( b ), cosf( a ), sinf( a ) * sinf( b ) }, { -sinf( b ), 0, cosf( b ) } };
		for ( int k = 0; k < 3; k++ )
		{
			for ( int c = 0; c < 3; c++ )
				bones[i][k][c] = m[k][c];
			bones[i][k][3] = RandomFloat( -300, 300 );
		}
	}
}

static bool Near( const float *a, const float *b, int n, float d )
{
	for ( int i = 0; i < n; i++ )
	{
		if ( !( fabsf( a[i] - b[i] ) <= d ) )
			return false;
	}
	return true;
}

// the vertices of a monster in one go: every triangle, the chrome meshes too
static void CheckStream( const byte *hdr, int body, const float bones[][3][4], const spm_light_t &light )
{
	spm_prop_t p;
	const std::vector<drawn_t> expected = Expected( hdr, body, bones, light, true );
	if ( !SPM_Build( hdr, hdr, body, 0, &p, true ) )
	{
		CHECK( expected.empty() );
		return;
	}
	const int vertices = (int)p.shade.size();
	CHECK( p.chrome >= 0 && p.chrome <= vertices );
	std::vector<float> stream( vertices * 6 + 1, NAN ), coords( ( vertices - p.chrome ) * 2 + 1, NAN );
	stream.back() = coords.back() = 1234.0f;
	SPM_Stream( &p, bones, bones, &light, &stream[0] );
	SPM_StreamChrome( &p, bones, s_ViewOrigin, s_ViewRight, &coords[0] );
	CHECK( stream.back() == 1234.0f && coords.back() == 1234.0f );
	CHECK( expected.size() == p.groups.size() );
	for ( size_t g = 0; g < expected.size() && g < p.groups.size(); g++ )
	{
		const sps_group_t &group = p.groups[g];
		CHECK( expected[g].texture == group.texture && expected[g].chrome == group.chrome && expected[g].additive == group.additive && expected[g].flat == group.flat );
		CHECK( (int)expected[g].corners.size() == group.count && group.count > 0 );
		for ( size_t i = 0; i < expected[g].corners.size(); i++ )
		{
			const corner_t &c = expected[g].corners[i];
			const int v = p.indices[ group.first + i ];
			CHECK( v < vertices && ( v >= p.chrome ) == group.chrome );
			CHECK( Near( &stream[ v * 6 ], c.point, 3, 0.001f ) );
			CHECK( Near( &stream[ v * 6 + 3 ], c.color, 3, 0.00001f ) );
			CHECK( Near( group.chrome ? &coords[ ( v - p.chrome ) * 2 ] : &p.coords[ v * 2 ], c.st, 2, 0.00001f ) );
		}
	}
}

// one body in a few poses, seen from a few places; returns how many triangles the views left out
static int Check( const byte *hdr, int body, int *parts )
{
	const int bones = ( (const studiohdr_t *)hdr )->numbones;
	spm_prop_t p;
	const bool built = SPM_Build( hdr, hdr, body, 0, &p );
	static float pose[ MAXSTUDIOBONES ][3][4];
	int table[ SPS_GAMMA_ENTRIES ];
	SPS_BuildGammaTable( 2.5f, 2.5f, 0, table );
	float color[3] = { 1, 0.5f, 0.25f }, vec[3] = { 0, 0.6f, -0.8f };
	spm_light_t light = { table, 1, 40, 120, color, vec };
	RandomBones( pose, bones );
	CheckStream( hdr, body, pose, light );
	if ( !built )
	{
		CHECK( Expected( hdr, body, pose, light ).empty() );
		return 0;
	}
	*parts += (int)p.seen.size();
	if ( p.indices.empty() )
	{
		CHECK( p.shade.empty() );	// chrome meshes only: the client draws the prop as a model
		return 0;
	}
	CHECK( p.points.size() == p.shade.size() * 3 && p.coords.size() == p.shade.size() * 2 );
	CHECK( p.firstRun.size() == p.groups.size() + 1 );
	for ( size_t i = 0; i < p.indices.size(); i++ )
		CHECK( p.indices[i] < p.shade.size() );

	int left = 0;
	std::vector<float> points( p.points.size() ), colors( p.points.size() ), made( p.points.size() );
	for ( int view = 0; view < 12; view++ )
	{
		if ( view % 3 == 0 )
			RandomBones( pose, bones );
		if ( view == 5 )
			light.ambient = 90;
		if ( view == 7 )
			color[1] = 0.75f;
		if ( view == 9 )
		{
			SPS_BuildGammaTable( 2.2f, 2.5f, 0.5f, table );
			light.made++;
		}
		// planes of a view: all, or some cut through the model
		float planes[5][4];
		for ( int i = 0; i < 5; i++ )
		{
			float n[3] = { RandomFloat( -1, 1 ), RandomFloat( -1, 1 ), RandomFloat( -1, 1 ) };
			for ( int k = 0; k < 3; k++ )
				planes[i][k] = n[k];
			planes[i][3] = view % 4 == 0 ? 10000.0f : RandomFloat( -200, 400 );
		}

		CheckStream( hdr, body, pose, light );
		const bool any = SPM_Cull( &p, pose, planes );
		for ( size_t i = 0; i < points.size(); i++ )
			points[i] = NAN;	// a vertex that is drawn must have been written
		SPM_Points( &p, pose, &points[0] );
		for ( size_t i = 0; i < p.blocks.size(); i++ )
		{
			spm_block_t *b = &p.blocks[i];
			if ( !p.seen[ b->part ] )
				continue;
			if ( SPM_Colors( &p, b, pose, &light, &made[0] ) )
				memcpy( &colors[ b->vertex * 3 ], &made[0], b->vertices * 3 * sizeof( float ) );
			CHECK( !SPM_Colors( &p, b, pose, &light, &made[0] ) );
		}

		const std::vector<drawn_t> expected = Expected( hdr, body, pose, light );
		CHECK( expected.size() == p.groups.size() );
		bool drawn = false;
		for ( size_t g = 0; g < expected.size() && g < p.groups.size(); g++ )
		{
			const drawn_t &e = expected[g];
			const sps_group_t &group = p.groups[g];
			CHECK( e.texture == group.texture && e.masked == group.masked && e.additive == group.additive && e.flat == group.flat && e.chrome == group.chrome );
			CHECK( (int)e.corners.size() == group.count );
			std::vector<int> first( p.runs.size() + 1 ), count( p.runs.size() + 1 );
			const int n = SPM_Ranges( &p, (int)g, &first[0], &count[0] );
			std::vector<bool> shown( e.corners.size() );
			for ( int r = 0; r < n; r++ )
			{
				CHECK( count[r] > 0 && count[r] % 3 == 0 && first[r] >= group.first && first[r] + count[r] <= group.first + group.count );
				CHECK( r == 0 || first[r] > first[ r - 1 ] + count[ r - 1 ] );
				for ( int i = first[r]; i < first[r] + count[r]; i++ )
				{
					const corner_t &c = e.corners[ i - group.first ];
					const int v = p.indices[i];
					shown[ i - group.first ] = true;
					CHECK( Near( &points[ v * 3 ], c.point, 3, 0.001f ) );
					CHECK( Near( &p.coords[ v * 2 ], c.st, 2, 0 ) );
					CHECK( Near( &colors[ v * 3 ], c.color, 3, 0.00001f ) );
				}
				drawn = true;
			}
			for ( size_t i = 0; i < e.corners.size(); i += 3 )
			{
				if ( shown[i] )
					continue;
				left++;
				// one that is left out is wholly outside of a plane
				bool outside = false;
				for ( int k = 0; k < 5; k++ )
				{
					bool all = true;
					for ( int c = 0; c < 3; c++ )
					{
						const float *q = e.corners[ i + c ].point;
						all &= planes[k][0] * q[0] + planes[k][1] * q[1] + planes[k][2] * q[2] + planes[k][3] < 0.01f;
					}
					outside |= all;
				}
				CHECK( outside && view % 4 != 0 );
			}
		}
		CHECK( any || !drawn );
	}
	return left;
}

int main( int argc, char **argv )
{
	int left = 0, parts = 0, bodies = 0;
	for ( int i = 0; i < 400; i++ )
	{
		const std::vector<unsigned char> d = Model( 1 + Random( 12 ), i % 2 == 0 );
		for ( int body = 0; body < 4; body++, bodies++ )
			left += Check( &d[0], body, &parts );
	}
	CHECK( left > 1000 && parts > bodies );
	printf( "%d random bodies: %d parts, %d triangles left out\n", bodies, parts, left );

	for ( int i = 1; i < argc; i++ )
	{
		FILE *fp = fopen( argv[i], "rb" );
		CHECK( fp != NULL );
		if ( !fp )
			continue;
		std::vector<unsigned char> d;
		static unsigned char buf[ 65536 ];
		size_t n;
		while ( ( n = fread( buf, 1, sizeof( buf ), fp ) ) > 0 )
			d.insert( d.end(), buf, buf + n );
		fclose( fp );
		const studiohdr_t *hdr = (const studiohdr_t *)&d[0];
		if ( hdr->numtextures <= 0 )
		{
			printf( "%s: textures in another file, left out\n", argv[i] );
			continue;
		}
		const mstudiobodyparts_t *bp = (const mstudiobodyparts_t *)( &d[0] + hdr->bodypartindex );
		left = parts = 0;
		for ( int body = 0; body < bp->nummodels; body++ )
			left += Check( &d[0], body, &parts );
		printf( "%s: %d bodies, %d parts, %d triangles left out\n", argv[i], bp->nummodels, parts, left );
	}
	printf( s_iFailed ? "%d checks failed\n" : "ok\n", s_iFailed );
	return s_iFailed ? 1 : 0;
}
