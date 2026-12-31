//=========================================================
// SBO 2.3 env_static: how the meshes of a studio model are drawn and lit (see static_props_studio.h)
//=========================================================

#include "static_props_studio.h"

#include <math.h>
#include <stddef.h>

// studio.h with plain types: this file is built without the SDK in tests/static_props_light
typedef unsigned char byte;
typedef float vec3_t[3];
typedef float vec4_t[4];
#include "studio.h"

//--------------------------------------------------------- meshes

void SPS_MeshDraw( int flags, bool baked, sps_draw_t *out )
{
	out->masked = ( flags & STUDIO_NF_MASKED ) != 0;
	out->chrome = ( flags & STUDIO_NF_CHROME ) != 0;
	out->additive = ( flags & STUDIO_NF_ADDITIVE ) != 0;
	if ( flags & STUDIO_NF_FULLBRIGHT )
		out->light = SPS_LIGHT_FULL;
	else if ( out->additive || !baked )
		out->light = SPS_LIGHT_ENGINE;	// additive: a glow or a glass pane over the prop, not a surface the bake lights
	else
		out->light = SPS_LIGHT_BAKED;
	// full light has nothing to add; the engine's light for the model holds the dynamic lights already
	out->dynamic = out->light == SPS_LIGHT_BAKED;
	if ( baked )
		out->pass = out->additive ? 1 : 0;
	else
		out->pass = out->light == SPS_LIGHT_FULL ? 1 : 0;
}

// the submodel of a body part that the entity's body selects, NULL if the part has none
static const mstudiomodel_t *SubModel( const void *hdr, int part, int body )
{
	const byte *base = (const byte *)hdr;
	const mstudiobodyparts_t *bp = (const mstudiobodyparts_t *)( base + ( (const studiohdr_t *)hdr )->bodypartindex ) + part;
	if ( bp->nummodels <= 0 )
		return NULL;
	int index = ( body / ( bp->base > 0 ? bp->base : 1 ) ) % bp->nummodels;
	if ( index < 0 )
		index = 0;
	return (const mstudiomodel_t *)( base + bp->modelindex ) + index;
}

static int MeshEntries( const short *tricmds, int *triangles )
{
	int n = 0, t = 0, c;
	while ( ( c = *tricmds++ ) != 0 )
	{
		if ( c < 0 )
			c = -c;
		n += c;
		if ( c > 2 )
			t += c - 2;
		tricmds += 4 * c;
	}
	*triangles = t;
	return n;
}

int SPS_MeshIndices( const short *tricmds, int first, unsigned short *out )
{
	int n = 0, c;
	while ( ( c = *tricmds++ ) != 0 )
	{
		const bool fan = c < 0;
		if ( fan )
			c = -c;
		for ( int i = 0; i + 2 < c; i++ )
		{
			// a strip turns every other triangle around
			out[ n++ ] = (unsigned short)( first + ( fan ? 0 : ( i & 1 ) ? i + 1 : i ) );
			out[ n++ ] = (unsigned short)( first + ( fan ? i + 1 : ( i & 1 ) ? i : i + 1 ) );
			out[ n++ ] = (unsigned short)( first + i + 2 );
		}
		first += c;
		tricmds += 4 * c;
	}
	return n;
}

int SPS_BodyEntries( const void *hdr, int body )
{
	const byte *base = (const byte *)hdr;
	int n = 0, triangles;
	for ( int i = 0; i < ( (const studiohdr_t *)hdr )->numbodyparts; i++ )
	{
		const mstudiomodel_t *sub = SubModel( hdr, i, body );
		if ( !sub )
			continue;
		const mstudiomesh_t *pmesh = (const mstudiomesh_t *)( base + sub->meshindex );
		for ( int j = 0; j < sub->nummesh; j++ )
			n += MeshEntries( (const short *)( base + pmesh[j].triindex ), &triangles );
	}
	return n;
}

// the texture of a mesh with a skin; 0 for a number outside the model's tables
static int MeshTexture( const void *texhdr, int skin, int skinref )
{
	const studiohdr_t *phdr = (const studiohdr_t *)texhdr;
	if ( skinref < 0 || skinref >= phdr->numskinref )
		return 0;
	const short *refs = (const short *)( (const byte *)texhdr + phdr->skinindex );
	if ( skin > 0 && skin < phdr->numskinfamilies )
		refs += skin * phdr->numskinref;
	const int t = refs[ skinref ];
	return t >= 0 && t < phdr->numtextures ? t : 0;
}

