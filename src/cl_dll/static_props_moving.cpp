//=========================================================
// SBO 2.4 env_static: an animated prop as the buffers hold it (see static_props_moving.h)
//=========================================================

#include "static_props_moving.h"

#include <algorithm>
#include <math.h>
#include <stddef.h>
#include <string.h>

// studio.h with plain types: this file is built without the SDK in tests/static_props_moving
typedef unsigned char byte;
typedef float vec3_t[3];
typedef float vec4_t[4];
#include "studio.h"

#define MAX_VERTICES	65535	// 16 bit indices

//--------------------------------------------------------- build

// a vertex of the triangle commands: two of them that are the same in all of this are one vertex
struct corner_t
{
	int			bone;
	const float	*point;
	int			normalBone;
	const float	*normal;	// NULL: nothing depends on it
	int			light;		// SPS_LIGHT_*
	bool		flat, chrome;
	float		s, t;

	bool SameShade( const corner_t &o ) const
	{
		return bone == o.bone && normal == o.normal && normalBone == o.normalBone && light == o.light && flat == o.flat && chrome == o.chrome;
	}
	bool Same( const corner_t &o ) const
	{
		return SameShade( o ) && point == o.point && s == o.s && t == o.t;
	}
	bool Before( const corner_t &o ) const
	{
		if ( chrome != o.chrome )
			return o.chrome;
		if ( bone != o.bone )
			return bone < o.bone;
		if ( light != o.light )
			return light < o.light;
		if ( flat != o.flat )
			return flat < o.flat;
		if ( normalBone != o.normalBone )
			return normalBone < o.normalBone;
		if ( normal != o.normal )
			return normal < o.normal;
		if ( point != o.point )
			return point < o.point;
		if ( s != o.s )
			return s < o.s;
		return t < o.t;
	}
};

static int Root( std::vector<int> &parent, int i )
{
	while ( parent[i] != i )
	{
		parent[i] = parent[ parent[i] ];
		i = parent[i];
	}
	return i;
}

static void Corners( const void *hdr, const void *texhdr, int body, int skin, std::vector<corner_t> &out )
{
	const byte *base = (const byte *)hdr;
	const int numbones = ( (const studiohdr_t *)hdr )->numbones;
	const mstudiotexture_t *tex = (const mstudiotexture_t *)( (const byte *)texhdr + ( (const studiohdr_t *)texhdr )->textureindex );
	sps_mesh_t m;
	SPS_FirstMesh( &m );
	while ( SPS_NextMesh( hdr, texhdr, body, skin, false, &m ) )
	{
		const mstudiomodel_t *sub = (const mstudiomodel_t *)m.submodel;
		const vec3_t *verts = (const vec3_t *)( base + sub->vertindex ), *norms = (const vec3_t *)( base + sub->normindex );
		const byte *vertbone = base + sub->vertinfoindex, *normbone = base + sub->norminfoindex;
		const float s = tex[ m.texture ].width > 0 ? 1.0f / tex[ m.texture ].width : 1.0f;
		const float t = tex[ m.texture ].height > 0 ? 1.0f / tex[ m.texture ].height : 1.0f;
		const short *cmds = m.tricmds;
		corner_t *c = &out[ m.entry ];
		int n;
		while ( ( n = *cmds++ ) != 0 )
		{
			for ( n = n < 0 ? -n : n; n > 0; n--, cmds += 4, c++ )
			{
				const int v = cmds[0] >= 0 && cmds[0] < sub->numverts ? cmds[0] : 0;
				const int i = cmds[1] >= 0 && cmds[1] < sub->numnorms ? cmds[1] : 0;
				c->bone = vertbone[v] < numbones ? vertbone[v] : 0;
				c->point = verts[v];
				c->light = m.draw.light;
				c->flat = m.draw.light != SPS_LIGHT_FULL && ( m.flags & STUDIO_NF_FLATSHADE ) != 0;
				c->chrome = m.draw.chrome;
				const bool normal = c->chrome || ( m.draw.light != SPS_LIGHT_FULL && !c->flat );
				c->normal = normal ? norms[i] : NULL;
				c->normalBone = normal && normbone[i] < numbones ? normbone[i] : c->bone;
				c->s = c->chrome ? s : cmds[2] * s;
				c->t = c->chrome ? t : cmds[3] * t;
			}
		}
	}
}

