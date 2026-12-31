//=========================================================
// SBO 2.3 env_static: how the meshes of a studio model are drawn and lit, for the props the client draws itself
// (static_props_light.cpp, static_props_draw.cpp). The rules and formulas are those of the engine's OpenGL studio code
// (the flags of a mesh's texture, the light of a normal, the chrome texture coordinates) and of the gamma table it
// builds, so that such a mesh looks as it does when the engine draws it. No engine state, no OpenGL and no SDK types
// here: tests/static_props_light runs it alone with AddressSanitizer / UBSan.
//
// A model is passed as the address of its data (studiohdr_t).
//=========================================================

#if !defined( STATIC_PROPS_STUDIO_H )
#define STATIC_PROPS_STUDIO_H

//--------------------------------------------------------- meshes

enum
{
	SPS_LIGHT_BAKED,	// the colors the bake has for the mesh
	SPS_LIGHT_FULL,		// full light (SPS_FullLight): the texture as it is
	SPS_LIGHT_ENGINE,	// the light the engine has for the whole model (SPS_EngineLight)
};

// how a mesh of a prop is drawn, by the flags of its texture (STUDIO_NF_*)
struct sps_draw_t
{
	int		light;		// SPS_LIGHT_*
	bool	masked;		// alpha test: only texels with an alpha over 0.5
	bool	chrome;		// texture coordinates from the normal and the view (SPS_ChromeCoords)
	bool	additive;	// blended one plus one, no depth writes
	bool	dynamic;	// gets the light of dynamic lights in a pass of its own (StudioDrawBakedPropDynamic)
	int		pass;		// 0 or 1: the meshes of pass 1 are drawn after all of pass 0. With baked light the additive
						// ones; with the engine's light the fullbright ones (StudioRenderFullbright's second pass)
};
// baked: the prop has baked light (else the engine's one light sample is all there is)
void SPS_MeshDraw( int flags, bool baked, sps_draw_t *out );

// the vertices of the triangle commands of every mesh a body shows, whatever its texture: the entries of a baked
// record (scripts/bake_prop_lighting.py Studio.walk)
int SPS_BodyEntries( const void *hdr, int body );

// one mesh that a body shows, in the order they are drawn, which is the order of the baked record
struct sps_mesh_t
{
	const void	*submodel;		// mstudiomodel_t
	const void	*mesh;			// mstudiomesh_t
	const short	*tricmds;		// its triangle commands
	int			entry;			// the baked record's entry of its first vertex
	int			entries;		// the vertices of its triangle commands
	int			triangles;		// and the triangles they make
	int			texture;		// its texture with the skin: a number in the header with the textures
	int			flags;			// STUDIO_NF_* of that texture
	sps_draw_t	draw;
	int			part, index;	// the walk: the body part, the mesh in its submodel
};
void SPS_FirstMesh( sps_mesh_t *m );	// before the first SPS_NextMesh
// the next mesh, false after the last one; texhdr: the header that holds the textures (hdr, or that of <model>T.mdl:
// without baked light such a model has no fullbright textures, docs/MODEL_FULLBRIGHT.md); baked: as SPS_MeshDraw
bool SPS_NextMesh( const void *hdr, const void *texhdr, int body, int skin, bool baked, sps_mesh_t *m );

// The strips and fans of a mesh as a list of triangles, 3 indices each: the vertices of its triangle commands in their
// order, the first one numbered first. The corner that gives a flat shaded triangle its color is the last of the three,
// as in the strip or fan. Returns the number of indices; out has room for 3 * triangles.
int SPS_MeshIndices( const short *tricmds, int first, unsigned short *out );

// triangles of a prop that are drawn with one texture and one state
struct sps_group_t
{
	unsigned int texture;	// its number in the header with the textures; for drawing: its OpenGL name
	int		first, count;	// indices
	bool	masked, additive, dynamic;	// as sps_draw_t
	bool	flat;			// one color per triangle, its last corner's: what the engine does with the lit meshes after an
							// additive one
	bool	chrome;			// its texture coordinates follow the view: a group for each such mesh, without indices (count 0) when
							// the mesh is sent by hand
	int		part, mesh;		// a chrome mesh: sps_mesh_t's part and index
};
// The meshes a body shows as groups of triangles, in the order they are drawn: pass 0, then pass 1, each in the order of
// the model. The indices count the vertices of the triangle commands of all meshes, as the baked record does; there is
// room for 3 * the meshes' triangles. chrome: indices for the chrome meshes too. Returns the number of groups, -1 when
// there are more than max.
int SPS_BuildGroups( const void *hdr, const void *texhdr, int body, int skin, bool baked,
	unsigned short *indices, int *numIndices, sps_group_t *groups, int max, bool chrome = false );