void SPS_FirstMesh( sps_mesh_t *m )
{
	m->submodel = NULL;
	m->entry = m->entries = m->triangles = 0;
	m->part = m->index = -1;
}

bool SPS_NextMesh( const void *hdr, const void *texhdr, int body, int skin, bool baked, sps_mesh_t *m )
{
	const byte *base = (const byte *)hdr;
	const mstudiomodel_t *sub = (const mstudiomodel_t *)m->submodel;

	m->entry += m->entries;
	m->entries = 0;
	m->index++;
	while ( !sub || m->index >= sub->nummesh )
	{
		if ( ++m->part >= ( (const studiohdr_t *)hdr )->numbodyparts )
		{
			m->submodel = NULL;	// the end, also of the next call
			return false;
		}
		sub = SubModel( hdr, m->part, body );
		m->index = 0;
	}

	const mstudiomesh_t *pmesh = (const mstudiomesh_t *)( base + sub->meshindex ) + m->index;
	m->submodel = sub;
	m->mesh = pmesh;
	m->tricmds = (const short *)( base + pmesh->triindex );
	m->entries = MeshEntries( m->tricmds, &m->triangles );
	m->texture = MeshTexture( texhdr, skin, pmesh->skinref );
	m->flags = ( (const mstudiotexture_t *)( (const byte *)texhdr + ( (const studiohdr_t *)texhdr )->textureindex ) )[ m->texture ].flags;
	if ( !baked && hdr != texhdr )
		m->flags &= ~STUDIO_NF_FULLBRIGHT;	// StudioHasFullbright looks at the model's own textures only
	SPS_MeshDraw( m->flags, baked, &m->draw );
	return true;
}

int SPS_BuildGroups( const void *hdr, const void *texhdr, int body, int skin, bool baked,
	unsigned short *indices, int *numIndices, sps_group_t *groups, int max, bool chrome )
{
	int n = 0, count = 0;
	bool pass1 = false;
	for ( int pass = 0; pass < 2; pass++ )
	{
		if ( pass == 1 && !pass1 )
			break;
		bool additive = false;	// an additive mesh was drawn in this pass
		sps_mesh_t m;
		SPS_FirstMesh( &m );
		while ( SPS_NextMesh( hdr, texhdr, body, skin, baked, &m ) )
		{
			if ( m.draw.pass == 1 )
				pass1 = true;
			if ( m.draw.pass != pass )
				continue;
			const bool flat = !baked && additive && !m.draw.additive && m.draw.light == SPS_LIGHT_ENGINE;
			additive |= m.draw.additive;
			if ( m.triangles == 0 )
				continue;

			sps_group_t g;
			g.texture = (unsigned int)m.texture;
			g.first = n;
			g.count = 0;
			g.masked = m.draw.masked;
			g.additive = m.draw.additive;
			g.dynamic = m.draw.dynamic;
			g.flat = flat;
			g.chrome = m.draw.chrome;
			g.part = m.draw.chrome ? m.part : 0;
			g.mesh = m.draw.chrome ? m.index : 0;
			if ( !m.draw.chrome || chrome )
			{
				g.count = SPS_MeshIndices( m.tricmds, m.entry, indices + n );
				n += g.count;
			}

			sps_group_t *last = count ? &groups[ count - 1 ] : NULL;
			if ( last && !g.chrome && !last->chrome && last->texture == g.texture && last->masked == g.masked &&
				last->additive == g.additive && last->flat == g.flat )
			{
				last->count += g.count;
				continue;
			}
			if ( count >= max )
				return -1;
			groups[ count++ ] = g;
		}
	}
	*numIndices = n;
	return count;
}

//--------------------------------------------------------- light

void SPS_BuildGammaTable( float gamma, float lightgamma, float brightness, int *table )
{
	const float g = gamma != 0.0f ? 1.0f / gamma : 0.4f;
	float g3;	// the light that comes out as 0.125: a higher brightness lifts the dark end
	if ( brightness <= 0.0f )
		g3 = 0.125f;
	else if ( brightness > 1.0f )
		g3 = 0.05f;
	else
		g3 = (float)( 0.125 - brightness * brightness * 0.075 );

	for ( int i = 0; i < SPS_GAMMA_ENTRIES; i++ )
	{
		double f = (float)pow( i / 1023.0, (double)lightgamma );
		if ( brightness > 1.0f )
			f *= brightness;
		if ( f <= g3 )
			f = f / g3 * 0.125;
		else
			f = (float)( ( f - g3 ) / ( 1.0 - g3 ) * 0.875 + 0.125 );
		const int v = (int)( pow( f, (double)g ) * 1023.0 );
		table[i] = v < 0 ? 0 : ( v > 1023 ? 1023 : v );
	}
}