bool SPM_Build( const void *hdr, const void *texhdr, int body, int skin, spm_prop_t *out, bool chrome )
{
	*out = spm_prop_t();
	out->engineLight = false;
	out->chrome = 0;

	int triangles = 0, meshes = 0;
	sps_mesh_t m;
	SPS_FirstMesh( &m );
	while ( SPS_NextMesh( hdr, texhdr, body, skin, false, &m ) )
	{
		triangles += m.triangles;
		meshes++;
	}
	const int entries = SPS_BodyEntries( hdr, body );
	if ( entries <= 0 || entries > MAX_VERTICES || triangles <= 0 )
		return false;

	int numIndices = 0;
	out->indices.resize( triangles * 3 );
	out->groups.resize( meshes );
	const int numGroups = SPS_BuildGroups( hdr, texhdr, body, skin, false, &out->indices[0], &numIndices, &out->groups[0], meshes, chrome );
	if ( numGroups <= 0 )
		return false;
	out->groups.resize( numGroups );
	out->indices.resize( numIndices );

	// the vertices that triangles use, bone after bone, those of the chrome meshes at the end
	std::vector<corner_t> corners( entries );
	Corners( hdr, texhdr, body, skin, corners );
	std::vector<int> order( out->indices.begin(), out->indices.end() );
	std::sort( order.begin(), order.end() );
	order.erase( std::unique( order.begin(), order.end() ), order.end() );
	std::sort( order.begin(), order.end(), [&]( int a, int b ) { return corners[a].Before( corners[b] ); } );

	std::vector<unsigned short> number( entries );	// a corner's vertex
	std::vector<int> parent( MAXSTUDIOBONES );
	for ( int i = 0; i < MAXSTUDIOBONES; i++ )
		parent[i] = i;
	const corner_t *last = NULL;
	for ( size_t i = 0; i < order.size(); i++ )
	{
		const corner_t *c = &corners[ order[i] ];
		if ( !last || last->bone != c->bone || last->chrome != c->chrome )
		{
			spm_block_t b = spm_block_t();
			b.bone = c->bone;
			b.vertex = (int)out->shade.size();
			b.shade = (int)out->shades.size();
			out->blocks.push_back( b );
		}
		spm_block_t *b = &out->blocks.back();
		if ( !last || !last->SameShade( *c ) )
		{
			spm_shade_t s = spm_shade_t();
			s.bone = c->normalBone;
			for ( int k = 0; c->normal && k < 3; k++ )
				s.normal[k] = c->normal[k];
			s.light = c->light;
			s.flat = c->flat;
			out->shades.push_back( s );
			b->shades++;
			b->engineLight |= c->light != SPS_LIGHT_FULL;
			out->engineLight |= b->engineLight;
		}
		if ( !last || !last->Same( *c ) )
		{
			out->points.insert( out->points.end(), c->point, c->point + 3 );
			out->coords.push_back( c->s );
			out->coords.push_back( c->t );
			out->shade.push_back( (unsigned short)( out->shades.size() - 1 ) );
			b->vertices++;
		}
		number[ order[i] ] = (unsigned short)( out->shade.size() - 1 );
		if ( !c->chrome )
			out->chrome = (int)out->shade.size();
		last = c;
	}

	static const float same[3][4] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } };
	for ( size_t i = 0; i < out->blocks.size(); i++ )
	{
		spm_block_t *b = &out->blocks[i];
		SPS_BoxAround( &out->points[ b->vertex * 3 ], b->vertices, 3, same, &b->box );
	}

	// bones that share a triangle are one part
	for ( int i = 0; i + 2 < numIndices; i += 3 )
	{
		for ( int k = 1; k < 3; k++ )
			parent[ Root( parent, corners[ out->indices[ i + k ] ].bone ) ] = Root( parent, corners[ out->indices[i] ].bone );
	}
	std::vector<int> part( MAXSTUDIOBONES, -1 );
	int parts = 0;
	for ( size_t i = 0; i < out->blocks.size(); i++ )
	{
		int *n = &part[ Root( parent, out->blocks[i].bone ) ];
		if ( *n < 0 )
			*n = parts++;
		out->blocks[i].part = *n;
	}
	out->seen.assign( parts, 0 );

	// the triangles keep their order
	for ( int g = 0; g < numGroups; g++ )
	{
		out->firstRun.push_back( (int)out->runs.size() );
		const sps_group_t *group = &out->groups[g];
		for ( int i = group->first; i < group->first + group->count; i += 3 )
		{
			const int n = part[ Root( parent, corners[ out->indices[i] ].bone ) ];
			if ( i == group->first || out->runs.back().part != n )
			{
				const spm_run_t run = { i, 0, n };
				out->runs.push_back( run );
			}
			out->runs.back().count += 3;
		}
	}
	out->firstRun.push_back( (int)out->runs.size() );

	for ( int i = 0; i < numIndices; i++ )
		out->indices[i] = number[ out->indices[i] ];
	return true;
}