//--------------------------------------------------------- light

#define SPS_GAMMA_ENTRIES	1024

// the engine's light gamma table: what a light of i / 1023 is drawn as, 0 - 1023. gamma, lightgamma and brightness are
// the cvars of these names (the engine keeps them in their limits itself)
void SPS_BuildGammaTable( float gamma, float lightgamma, float brightness, int *table );

// the engine's light (0 - 1, without the light's color) for a normal: the ambient and shade light it has for the model
// (alight_t) and the cosine between the normal and the light's direction; flatshade: STUDIO_NF_FLATSHADE
float SPS_EngineLight( const int *table, int ambient, float shade, bool flatshade, float lightcos );

// the most light the engine draws a texture with (0 - 1), what a fullbright texture gets
float SPS_FullLight( const int *table );

// the light's direction as a bone's normals see it (the engine's r_blightvec); transform: the bone's light transform
void SPS_BoneLight( const float transform[3][4], const float *lightvec, float *out );

//--------------------------------------------------------- chrome

// the axes a bone's chrome lies along, from the bone's light transform, the view's origin and its right vector
void SPS_ChromeAxes( const float transform[3][4], const float *vieworg, const float *viewright, float *right, float *up );

// the chrome texture coordinates of a normal, in texels
void SPS_ChromeCoords( const float *normal, const float *right, const float *up, float *st );

//--------------------------------------------------------- view

// a box as a prop stands: its center and half of its three edges
struct sps_box_t
{
	float	center[3], axis[3][3];
};
// The box around points (stride floats apart) with the edges along the columns of transform (a prop's rotation matrix,
// with or without its scale)
void SPS_BoxAround( const float *points, int count, int stride, const float transform[3][4], sps_box_t *out );
// the box behind a mirror at p[axis] = plane
void SPS_BoxReflect( const sps_box_t *box, int axis, float plane, sps_box_t *out );

// OpenGL's projection and modelview matrices as one (columns first, as they are)
void SPS_ViewMatrix( const float *projection, const float *modelview, float *view );
// The left, right, bottom, top and near planes of a view: a point is on the inner side of p when
// p[0] * x + p[1] * y + p[2] * z + p[3] >= 0
void SPS_ViewPlanes( const float *view, float planes[5][4] );
// is the box wholly outside of one of them?
bool SPS_BoxOutside( const float planes[5][4], const sps_box_t *box );
// and outside of which ones? A bit for each
unsigned char SPS_BoxOutsidePlanes( const float planes[5][4], const sps_box_t *box );

// Points on the parts of triangles (three indices each into points, stride floats apart) that lie outside a box: at most
// one in every cell of a grid, the cells 32 units wide or as much more as max points need. Only those that open says yes
// to. Returns how many; out has room for 3 * max floats.
int SPS_PointsOutside( const float *points, int stride, const unsigned short *indices, int numIndices,
	const float *mins, const float *maxs, bool ( *open )( const float *point ), float *out, int max );

// a node and a plane of a map's point hull, as in the .bsp file and in the engine's hull_t
struct sps_node_t
{
	int		plane;
	short	children[2];	// in front of the plane and behind it: a node, or a leaf's contents (negative)
};
struct sps_plane_t
{
	float	normal[3];
	float	dist;
	unsigned char type;		// 0 to 2: the plane stands on this axis
	unsigned char pad[3];
};
// Is one point in sight of another: is there nothing of the map on the line between them, neither a wall nor a sky brush?
// The nodes from first to last, the tree starts with first.
bool SPS_InSight( const sps_node_t *nodes, int first, int last, const sps_plane_t *planes, const float *from, const float *to );

#endif // STATIC_PROPS_STUDIO_H