// the engine's v_lambert1: how far its light wraps around a model
#define ENGINE_LAMBERT	1.4953241348266602

float SPS_EngineLight( const int *table, int ambient, float shade, bool flatshade, float lightcos )
{
	double illum = ambient;
	if ( flatshade )
		illum += shade * 0.8;
	else
	{
		// the light's direction points away from the light: a cosine of -1 faces it
		if ( lightcos > 1.0f )
			lightcos = 1.0f;
		illum += shade;
		const float c = (float)( ( lightcos + ( ENGINE_LAMBERT - 1.0 ) ) / ENGINE_LAMBERT );
		if ( c > 0.0f )
			illum -= shade * c;
	}

	int i;
	const float f = (float)illum;
	if ( f <= 0.0f )
		i = 0;
	else if ( f > 255.0f )
		i = 1020;
	else
		i = (int)( f * 4.0f );
	return (float)( table[i] * ( 1.0 / 1023.0 ) );
}

float SPS_FullLight( const int *table )
{
	return SPS_EngineLight( table, 255, 255.0f, true, 0.0f );
}

void SPS_BoneLight( const float transform[3][4], const float *lightvec, float *out )
{
	for ( int k = 0; k < 3; k++ )
		out[k] = lightvec[0] * transform[0][k] + lightvec[1] * transform[1][k] + lightvec[2] * transform[2][k];
}

//--------------------------------------------------------- chrome

static void Cross( const float *a, const float *b, float *out )
{
	out[0] = a[1] * b[2] - a[2] * b[1];
	out[1] = a[2] * b[0] - a[0] * b[2];
	out[2] = a[0] * b[1] - a[1] * b[0];
}

static void Normalize( float *v )
{
	const float length = sqrtf( v[0] * v[0] + v[1] * v[1] + v[2] * v[2] );
	if ( length != 0.0f )
	{
		const float s = 1.0f / length;
		v[0] *= s;
		v[1] *= s;
		v[2] *= s;
	}
}

void SPS_ChromeAxes( const float transform[3][4], const float *vieworg, const float *viewright, float *right, float *up )
{
	// from the view to the bone, and the two axes across it
	float dir[3], a[3], b[3];
	for ( int k = 0; k < 3; k++ )
		dir[k] = transform[k][3] - vieworg[k];
	Normalize( dir );
	Cross( dir, viewright, a );
	Normalize( a );
	Cross( a, dir, b );
	Normalize( b );

	// as the bone's normals see them
	SPS_BoneLight( transform, a, up );
	SPS_BoneLight( transform, b, right );
}

void SPS_ChromeCoords( const float *normal, const float *right, const float *up, float *st )
{
	// the engine keeps them as whole 1/1024 texels
	const double s = (double)normal[0] * right[0] + (double)normal[1] * right[1] + (double)normal[2] * right[2];
	const double t = (double)normal[0] * up[0] + (double)normal[1] * up[1] + (double)normal[2] * up[2];
	st[0] = (int)( ( s + 1.0 ) * 32.0 * 1024.0 ) / 1024.0f;
	st[1] = (int)( ( t + 1.0 ) * 32.0 * 1024.0 ) / 1024.0f;
}

//--------------------------------------------------------- view

void SPS_BoxAround( const float *points, int count, int stride, const float transform[3][4], sps_box_t *out )
{
	float axis[3][3], mins[3] = { 0, 0, 0 }, maxs[3] = { 0, 0, 0 };
	for ( int a = 0; a < 3; a++ )
	{
		for ( int k = 0; k < 3; k++ )
			axis[a][k] = transform[k][a];
		Normalize( axis[a] );
	}
	for ( int i = 0; i < count; i++, points += stride )
	{
		for ( int a = 0; a < 3; a++ )
		{
			const float d = points[0] * axis[a][0] + points[1] * axis[a][1] + points[2] * axis[a][2];
			if ( i == 0 || d < mins[a] )
				mins[a] = d;
			if ( i == 0 || d > maxs[a] )
				maxs[a] = d;
		}
	}
	for ( int k = 0; k < 3; k++ )
	{
		out->center[k] = 0;
		for ( int a = 0; a < 3; a++ )
		{
			out->center[k] += axis[a][k] * ( mins[a] + maxs[a] ) * 0.5f;
			out->axis[a][k] = axis[a][k] * ( maxs[a] - mins[a] ) * 0.5f;
		}
	}
}