//--------------------------------------------------------- a view

static void Transform( const float m[3][4], const float *in, float *out )
{
	for ( int k = 0; k < 3; k++ )
		out[k] = in[0] * m[k][0] + in[1] * m[k][1] + in[2] * m[k][2] + m[k][3];
}

bool SPM_Cull( spm_prop_t *p, const float bones[][3][4], const float planes[5][4] )
{
	// a part is out of view when all of its bones' boxes are on the outer side of the same plane
	const size_t parts = p->seen.size();
	for ( size_t i = 0; i < parts; i++ )
		p->seen[i] = 31;
	for ( size_t i = 0; i < p->blocks.size(); i++ )
	{
		const spm_block_t *b = &p->blocks[i];
		unsigned char *outside = &p->seen[ b->part ];
		if ( !*outside )
			continue;
		const float ( *bone )[4] = bones[ b->bone ];
		sps_box_t box;
		Transform( bone, b->box.center, box.center );
		for ( int a = 0; a < 3; a++ )
		{
			for ( int k = 0; k < 3; k++ )
				box.axis[a][k] = b->box.axis[a][0] * bone[k][0] + b->box.axis[a][1] * bone[k][1] + b->box.axis[a][2] * bone[k][2];
		}
		*outside &= SPS_BoxOutsidePlanes( planes, &box );
	}
	bool any = false;
	for ( size_t i = 0; i < parts; i++ )
	{
		p->seen[i] = !p->seen[i];
		any |= p->seen[i] != 0;
	}
	return any;
}

void SPM_Points( const spm_prop_t *p, const float bones[][3][4], float *out )
{
	for ( size_t i = 0; i < p->blocks.size(); i++ )
	{
		const spm_block_t *b = &p->blocks[i];
		if ( !p->seen[ b->part ] )
			continue;
		const float *in = &p->points[ b->vertex * 3 ], *end = in + b->vertices * 3;
		float *to = out + b->vertex * 3;
		float m[3][4];	// here the compiler knows that the points do not change it
		memcpy( m, bones[ b->bone ], sizeof( m ) );
		for ( ; in < end; in += 3, to += 3 )
		{
			const float x = in[0], y = in[1], z = in[2];
			to[0] = x * m[0][0] + y * m[0][1] + z * m[0][2] + m[0][3];
			to[1] = x * m[1][0] + y * m[1][1] + z * m[1][2] + m[1][3];
			to[2] = x * m[2][0] + y * m[2][1] + z * m[2][2] + m[2][3];
		}
	}
}

bool SPM_Colors( spm_prop_t *p, spm_block_t *b, const float transforms[][3][4], const spm_light_t *light, float *out )
{
	float vec[3] = { 0, 0, 0 };
	if ( b->engineLight )
		SPS_BoneLight( transforms[ b->bone ], light->vec, vec );
	bool same = b->colors && b->gamma == light->made;
	if ( same && b->engineLight )
	{
		same = b->ambient == light->ambient && b->shadelight == light->shade;
		for ( int k = 0; k < 3; k++ )
			same = same && b->color[k] == light->color[k] && b->light[k] == vec[k];
		for ( int i = b->shade; same && i < b->shade + b->shades; i++ )
			same = p->shades[i].bone == b->bone;	// another bone may have moved
	}
	if ( same )
		return false;

	bool changed = !b->colors;
	for ( int k = 0; k < 3; k++ )
		changed |= b->engineLight && b->color[k] != light->color[k];
	for ( int i = b->shade; i < b->shade + b->shades; i++ )
	{
		spm_shade_t *s = &p->shades[i];
		float value;
		if ( s->light == SPS_LIGHT_FULL )
			value = SPS_FullLight( light->table );
		else
		{
			float other[3];
			const float *dir = vec;
			if ( s->bone != b->bone )
			{
				SPS_BoneLight( transforms[ s->bone ], light->vec, other );
				dir = other;
			}
			value = SPS_EngineLight( light->table, light->ambient, (float)light->shade, s->flat,
				s->normal[0] * dir[0] + s->normal[1] * dir[1] + s->normal[2] * dir[2] );
		}
		changed |= value != s->value;
		s->value = value;
	}
	b->colors = true;
	b->gamma = light->made;
	b->ambient = light->ambient;
	b->shadelight = light->shade;
	for ( int k = 0; k < 3; k++ )
	{
		b->color[k] = light->color[k];
		b->light[k] = vec[k];
	}
	if ( !changed )
		return false;

	for ( int i = b->vertex; i < b->vertex + b->vertices; i++, out += 3 )
	{
		const spm_shade_t *s = &p->shades[ p->shade[i] ];
		for ( int k = 0; k < 3; k++ )
			out[k] = s->light == SPS_LIGHT_FULL ? s->value : s->value * light->color[k];
	}
	return true;
}

