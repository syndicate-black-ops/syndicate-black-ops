//=========================================================
// SBO 2.4 env_static: an animated prop as the buffers hold it (static_props_draw.cpp). Its triangles and texture
// coordinates never change; what a frame needs is where its bones have taken the vertices, and the engine's light on
// them. The vertices lie bone after bone, the bones that share a triangle are a part of the prop (one bird of a flock),
// and only the parts that a view shows are worked out and drawn. No engine state, no OpenGL and no SDK types here:
// tests/static_props_moving runs it alone with AddressSanitizer / UBSan.
//=========================================================

#if !defined( STATIC_PROPS_MOVING_H )
#define STATIC_PROPS_MOVING_H

#include <vector>

#include "static_props_studio.h"

// the light of a vertex: vertices of a bone with the same normal share it
struct spm_shade_t
{
	int		bone;		// of the normal
	float	normal[3];
	int		light;		// SPS_LIGHT_FULL or SPS_LIGHT_ENGINE
	bool	flat;		// STUDIO_NF_FLATSHADE
	float	value;		// 0 - 1
};

// the vertices of one bone
struct spm_block_t
{
	int		bone;
	int		vertex, vertices;	// its first one, and how many; those of chrome meshes are a block of their own
	int		shade, shades;
	bool	engineLight;		// some of its shades have the engine's light
	int		part;
	sps_box_t box;				// around them, as the bone sees them
	// what its colors were made of
	bool	colors;
	int		gamma, ambient, shadelight;
	float	color[3], light[3];
};

// triangles of a group that are drawn or left out together
struct spm_run_t
{
	int		first, count;		// indices
	int		part;
};

struct spm_prop_t
{
	std::vector<spm_block_t>	blocks;
	std::vector<spm_shade_t>	shades;
	std::vector<float>			points;		// a vertex as its bone sees it: x y z
	std::vector<float>			coords;		// its texture coordinates: s t; of a chrome mesh: what a texel is, SPM_StreamChrome
	std::vector<unsigned short>	shade;		// a number in shades
	std::vector<unsigned short>	indices;	// numbers of vertices, the first one 0
	std::vector<sps_group_t>	groups;		// texture: the number in the header with the textures
	std::vector<spm_run_t>		runs;		// of all groups, one after the other
	std::vector<int>			firstRun;	// of a group; one more at the end
	std::vector<unsigned char>	seen;		// a part: SPM_Cull's answer for the last view
	bool						engineLight;
	int							chrome;		// the first vertex of the chrome meshes, which come last
};

// the light sample of a prop
struct spm_light_t
{
	const int	*table;			// the light gamma table
	int			made;			// and its number: another table has another one
	int			ambient, shade;
	const float	*color, *vec;
};

// A body of a model with the engine's light (no baked one). chrome: its chrome meshes too, for SPM_StreamChrome (else they
// have a group without triangles). False: it shows nothing, or more than 65535 vertices
bool SPM_Build( const void *hdr, const void *texhdr, int body, int skin, spm_prop_t *out, bool chrome = false );

// Which parts does a view show? bones: the bones' transforms; planes: SPS_ViewPlanes. False: none of them
bool SPM_Cull( spm_prop_t *p, const float bones[][3][4], const float planes[5][4] );

// Where the vertices of the parts in view are now: x y z each, out has room for all vertices of the prop
void SPM_Points( const spm_prop_t *p, const float bones[][3][4], float *out );

// The colors of a block, r g b each, from its first vertex on. False: they are the same as after the last call.
// transforms: the bones' light transforms; out has room for the block's vertices
bool SPM_Colors( spm_prop_t *p, spm_block_t *b, const float transforms[][3][4], const spm_light_t *light, float *out );

// For a model that is another one in every frame (studio_buffers.cpp): all of its vertices where they are now with their
// colors, x y z r g b each; out has room for all of them
void SPM_Stream( const spm_prop_t *p, const float bones[][3][4], const float transforms[][3][4], const spm_light_t *light, float *out );
// and the texture coordinates of its chrome meshes, s t for each vertex from p->chrome on; the view's origin and right vector
void SPM_StreamChrome( const spm_prop_t *p, const float transforms[][3][4], const float *vieworg, const float *viewright, float *out );

// The triangles of a group that the view shows, as few ranges of indices as they need: first and count have room for the
// group's runs. Returns how many ranges
int SPM_Ranges( const spm_prop_t *p, int group, int *first, int *count );

#endif // STATIC_PROPS_MOVING_H