void SPS_BoxReflect( const sps_box_t *box, int axis, float plane, sps_box_t *out )
{
	*out = *box;
	out->center[axis] = 2.0f * plane - box->center[axis];
	for ( int a = 0; a < 3; a++ )
		out->axis[a][axis] = -box->axis[a][axis];
}

void SPS_ViewMatrix( const float *projection, const float *modelview, float *view )
{
	for ( int c = 0; c < 4; c++ )
	{
		for ( int r = 0; r < 4; r++ )
		{
			float v = 0;
			for ( int k = 0; k < 4; k++ )
				v += projection[ k * 4 + r ] * modelview[ c * 4 + k ];
			view[ c * 4 + r ] = v;
		}
	}
}

void SPS_ViewPlanes( const float *view, float planes[5][4] )
{
	// inside: -w <= x, x <= w, -w <= y, y <= w, -w <= z
	for ( int c = 0; c < 4; c++ )
	{
		const float x = view[ c * 4 ], y = view[ c * 4 + 1 ], z = view[ c * 4 + 2 ], w = view[ c * 4 + 3 ];
		planes[0][c] = w + x;
		planes[1][c] = w - x;
		planes[2][c] = w + y;
		planes[3][c] = w - y;
		planes[4][c] = w + z;
	}
}

// how far the box reaches to the inner side of a plane; less than 0: it is outside
static float BoxInside( const float *p, const sps_box_t *box )
{
	float d = p[0] * box->center[0] + p[1] * box->center[1] + p[2] * box->center[2] + p[3];
	for ( int a = 0; a < 3; a++ )
		d += fabsf( p[0] * box->axis[a][0] + p[1] * box->axis[a][1] + p[2] * box->axis[a][2] );
	return d;
}

bool SPS_BoxOutside( const float planes[5][4], const sps_box_t *box )
{
	for ( int i = 0; i < 5; i++ )
	{
		if ( BoxInside( planes[i], box ) < 0 )
			return true;
	}
	return false;
}

unsigned char SPS_BoxOutsidePlanes( const float planes[5][4], const sps_box_t *box )
{
	unsigned char outside = 0;
	for ( int i = 0; i < 5; i++ )
	{
		if ( BoxInside( planes[i], box ) < 0 )
			outside |= 1 << i;
	}
	return outside;
}

//--------------------------------------------------------- the parts outside a box

#define GRID_CELL		32.0f		// units
#define GRID_LIMIT		65536.0f	// nothing of a map is farther out
#define GRID_CUTS		4096		// triangles are cut this often before the cells get wider
#define GRID_HASH		1024

struct outside_t
{
	const float	*mins, *maxs;
	bool		( *open )( const float *point );
	float		*out;
	int			count, max, cuts;
	float		cell;
	int			cells[ GRID_HASH ];	// the number of the point in a cell + 1, 0: none
};

static bool InBox( const outside_t *o, const float *p )
{
	return p[0] >= o->mins[0] && p[0] <= o->maxs[0] && p[1] >= o->mins[1] && p[1] <= o->maxs[1] && p[2] >= o->mins[2] && p[2] <= o->maxs[2];
}