void SPM_Stream( const spm_prop_t *p, const float bones[][3][4], const float transforms[][3][4], const spm_light_t *light, float *out )
{
	static std::vector<float> colors;	// of the shades, r g b each
	if ( colors.size() < p->shades.size() * 3 )
		colors.resize( p->shades.size() * 3 );
	const float full = SPS_FullLight( light->table );
	for ( size_t i = 0; i < p->blocks.size(); i++ )
	{
		const spm_block_t *b = &p->blocks[i];
		int bone = -1;	// the one vec is for
		float vec[3];
		for ( int n = b->shade; n < b->shade + b->shades; n++ )
		{
			const spm_shade_t *s = &p->shades[n];
			float *color = &colors[ n * 3 ];
			if ( s->light == SPS_LIGHT_FULL )
			{
				color[0] = color[1] = color[2] = full;
				continue;
			}
			if ( s->bone != bone )
			{
				bone = s->bone;
				SPS_BoneLight( transforms[ bone ], light->vec, vec );
			}
			const float value = SPS_EngineLight( light->table, light->ambient, (float)light->shade, s->flat,
				s->normal[0] * vec[0] + s->normal[1] * vec[1] + s->normal[2] * vec[2] );
			for ( int k = 0; k < 3; k++ )
				color[k] = value * light->color[k];
		}

		const float *in = &p->points[ b->vertex * 3 ];
		float m[3][4];
		memcpy( m, bones[ b->bone ], sizeof( m ) );
		for ( int v = b->vertex; v < b->vertex + b->vertices; v++, in += 3, out += 6 )
		{
			const float x = in[0], y = in[1], z = in[2];
			const float *color = &colors[ p->shade[v] * 3 ];
			out[0] = x * m[0][0] + y * m[0][1] + z * m[0][2] + m[0][3];
			out[1] = x * m[1][0] + y * m[1][1] + z * m[1][2] + m[1][3];
			out[2] = x * m[2][0] + y * m[2][1] + z * m[2][2] + m[2][3];
			out[3] = color[0];
			out[4] = color[1];
			out[5] = color[2];
		}
	}
}

void SPM_StreamChrome( const spm_prop_t *p, const float transforms[][3][4], const float *vieworg, const float *viewright, float *out )
{
	float right[3], up[3], st[2] = { 0, 0 };
	int bone = -1;		// the one the axes are for
	int shade = -1;		// the one st is for: vertices with the same normal lie together
	for ( size_t v = p->chrome; v < p->shade.size(); v++, out += 2 )
	{
		if ( p->shade[v] != shade )
		{
			shade = p->shade[v];
			const spm_shade_t *s = &p->shades[ shade ];
			if ( s->bone != bone )
			{
				bone = s->bone;
				SPS_ChromeAxes( transforms[ bone ], vieworg, viewright, right, up );
			}
			SPS_ChromeCoords( s->normal, right, up, st );
		}
		out[0] = st[0] * p->coords[ v * 2 ];
		out[1] = st[1] * p->coords[ v * 2 + 1 ];
	}
}

int SPM_Ranges( const spm_prop_t *p, int group, int *first, int *count )
{
	int n = 0;
	for ( int i = p->firstRun[ group ]; i < p->firstRun[ group + 1 ]; i++ )
	{
		const spm_run_t *run = &p->runs[i];
		if ( !p->seen[ run->part ] )
			continue;
		if ( n && first[ n - 1 ] + count[ n - 1 ] == run->first )
			count[ n - 1 ] += run->count;
		else
		{
			first[n] = run->first;
			count[n++] = run->count;
		}
	}
	return n;
}
