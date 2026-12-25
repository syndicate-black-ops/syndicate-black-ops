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