static float LengthSquared( const float *a, const float *b )
{
	const float d[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
	return d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
}

// The points of a triangle, one in the middle of every piece that is no longer than a cell. False: too many
static bool AddOutside( outside_t *o, const float *a, const float *b, const float *c )
{
	if ( InBox( o, a ) && InBox( o, b ) && InBox( o, c ) )
		return true;

	const float ab = LengthSquared( a, b ), bc = LengthSquared( b, c ), ca = LengthSquared( c, a );
	const float *from = ab >= bc && ab >= ca ? a : bc >= ca ? b : c;	// its longest side starts here
	const float *to = from == a ? b : from == b ? c : a, *top = from == a ? c : from == b ? a : b;
	if ( LengthSquared( from, to ) > o->cell * o->cell )
	{
		if ( ++o->cuts > GRID_CUTS )
			return false;
		const float half[3] = { ( from[0] + to[0] ) * 0.5f, ( from[1] + to[1] ) * 0.5f, ( from[2] + to[2] ) * 0.5f };
		return AddOutside( o, from, half, top ) && AddOutside( o, half, to, top );
	}

	const float point[3] = { ( a[0] + b[0] + c[0] ) / 3.0f, ( a[1] + b[1] + c[1] ) / 3.0f, ( a[2] + b[2] + c[2] ) / 3.0f };
	if ( InBox( o, point ) )
		return true;
	int cell[3];
	for ( int k = 0; k < 3; k++ )
		cell[k] = (int)floorf( point[k] / o->cell );
	unsigned int slot = ( cell[0] * 73856093u ) ^ ( cell[1] * 19349663u ) ^ ( cell[2] * 83492791u );
	for ( slot %= GRID_HASH; o->cells[ slot ]; slot = ( slot + 1 ) % GRID_HASH )
	{
		const float *p = o->out + 3 * ( o->cells[ slot ] - 1 );
		if ( (int)floorf( p[0] / o->cell ) == cell[0] && (int)floorf( p[1] / o->cell ) == cell[1] && (int)floorf( p[2] / o->cell ) == cell[2] )
			return true;
	}
	if ( !o->open( point ) )
		return true;
	if ( o->count >= o->max )
		return false;
	for ( int k = 0; k < 3; k++ )
		o->out[ 3 * o->count + k ] = point[k];
	o->cells[ slot ] = ++o->count;
	return true;
}

int SPS_PointsOutside( const float *points, int stride, const unsigned short *indices, int numIndices,
	const float *mins, const float *maxs, bool ( *open )( const float *point ), float *out, int max )
{
	static outside_t o;
	o.mins = mins;
	o.maxs = maxs;
	o.open = open;
	o.out = out;
	o.max = max < GRID_HASH / 2 ? max : GRID_HASH / 2;
	for ( o.cell = GRID_CELL; o.cell <= 2 * GRID_LIMIT; o.cell *= 2 )
	{
		o.count = o.cuts = 0;
		for ( int i = 0; i < GRID_HASH; i++ )
			o.cells[i] = 0;
		int i = 0;
		for ( ; i + 2 < numIndices; i += 3 )
		{
			const float *corner[3];
			bool valid = true;
			for ( int k = 0; k < 3; k++ )
			{
				corner[k] = points + stride * indices[ i + k ];
				valid &= fabsf( corner[k][0] ) < GRID_LIMIT && fabsf( corner[k][1] ) < GRID_LIMIT && fabsf( corner[k][2] ) < GRID_LIMIT;
			}
			if ( valid && !AddOutside( &o, corner[0], corner[1], corner[2] ) )
				break;
		}
		if ( i + 2 >= numIndices )
			break;
	}
	return o.count;
}

//--------------------------------------------------------- the line of sight

#define CONTENTS_SOLID		-2	// const.h
#define CONTENTS_SKY		-6

struct sight_t
{
	const sps_node_t	*nodes;
	const sps_plane_t	*planes;
	int					first, last;
};

static float PlaneDistance( const sps_plane_t *plane, const float *p )
{
	if ( plane->type < 3 )
		return p[ plane->type ] - plane->dist;
	return plane->normal[0] * p[0] + plane->normal[1] * p[1] + plane->normal[2] * p[2] - plane->dist;
}

static bool InSight( const sight_t *s, int num, const float *from, const float *to )
{
	while ( num >= 0 )
	{
		if ( num < s->first || num > s->last )
			return false;
		const sps_node_t *node = &s->nodes[ num ];
		const sps_plane_t *plane = &s->planes[ node->plane ];
		const float a = PlaneDistance( plane, from ), b = PlaneDistance( plane, to );
		const int side = a < 0;
		if ( side == ( b < 0 ) )
		{
			num = node->children[ side ];
			continue;
		}
		float cut[3];
		for ( int k = 0; k < 3; k++ )
			cut[k] = from[k] + ( to[k] - from[k] ) * ( a / ( a - b ) );
		return InSight( s, node->children[ side ], from, cut ) && InSight( s, node->children[ 1 - side ], cut, to );
	}
	return num != CONTENTS_SOLID && num != CONTENTS_SKY;
}

bool SPS_InSight( const sps_node_t *nodes, int first, int last, const sps_plane_t *planes, const float *from, const float *to )
{
	const sight_t s = { nodes, planes, first, last };
	return InSight( &s, first, from, to );
}
