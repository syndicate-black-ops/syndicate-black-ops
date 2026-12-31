//=========================================================
// SBO 2.3 env_static: the OpenGL buffers the props are drawn from (static_props_gl.cpp). A prop stands still, so its
// triangles, vertices and colors are put into buffers once and every frame draws them from there; what goes into them
// and when they are drawn is static_props_draw.cpp. No SDK types here.
//=========================================================

#if !defined( STATIC_PROPS_GL_H )
#define STATIC_PROPS_GL_H

#include "static_props_studio.h"

#define SPGL_MAX_VERTICES	65535	// of one prop
#define SPGL_VERTEX_FLOATS	5		// a vertex: x y z s t
#define SPGL_COLOR_FLOATS	3		// a color of it: r g b, 0 - 1
#define SPGL_POINT_FLOATS	3		// the place of an animated prop's vertex: x y z

// where a prop's data is
struct spgl_place_t
{
	int		chunk;			// the set of buffers
	int		vertex, index;	// its first vertex and its first index there
};

// Whether props can be drawn from buffers: a GL context with buffer objects (OpenGL 1.5 or the ARB extension).
// fresh: the context is another one than at the last call, what was in the buffers is gone.
bool StaticPropsGL_Available( bool *fresh );

// Room for a prop, filled with the two calls after it; false without memory. The indices are 16 bit numbers of
// vertices in the chunk (place vertex + n).
bool StaticPropsGL_Alloc( int vertices, int indices, spgl_place_t *out );
void StaticPropsGL_SetGeometry( const spgl_place_t *place, const float *vertices, int numVertices,
	const unsigned short *indices, int numIndices );
void StaticPropsGL_SetColors( const spgl_place_t *place, const float *colors, int numVertices );
// the same from a vertex of the prop on
void StaticPropsGL_SetColorsAt( const spgl_place_t *place, int vertex, const float *colors, int numVertices );
// a second color for each vertex, for the light pass; false without memory
bool StaticPropsGL_SetLight( const spgl_place_t *place, const float *colors, int numVertices );
// Every prop's room given back, the buffers deleted
void StaticPropsGL_FreeAll( void );
// how many sets of buffers there are, and their size
void StaticPropsGL_Usage( int *chunks, int *kbytes );

// Around the draws of one view: the state they change is read first and put back at the end
void StaticPropsGL_Begin( void );
// the state of a group and its texture
void StaticPropsGL_SetState( const sps_group_t *group );
// the triangles of a group
void StaticPropsGL_Draw( const sps_group_t *group, const spgl_place_t *place );

// Animated props (static_props_moving.h): their indices count the prop's own vertices, and every view that shows them
// brings the vertices' places, for all of its animated props together. Room for them, false without memory:
bool StaticPropsGL_StartPoints( int vertices );
// three floats for each vertex, from number vertex of all of them on
void StaticPropsGL_SetPoints( int vertex, const float *points, int vertices );
// Ranges of indices of such a prop; points: the number of its first vertex there
void StaticPropsGL_DrawMoving( const spgl_place_t *place, int points, const int *first, const int *count, int ranges );

// The models of a view that are no props (studio_buffers.cpp) bring their vertices with their colors, x y z r g b each, all
// of them together: Open gives memory for SPGL_STREAM_VERTICES of them (NULL: none), Close hands it to the card (false: it
// was lost). Then, between StaticPropsGL_Begin and End: Stream says that StaticPropsGL_Draw takes the indices and texture
// coordinates of a place for the vertices from number first on.
#define SPGL_STREAM_FLOATS		6
#define SPGL_STREAM_VERTICES	43690
float *StaticPropsGL_StreamOpen( void );
bool StaticPropsGL_StreamClose( void );
void StaticPropsGL_Stream( const spgl_place_t *place, int first );
// The next draws take their texture coordinates (s t) from the memory of Open too, the ones of vertex 0 at this byte; -1:
// from the place again
void StaticPropsGL_StreamCoords( const spgl_place_t *place, int offset );
// Another number than before: every place was given back
int StaticPropsGL_Made( void );

// From on to off the draws add light to triangles that are drawn already: with the second colors, blended one plus one,
// no depth writes, and black fog (the triangles have the fog's color)
void StaticPropsGL_LightPass( bool on );
void StaticPropsGL_End( void );

// The view being drawn: OpenGL's projection and modelview matrices
void StaticPropsGL_GetView( float *projection, float *modelview );

// Around the draws of a reflection: across the plane at p[axis] = plane (0 X, 1 Y, 2 Z)
void StaticPropsGL_PushMirror( int axis, float plane );
void StaticPropsGL_PopMirror( void );

#endif // STATIC_PROPS_GL_H
