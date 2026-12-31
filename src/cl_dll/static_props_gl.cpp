//=========================================================
// SBO 2.3 env_static: the props' triangles in OpenGL buffer objects (see static_props_gl.h).
//
// The buffers are made in sets ("chunks") of CHUNK_VERTICES vertices that the props fill one after the other: one
// buffer with the vertices and one with the indices, which never change, and one with the colors, which change with the
// light; one more with the colors of the light pass when a prop needs it. 16 bit indices reach every vertex of a chunk,
// so the array pointers are set once per chunk. An animated prop has its texture coordinates, colors and indices there
// too; where its vertices are comes with every view, in a buffer of its own (StaticPropsGL_StartPoints).
//
// The GL functions are looked up in the current context as mirror_gl.cpp does. The engine draws with client arrays in
// places: the array state is pushed and popped around the draws and the buffer bindings are put back.
//=========================================================

#include "static_props_gl.h"

#include <stddef.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#define PGL_APIENTRY APIENTRY
#else
#include <SDL2/SDL_video.h>
#define PGL_APIENTRY
#endif

typedef unsigned int	PGLenum;
typedef unsigned int	PGLuint;
typedef unsigned char	PGLboolean;
typedef int				PGLint;
typedef int				PGLsizei;
typedef float			PGLfloat;
typedef ptrdiff_t		PGLsizeiptr;

#define PGL_TEXTURE_2D						0x0DE1
#define PGL_TEXTURE_BINDING_2D				0x8069
#define PGL_TEXTURE0						0x84C0
#define PGL_MAX_TEXTURE_UNITS				0x84E2
#define PGL_TRIANGLES						0x0004
#define PGL_FLOAT							0x1406
#define PGL_UNSIGNED_SHORT					0x1403
#define PGL_ARRAY_BUFFER					0x8892
#define PGL_ELEMENT_ARRAY_BUFFER			0x8893
#define PGL_ARRAY_BUFFER_BINDING			0x8894
#define PGL_ELEMENT_ARRAY_BUFFER_BINDING	0x8895
#define PGL_WRITE_ONLY						0x88B9
#define PGL_STREAM_DRAW						0x88E0
#define PGL_STATIC_DRAW						0x88E4
#define PGL_DYNAMIC_DRAW					0x88E8
#define PGL_BUFFER_SIZE						0x8764
#define PGL_CLIENT_VERTEX_ARRAY_BIT			0x0002
#define PGL_VERTEX_ARRAY					0x8074
#define PGL_NORMAL_ARRAY					0x8075
#define PGL_COLOR_ARRAY						0x8076
#define PGL_INDEX_ARRAY						0x8077
#define PGL_TEXTURE_COORD_ARRAY				0x8078
#define PGL_EDGE_FLAG_ARRAY					0x8079
#define PGL_SHADE_MODEL						0x0B54
#define PGL_FLAT							0x1D00
#define PGL_SMOOTH							0x1D01
#define PGL_ALPHA_TEST						0x0BC0
#define PGL_ALPHA_TEST_FUNC					0x0BC1
#define PGL_ALPHA_TEST_REF					0x0BC2
#define PGL_GREATER							0x0204
#define PGL_BLEND							0x0BE2
#define PGL_BLEND_DST						0x0BE0
#define PGL_BLEND_SRC						0x0BE1
#define PGL_ONE								1
#define PGL_DEPTH_WRITEMASK					0x0B72
#define PGL_MATRIX_MODE						0x0BA0
#define PGL_MODELVIEW						0x1700
#define PGL_MODELVIEW_MATRIX				0x0BA6
#define PGL_PROJECTION_MATRIX				0x0BA7
#define PGL_FOG								0x0B60
#define PGL_FOG_COLOR						0x0B66

static struct
{
	// OpenGL 1.5
	void		( PGL_APIENTRY *GenBuffers )( PGLsizei n, PGLuint *buffers );
	void		( PGL_APIENTRY *DeleteBuffers )( PGLsizei n, const PGLuint *buffers );
	void		( PGL_APIENTRY *BindBuffer )( PGLenum target, PGLuint buffer );
	void		( PGL_APIENTRY *BufferData )( PGLenum target, PGLsizeiptr size, const void *data, PGLenum usage );
	void		( PGL_APIENTRY *BufferSubData )( PGLenum target, PGLsizeiptr offset, PGLsizeiptr size, const void *data );
	PGLboolean	( PGL_APIENTRY *IsBuffer )( PGLuint buffer );
	void		( PGL_APIENTRY *GetBufferParameteriv )( PGLenum target, PGLenum pname, PGLint *params );
	// (NULL: StaticPropsGL_StreamOpen gives nothing)
	void *		( PGL_APIENTRY *MapBuffer )( PGLenum target, PGLenum access );
	PGLboolean	( PGL_APIENTRY *UnmapBuffer )( PGLenum target );
	// 1.4 (NULL without it: one call for each range)
	void		( PGL_APIENTRY *MultiDrawElements )( PGLenum mode, const PGLsizei *count, PGLenum type, const void *const *indices, PGLsizei draws );
	// 1.3 (NULL without it: one texture unit)
	void		( PGL_APIENTRY *ClientActiveTexture )( PGLenum texture );
	// 1.1
	void		( PGL_APIENTRY *PushClientAttrib )( unsigned int mask );
	void		( PGL_APIENTRY *PopClientAttrib )( void );
	void		( PGL_APIENTRY *EnableClientState )( PGLenum array );
	void		( PGL_APIENTRY *DisableClientState )( PGLenum array );
	void		( PGL_APIENTRY *VertexPointer )( PGLint size, PGLenum type, PGLsizei stride, const void *pointer );
	void		( PGL_APIENTRY *ColorPointer )( PGLint size, PGLenum type, PGLsizei stride, const void *pointer );
	void		( PGL_APIENTRY *TexCoordPointer )( PGLint size, PGLenum type, PGLsizei stride, const void *pointer );
	void		( PGL_APIENTRY *DrawElements )( PGLenum mode, PGLsizei count, PGLenum type, const void *indices );
	void		( PGL_APIENTRY *BindTexture )( PGLenum target, PGLuint texture );
	void		( PGL_APIENTRY *Color4f )( PGLfloat r, PGLfloat g, PGLfloat b, PGLfloat a );
	void		( PGL_APIENTRY *ShadeModel )( PGLenum mode );
	void		( PGL_APIENTRY *Enable )( PGLenum cap );
	void		( PGL_APIENTRY *Disable )( PGLenum cap );
	PGLboolean	( PGL_APIENTRY *IsEnabled )( PGLenum cap );
	void		( PGL_APIENTRY *AlphaFunc )( PGLenum func, PGLfloat ref );
	void		( PGL_APIENTRY *BlendFunc )( PGLenum src, PGLenum dst );
	void		( PGL_APIENTRY *DepthMask )( PGLboolean flag );
	void		( PGL_APIENTRY *Fogfv )( PGLenum pname, const PGLfloat *params );
	void		( PGL_APIENTRY *GetIntegerv )( PGLenum pname, PGLint *params );
	void		( PGL_APIENTRY *GetFloatv )( PGLenum pname, PGLfloat *params );
	void		( PGL_APIENTRY *GetBooleanv )( PGLenum pname, PGLboolean *params );
	void		( PGL_APIENTRY *MatrixMode )( PGLenum mode );
	void		( PGL_APIENTRY *PushMatrix )( void );
	void		( PGL_APIENTRY *PopMatrix )( void );
	void		( PGL_APIENTRY *MultMatrixf )( const PGLfloat *m );
} qgl;

static void		*s_pContext = NULL;		// the context the pointers were looked up in
static bool		s_bAvailable = false;
static PGLint	s_iTexUnits = 1;

#define CHUNK_VERTICES	65536
#define CHUNK_INDICES	131072
#define VERTEX_BYTES	( CHUNK_VERTICES * SPGL_VERTEX_FLOATS * (int)sizeof( float ) )
#define COLOR_BYTES		( CHUNK_VERTICES * SPGL_COLOR_FLOATS * (int)sizeof( float ) )
#define INDEX_BYTES		( CHUNK_INDICES * (int)sizeof( unsigned short ) )
#define MAX_CHUNKS		64		// 4 million vertices

struct chunk_t
{
	PGLuint	vertexBuffer, colorBuffer, indexBuffer;
	PGLuint	lightBuffer;		// the colors of the light pass, 0: not made yet
	int		vertices, indices;	// given out
};
static chunk_t	s_Chunks[ MAX_CHUNKS ];
static int		s_iChunks = 0;

static PGLuint	s_iPoints = 0;		// the buffer with the places of the animated props' vertices, 0: not made yet
static int		s_iPointBytes = 0;	// and its size

#define STREAM_BYTES	( SPGL_STREAM_VERTICES * SPGL_STREAM_FLOATS * (int)sizeof( float ) )
// The buffers with the vertices of StaticPropsGL_Stream, 0: not made yet. Each view takes the next one: the card is done
// with it, and its memory can be had again without a wait
#define STREAMS		6
static PGLuint	s_iStreams[ STREAMS ];
static int		s_iStream = 0;		// the one in use
static int		s_iMade = 1;		// StaticPropsGL_Made

//--------------------------------------------------------- functions

static void *CurrentContext( void )
{
#ifdef _WIN32
	typedef HGLRC ( WINAPI *pfnGetCurrentContext )( void );
	static pfnGetCurrentContext s_pfn = NULL;
	if ( !s_pfn )
	{
		HMODULE gl = GetModuleHandleA( "opengl32.dll" );
		s_pfn = gl ? (pfnGetCurrentContext)GetProcAddress( gl, "wglGetCurrentContext" ) : NULL;
		if ( !s_pfn )
			return NULL;
	}
	return (void *)s_pfn();
#else
	return (void *)SDL_GL_GetCurrentContext();
#endif
}

static void *GetProc( const char *name )
{
#ifdef _WIN32
	HMODULE gl = GetModuleHandleA( "opengl32.dll" );
	if ( !gl )
		return NULL;

	// GL 1.1 functions are exported by opengl32.dll itself; wglGetProcAddress only knows the later ones
	FARPROC p = GetProcAddress( gl, name );
	if ( !p )
	{
		typedef PROC ( WINAPI *pfnGetProcAddress )( LPCSTR );
		pfnGetProcAddress wglGet = (pfnGetProcAddress)GetProcAddress( gl, "wglGetProcAddress" );
		PROC q = wglGet ? wglGet( name ) : NULL;
		// some drivers return small integers instead of NULL
		if ( q == (PROC)1 || q == (PROC)2 || q == (PROC)3 || q == (PROC)-1 )
			q = NULL;
		p = (FARPROC)q;
	}
	return (void *)p;
#else
	return SDL_GL_GetProcAddress( name );
#endif
}

template <typename T> static bool Resolve( T &fn, const char *name, const char *arb = NULL )
{
	fn = (T)GetProc( name );
	if ( !fn && arb )
		fn = (T)GetProc( arb );
	return fn != NULL;
}

static bool ResolveAll( void )
{
	if ( !( Resolve( qgl.GenBuffers, "glGenBuffers", "glGenBuffersARB" ) &&
		Resolve( qgl.DeleteBuffers, "glDeleteBuffers", "glDeleteBuffersARB" ) &&
		Resolve( qgl.BindBuffer, "glBindBuffer", "glBindBufferARB" ) &&
		Resolve( qgl.BufferData, "glBufferData", "glBufferDataARB" ) &&
		Resolve( qgl.BufferSubData, "glBufferSubData", "glBufferSubDataARB" ) &&
		Resolve( qgl.IsBuffer, "glIsBuffer", "glIsBufferARB" ) &&
		Resolve( qgl.GetBufferParameteriv, "glGetBufferParameteriv", "glGetBufferParameterivARB" ) &&
		Resolve( qgl.PushClientAttrib, "glPushClientAttrib" ) &&
		Resolve( qgl.PopClientAttrib, "glPopClientAttrib" ) &&
		Resolve( qgl.EnableClientState, "glEnableClientState" ) &&
		Resolve( qgl.DisableClientState, "glDisableClientState" ) &&
		Resolve( qgl.VertexPointer, "glVertexPointer" ) &&
		Resolve( qgl.ColorPointer, "glColorPointer" ) &&
		Resolve( qgl.TexCoordPointer, "glTexCoordPointer" ) &&
		Resolve( qgl.DrawElements, "glDrawElements" ) &&
		Resolve( qgl.BindTexture, "glBindTexture" ) &&
		Resolve( qgl.Color4f, "glColor4f" ) &&
		Resolve( qgl.ShadeModel, "glShadeModel" ) &&
		Resolve( qgl.Enable, "glEnable" ) &&
		Resolve( qgl.Disable, "glDisable" ) &&
		Resolve( qgl.IsEnabled, "glIsEnabled" ) &&
		Resolve( qgl.AlphaFunc, "glAlphaFunc" ) &&
		Resolve( qgl.BlendFunc, "glBlendFunc" ) &&
		Resolve( qgl.DepthMask, "glDepthMask" ) &&
		Resolve( qgl.Fogfv, "glFogfv" ) &&
		Resolve( qgl.GetIntegerv, "glGetIntegerv" ) &&
		Resolve( qgl.GetFloatv, "glGetFloatv" ) &&
		Resolve( qgl.GetBooleanv, "glGetBooleanv" ) &&
		Resolve( qgl.MatrixMode, "glMatrixMode" ) &&
		Resolve( qgl.PushMatrix, "glPushMatrix" ) &&
		Resolve( qgl.PopMatrix, "glPopMatrix" ) &&
		Resolve( qgl.MultMatrixf, "glMultMatrixf" ) ) )
		return false;

	Resolve( qgl.MapBuffer, "glMapBuffer", "glMapBufferARB" );
	Resolve( qgl.UnmapBuffer, "glUnmapBuffer", "glUnmapBufferARB" );
	Resolve( qgl.MultiDrawElements, "glMultiDrawElements", "glMultiDrawElementsEXT" );
	s_iTexUnits = 1;
	if ( Resolve( qgl.ClientActiveTexture, "glClientActiveTexture", "glClientActiveTextureARB" ) )
	{
		qgl.GetIntegerv( PGL_MAX_TEXTURE_UNITS, &s_iTexUnits );
		if ( s_iTexUnits < 1 )
			s_iTexUnits = 1;
		else if ( s_iTexUnits > 8 )
			s_iTexUnits = 8;
	}
	return true;
}

bool StaticPropsGL_Available( bool *fresh )
{
	*fresh = false;
	void *context = CurrentContext();
	if ( !context )
		return false;
	if ( context != s_pContext )
	{
		s_pContext = context;
		s_bAvailable = ResolveAll();
		s_iChunks = 0;	// they went with the old context
		s_iPoints = 0;
		memset( s_iStreams, 0, sizeof( s_iStreams ) );
		s_iMade++;
		*fresh = true;
	}
	else if ( s_iChunks && s_bAvailable && !qgl.IsBuffer( s_Chunks[0].vertexBuffer ) )
	{
		s_iChunks = 0;	// a new context at the old one's address
		s_iPoints = 0;
		memset( s_iStreams, 0, sizeof( s_iStreams ) );
		s_iMade++;
		*fresh = true;
	}
	return s_bAvailable;
}

//--------------------------------------------------------- buffers

bool StaticPropsGL_Alloc( int vertices, int indices, spgl_place_t *out )
{
	if ( !s_bAvailable || vertices <= 0 || vertices > SPGL_MAX_VERTICES || indices <= 0 || indices > CHUNK_INDICES )
		return false;

	int c = s_iChunks - 1;
	if ( c < 0 || s_Chunks[c].vertices + vertices > CHUNK_VERTICES || s_Chunks[c].indices + indices > CHUNK_INDICES )
	{
		if ( s_iChunks >= MAX_CHUNKS )
			return false;

		chunk_t *n = &s_Chunks[ s_iChunks ];
		PGLuint names[3] = { 0, 0, 0 };
		PGLint array = 0, element = 0;
		qgl.GenBuffers( 3, names );
		if ( !names[0] || !names[1] || !names[2] )
			return false;
		n->vertexBuffer = names[0];
		n->colorBuffer = names[1];
		n->indexBuffer = names[2];
		n->lightBuffer = 0;
		n->vertices = n->indices = 0;

		qgl.GetIntegerv( PGL_ARRAY_BUFFER_BINDING, &array );
		qgl.GetIntegerv( PGL_ELEMENT_ARRAY_BUFFER_BINDING, &element );
		qgl.BindBuffer( PGL_ARRAY_BUFFER, n->vertexBuffer );
		qgl.BufferData( PGL_ARRAY_BUFFER, VERTEX_BYTES, NULL, PGL_STATIC_DRAW );
		qgl.BindBuffer( PGL_ARRAY_BUFFER, n->colorBuffer );
		qgl.BufferData( PGL_ARRAY_BUFFER, COLOR_BYTES, NULL, PGL_DYNAMIC_DRAW );
		qgl.BindBuffer( PGL_ELEMENT_ARRAY_BUFFER, n->indexBuffer );
		qgl.BufferData( PGL_ELEMENT_ARRAY_BUFFER, INDEX_BYTES, NULL, PGL_STATIC_DRAW );
		qgl.BindBuffer( PGL_ARRAY_BUFFER, (PGLuint)array );
		qgl.BindBuffer( PGL_ELEMENT_ARRAY_BUFFER, (PGLuint)element );
		c = s_iChunks++;
	}

	out->chunk = c;
	out->vertex = s_Chunks[c].vertices;
	out->index = s_Chunks[c].indices;
	s_Chunks[c].vertices += vertices;
	s_Chunks[c].indices += indices;
	return true;
}

static void Upload( PGLenum target, PGLenum binding, PGLuint buffer, int offset, int size, const void *data )
{
	PGLint saved = 0;
	qgl.GetIntegerv( binding, &saved );
	qgl.BindBuffer( target, buffer );
	qgl.BufferSubData( target, offset, size, data );
	qgl.BindBuffer( target, (PGLuint)saved );
}

void StaticPropsGL_SetGeometry( const spgl_place_t *place, const float *vertices, int numVertices,
	const unsigned short *indices, int numIndices )
{
	const int vsize = SPGL_VERTEX_FLOATS * sizeof( float ), isize = sizeof( unsigned short );
	const chunk_t *c = &s_Chunks[ place->chunk ];
	Upload( PGL_ARRAY_BUFFER, PGL_ARRAY_BUFFER_BINDING, c->vertexBuffer, place->vertex * vsize, numVertices * vsize, vertices );
	Upload( PGL_ELEMENT_ARRAY_BUFFER, PGL_ELEMENT_ARRAY_BUFFER_BINDING, c->indexBuffer, place->index * isize, numIndices * isize, indices );
}

void StaticPropsGL_SetColorsAt( const spgl_place_t *place, int vertex, const float *colors, int numVertices )
{
	const int size = SPGL_COLOR_FLOATS * sizeof( float );
	Upload( PGL_ARRAY_BUFFER, PGL_ARRAY_BUFFER_BINDING, s_Chunks[ place->chunk ].colorBuffer, ( place->vertex + vertex ) * size, numVertices * size, colors );
}

void StaticPropsGL_SetColors( const spgl_place_t *place, const float *colors, int numVertices )
{
	StaticPropsGL_SetColorsAt( place, 0, colors, numVertices );
}

bool StaticPropsGL_StartPoints( int vertices )
{
	const int bytes = vertices * SPGL_POINT_FLOATS * sizeof( float );
	if ( !s_iPoints )
	{
		qgl.GenBuffers( 1, &s_iPoints );
		if ( !s_iPoints )
			return false;
		s_iPointBytes = 0;
	}
	if ( bytes > s_iPointBytes )
		s_iPointBytes = bytes;
	// new memory every time: the card may still be drawing from the last one
	PGLint saved = 0;
	qgl.GetIntegerv( PGL_ARRAY_BUFFER_BINDING, &saved );
	qgl.BindBuffer( PGL_ARRAY_BUFFER, s_iPoints );
	qgl.BufferData( PGL_ARRAY_BUFFER, s_iPointBytes, NULL, PGL_STREAM_DRAW );
	qgl.BindBuffer( PGL_ARRAY_BUFFER, (PGLuint)saved );
	return true;
}

void StaticPropsGL_SetPoints( int vertex, const float *points, int vertices )
{
	const int size = SPGL_POINT_FLOATS * sizeof( float );
	Upload( PGL_ARRAY_BUFFER, PGL_ARRAY_BUFFER_BINDING, s_iPoints, vertex * size, vertices * size, points );
}

bool StaticPropsGL_SetLight( const spgl_place_t *place, const float *colors, int numVertices )
{
	const int size = SPGL_COLOR_FLOATS * sizeof( float );
	chunk_t *c = &s_Chunks[ place->chunk ];
	if ( !c->lightBuffer )
	{
		PGLint saved = 0;
		qgl.GenBuffers( 1, &c->lightBuffer );
		if ( !c->lightBuffer )
			return false;
		qgl.GetIntegerv( PGL_ARRAY_BUFFER_BINDING, &saved );
		qgl.BindBuffer( PGL_ARRAY_BUFFER, c->lightBuffer );
		qgl.BufferData( PGL_ARRAY_BUFFER, COLOR_BYTES, NULL, PGL_DYNAMIC_DRAW );
		qgl.BindBuffer( PGL_ARRAY_BUFFER, (PGLuint)saved );
	}
	Upload( PGL_ARRAY_BUFFER, PGL_ARRAY_BUFFER_BINDING, c->lightBuffer, place->vertex * size, numVertices * size, colors );
	return true;
}

// is there a buffer of this name and size?
static bool HasSize( PGLuint buffer, int bytes )
{
	if ( !qgl.IsBuffer( buffer ) )
		return false;
	PGLint saved = 0, size = 0;
	qgl.GetIntegerv( PGL_ARRAY_BUFFER_BINDING, &saved );
	qgl.BindBuffer( PGL_ARRAY_BUFFER, buffer );
	qgl.GetBufferParameteriv( PGL_ARRAY_BUFFER, PGL_BUFFER_SIZE, &size );
	qgl.BindBuffer( PGL_ARRAY_BUFFER, (PGLuint)saved );
	return size == bytes;
}

void StaticPropsGL_FreeAll( void )
{
	// buffers of a context that is gone went with it, and their names may be others' in the new one: also when it is at the
	// old one's address
	if ( s_iChunks && s_bAvailable && CurrentContext() == s_pContext )
	{
		for ( int i = 0; i < s_iChunks; i++ )
		{
			const chunk_t *c = &s_Chunks[i];
			if ( !HasSize( c->vertexBuffer, VERTEX_BYTES ) || !HasSize( c->colorBuffer, COLOR_BYTES ) ||
				!HasSize( c->indexBuffer, INDEX_BYTES ) || ( c->lightBuffer && !HasSize( c->lightBuffer, COLOR_BYTES ) ) )
				continue;
			const PGLuint names[4] = { c->vertexBuffer, c->colorBuffer, c->indexBuffer, c->lightBuffer };
			qgl.DeleteBuffers( 4, names );	// a 0 is left out
		}
		if ( s_iPoints && HasSize( s_iPoints, s_iPointBytes ) )
			qgl.DeleteBuffers( 1, &s_iPoints );
		for ( int i = 0; i < STREAMS; i++ )
		{
			if ( s_iStreams[i] && HasSize( s_iStreams[i], STREAM_BYTES ) )
				qgl.DeleteBuffers( 1, &s_iStreams[i] );
		}
	}
	s_iChunks = 0;
	s_iPoints = 0;
	memset( s_iStreams, 0, sizeof( s_iStreams ) );
	s_iMade++;
}

int StaticPropsGL_Made( void )
{
	return s_iMade;
}

void StaticPropsGL_Usage( int *chunks, int *kbytes )
{
	*chunks = s_iChunks;
	*kbytes = s_iChunks * ( ( VERTEX_BYTES + INDEX_BYTES + COLOR_BYTES ) / 1024 );
	for ( int i = 0; i < s_iChunks; i++ )
		*kbytes += s_Chunks[i].lightBuffer ? COLOR_BYTES / 1024 : 0;
	*kbytes += s_iPoints ? s_iPointBytes / 1024 : 0;
	for ( int i = 0; i < STREAMS; i++ )
		*kbytes += s_iStreams[i] ? STREAM_BYTES / 1024 : 0;
}

//--------------------------------------------------------- drawing

// what was set before, and what the draws have set
static struct
{
	PGLint		arrayBuffer, elementBuffer, texture, alphaFunc, blendSrc, blendDst, shadeModel;
	PGLfloat	alphaRef, fogColor[4];
	PGLboolean	alphaTest, blend, depthMask, fog;
} s_Saved;

static struct
{
	int				chunk;		// of the pointers that are set; -1: none, or
	int				points;		// those of the animated prop with this first vertex, -1: none
	int				streamChunk;	// the indices of StaticPropsGL_Stream, -1: none
	unsigned int	texture;
	bool			masked, additive, flat;
	bool			light;		// the light pass
} s_Now;

void StaticPropsGL_Begin( void )
{
	s_Saved.arrayBuffer = s_Saved.elementBuffer = s_Saved.texture = 0;
	s_Saved.alphaFunc = PGL_GREATER;
	s_Saved.blendSrc = PGL_ONE;
	s_Saved.blendDst = 0;
	s_Saved.shadeModel = PGL_SMOOTH;
	s_Saved.alphaRef = 0.0f;
	s_Saved.depthMask = 1;
	qgl.GetIntegerv( PGL_ARRAY_BUFFER_BINDING, &s_Saved.arrayBuffer );
	qgl.GetIntegerv( PGL_ELEMENT_ARRAY_BUFFER_BINDING, &s_Saved.elementBuffer );
	qgl.GetIntegerv( PGL_TEXTURE_BINDING_2D, &s_Saved.texture );
	qgl.GetIntegerv( PGL_ALPHA_TEST_FUNC, &s_Saved.alphaFunc );
	qgl.GetFloatv( PGL_ALPHA_TEST_REF, &s_Saved.alphaRef );
	qgl.GetIntegerv( PGL_BLEND_SRC, &s_Saved.blendSrc );
	qgl.GetIntegerv( PGL_BLEND_DST, &s_Saved.blendDst );
	qgl.GetIntegerv( PGL_SHADE_MODEL, &s_Saved.shadeModel );
	qgl.GetBooleanv( PGL_DEPTH_WRITEMASK, &s_Saved.depthMask );
	s_Saved.alphaTest = qgl.IsEnabled( PGL_ALPHA_TEST );
	s_Saved.blend = qgl.IsEnabled( PGL_BLEND );

	// only the three arrays of a prop: one the engine left on would be read for our vertices
	qgl.PushClientAttrib( PGL_CLIENT_VERTEX_ARRAY_BIT );
	if ( qgl.ClientActiveTexture )
	{
		for ( int i = s_iTexUnits - 1; i > 0; i-- )
		{
			qgl.ClientActiveTexture( PGL_TEXTURE0 + i );
			qgl.DisableClientState( PGL_TEXTURE_COORD_ARRAY );
		}
		qgl.ClientActiveTexture( PGL_TEXTURE0 );
	}
	qgl.DisableClientState( PGL_NORMAL_ARRAY );
	qgl.DisableClientState( PGL_INDEX_ARRAY );
	qgl.DisableClientState( PGL_EDGE_FLAG_ARRAY );
	qgl.EnableClientState( PGL_VERTEX_ARRAY );
	qgl.EnableClientState( PGL_COLOR_ARRAY );
	qgl.EnableClientState( PGL_TEXTURE_COORD_ARRAY );

	qgl.Disable( PGL_ALPHA_TEST );
	qgl.AlphaFunc( PGL_GREATER, 0.5f );
	qgl.Disable( PGL_BLEND );
	qgl.BlendFunc( PGL_ONE, PGL_ONE );
	qgl.DepthMask( 1 );
	qgl.ShadeModel( PGL_SMOOTH );

	s_Now.chunk = s_Now.points = s_Now.streamChunk = -1;
	s_Now.texture = (unsigned int)s_Saved.texture;
	s_Now.masked = s_Now.additive = s_Now.flat = s_Now.light = false;
}

// a place in the bound buffer, as the pointer the draw functions take
static const void *BufferOffset( size_t bytes )
{
	return (const void *)bytes;
}

static void UseChunk( int chunk )
{
	const chunk_t *c = &s_Chunks[ chunk ];
	const PGLsizei stride = SPGL_VERTEX_FLOATS * sizeof( float );
	qgl.BindBuffer( PGL_ARRAY_BUFFER, c->vertexBuffer );
	qgl.VertexPointer( 3, PGL_FLOAT, stride, BufferOffset( 0 ) );
	qgl.TexCoordPointer( 2, PGL_FLOAT, stride, BufferOffset( 3 * sizeof( float ) ) );
	qgl.BindBuffer( PGL_ARRAY_BUFFER, s_Now.light ? c->lightBuffer : c->colorBuffer );
	qgl.ColorPointer( 3, PGL_FLOAT, SPGL_COLOR_FLOATS * sizeof( float ), BufferOffset( 0 ) );
	qgl.BindBuffer( PGL_ELEMENT_ARRAY_BUFFER, c->indexBuffer );
	s_Now.chunk = chunk;
	s_Now.points = -1;
}

void StaticPropsGL_SetState( const sps_group_t *g )
{
	if ( g->masked != s_Now.masked )
	{
		if ( g->masked )
			qgl.Enable( PGL_ALPHA_TEST );
		else
			qgl.Disable( PGL_ALPHA_TEST );
		s_Now.masked = g->masked;
	}
	const bool additive = g->additive || s_Now.light;
	if ( additive != s_Now.additive )
	{
		if ( additive )
			qgl.Enable( PGL_BLEND );
		else
			qgl.Disable( PGL_BLEND );
		qgl.DepthMask( additive ? 0 : 1 );
		s_Now.additive = additive;
	}
	if ( g->flat != s_Now.flat )
	{
		qgl.ShadeModel( g->flat ? PGL_FLAT : PGL_SMOOTH );
		s_Now.flat = g->flat;
	}
	if ( g->texture != s_Now.texture )
	{
		qgl.BindTexture( PGL_TEXTURE_2D, g->texture );
		s_Now.texture = g->texture;
	}
}

void StaticPropsGL_Draw( const sps_group_t *g, const spgl_place_t *place )
{
	if ( place->chunk != s_Now.chunk )
		UseChunk( place->chunk );
	qgl.DrawElements( PGL_TRIANGLES, g->count, PGL_UNSIGNED_SHORT, BufferOffset( ( place->index + g->first ) * sizeof( unsigned short ) ) );
}

void StaticPropsGL_DrawMoving( const spgl_place_t *place, int points, const int *first, const int *count, int ranges )
{
	if ( points != s_Now.points )
	{
		const chunk_t *c = &s_Chunks[ place->chunk ];
		const int stride = SPGL_VERTEX_FLOATS * sizeof( float ), color = SPGL_COLOR_FLOATS * sizeof( float ), point = SPGL_POINT_FLOATS * sizeof( float );
		qgl.BindBuffer( PGL_ARRAY_BUFFER, s_iPoints );
		qgl.VertexPointer( 3, PGL_FLOAT, point, BufferOffset( points * point ) );
		qgl.BindBuffer( PGL_ARRAY_BUFFER, c->vertexBuffer );
		qgl.TexCoordPointer( 2, PGL_FLOAT, stride, BufferOffset( place->vertex * stride + 3 * sizeof( float ) ) );
		qgl.BindBuffer( PGL_ARRAY_BUFFER, c->colorBuffer );
		qgl.ColorPointer( 3, PGL_FLOAT, color, BufferOffset( place->vertex * color ) );
		qgl.BindBuffer( PGL_ELEMENT_ARRAY_BUFFER, c->indexBuffer );
		s_Now.points = points;
		s_Now.chunk = -1;
	}
	while ( ranges > 0 )
	{
		const void *start[ 64 ];
		const int n = ranges < 64 ? ranges : 64;
		for ( int i = 0; i < n; i++ )
			start[i] = BufferOffset( ( place->index + first[i] ) * sizeof( unsigned short ) );
		if ( n > 1 && qgl.MultiDrawElements )
			qgl.MultiDrawElements( PGL_TRIANGLES, count, PGL_UNSIGNED_SHORT, start, n );
		else
		{
			for ( int i = 0; i < n; i++ )
				qgl.DrawElements( PGL_TRIANGLES, count[i], PGL_UNSIGNED_SHORT, start[i] );
		}
		first += n;
		count += n;
		ranges -= n;
	}
}

float *StaticPropsGL_StreamOpen( void )
{
	if ( !qgl.MapBuffer || !qgl.UnmapBuffer )
		return NULL;
	s_iStream = ( s_iStream + 1 ) % STREAMS;
	if ( !s_iStreams[ s_iStream ] )
		qgl.GenBuffers( 1, &s_iStreams[ s_iStream ] );
	if ( !s_iStreams[ s_iStream ] )
		return NULL;
	PGLint saved = 0;
	qgl.GetIntegerv( PGL_ARRAY_BUFFER_BINDING, &saved );
	qgl.BindBuffer( PGL_ARRAY_BUFFER, s_iStreams[ s_iStream ] );
	// new memory every time: the card may still be drawing from the last one
	qgl.BufferData( PGL_ARRAY_BUFFER, STREAM_BYTES, NULL, PGL_STREAM_DRAW );
	float *data = (float *)qgl.MapBuffer( PGL_ARRAY_BUFFER, PGL_WRITE_ONLY );
	qgl.BindBuffer( PGL_ARRAY_BUFFER, (PGLuint)saved );
	return data;
}

bool StaticPropsGL_StreamClose( void )
{
	PGLint saved = 0;
	qgl.GetIntegerv( PGL_ARRAY_BUFFER_BINDING, &saved );
	qgl.BindBuffer( PGL_ARRAY_BUFFER, s_iStreams[ s_iStream ] );
	const bool kept = qgl.UnmapBuffer( PGL_ARRAY_BUFFER ) != 0;
	qgl.BindBuffer( PGL_ARRAY_BUFFER, (PGLuint)saved );
	return kept;
}

void StaticPropsGL_Stream( const spgl_place_t *place, int first )
{
	const int size = SPGL_STREAM_FLOATS * sizeof( float ), stride = SPGL_VERTEX_FLOATS * sizeof( float );
	const chunk_t *c = &s_Chunks[ place->chunk ];
	qgl.BindBuffer( PGL_ARRAY_BUFFER, s_iStreams[ s_iStream ] );
	qgl.VertexPointer( 3, PGL_FLOAT, size, BufferOffset( first * size ) );
	qgl.ColorPointer( 3, PGL_FLOAT, size, BufferOffset( first * size + 3 * sizeof( float ) ) );
	qgl.BindBuffer( PGL_ARRAY_BUFFER, c->vertexBuffer );
	qgl.TexCoordPointer( 2, PGL_FLOAT, stride, BufferOffset( place->vertex * stride + 3 * sizeof( float ) ) );
	if ( place->chunk != s_Now.streamChunk )
		qgl.BindBuffer( PGL_ELEMENT_ARRAY_BUFFER, c->indexBuffer );
	s_Now.chunk = s_Now.streamChunk = place->chunk;	// StaticPropsGL_Draw keeps these pointers
	s_Now.points = -1;
}

void StaticPropsGL_StreamCoords( const spgl_place_t *place, int offset )
{
	const int stride = SPGL_VERTEX_FLOATS * sizeof( float );
	if ( offset >= 0 )
	{
		qgl.BindBuffer( PGL_ARRAY_BUFFER, s_iStreams[ s_iStream ] );
		qgl.TexCoordPointer( 2, PGL_FLOAT, 2 * sizeof( float ), BufferOffset( offset ) );
		return;
	}
	qgl.BindBuffer( PGL_ARRAY_BUFFER, s_Chunks[ place->chunk ].vertexBuffer );
	qgl.TexCoordPointer( 2, PGL_FLOAT, stride, BufferOffset( place->vertex * stride + 3 * sizeof( float ) ) );
}

void StaticPropsGL_LightPass( bool on )
{
	static const PGLfloat black[4] = { 0, 0, 0, 0 };
	if ( on == s_Now.light )
		return;
	s_Now.light = on;
	s_Now.chunk = s_Now.points = -1;	// the other colors
	if ( on )
	{
		s_Saved.fog = qgl.IsEnabled( PGL_FOG );
		if ( s_Saved.fog )
		{
			qgl.GetFloatv( PGL_FOG_COLOR, s_Saved.fogColor );
			qgl.Fogfv( PGL_FOG_COLOR, black );
		}
	}
	else if ( s_Saved.fog )
		qgl.Fogfv( PGL_FOG_COLOR, s_Saved.fogColor );
}

void StaticPropsGL_End( void )
{
	StaticPropsGL_LightPass( false );
	qgl.PopClientAttrib();
	qgl.BindBuffer( PGL_ARRAY_BUFFER, (PGLuint)s_Saved.arrayBuffer );
	qgl.BindBuffer( PGL_ELEMENT_ARRAY_BUFFER, (PGLuint)s_Saved.elementBuffer );
	qgl.Color4f( 1.0f, 1.0f, 1.0f, 1.0f );	// undefined after a draw with a color array

	if ( s_Now.texture != (unsigned int)s_Saved.texture )
		qgl.BindTexture( PGL_TEXTURE_2D, (PGLuint)s_Saved.texture );
	if ( s_Saved.alphaTest )
		qgl.Enable( PGL_ALPHA_TEST );
	else
		qgl.Disable( PGL_ALPHA_TEST );
	qgl.AlphaFunc( (PGLenum)s_Saved.alphaFunc, s_Saved.alphaRef );
	if ( s_Saved.blend )
		qgl.Enable( PGL_BLEND );
	else
		qgl.Disable( PGL_BLEND );
	qgl.BlendFunc( (PGLenum)s_Saved.blendSrc, (PGLenum)s_Saved.blendDst );
	qgl.DepthMask( s_Saved.depthMask );
	qgl.ShadeModel( (PGLenum)s_Saved.shadeModel );
}

void StaticPropsGL_GetView( float *projection, float *modelview )
{
	qgl.GetFloatv( PGL_PROJECTION_MATRIX, projection );
	qgl.GetFloatv( PGL_MODELVIEW_MATRIX, modelview );
}

void StaticPropsGL_PushMirror( int axis, float plane )
{
	PGLfloat m[16] = { 1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1 };
	m[ axis * 4 + axis ] = -1.0f;
	m[ 12 + axis ] = 2.0f * plane;

	PGLint mode = PGL_MODELVIEW;
	qgl.GetIntegerv( PGL_MATRIX_MODE, &mode );
	if ( mode != PGL_MODELVIEW )
		qgl.MatrixMode( PGL_MODELVIEW );
	qgl.PushMatrix();
	qgl.MultMatrixf( m );
	if ( mode != PGL_MODELVIEW )
		qgl.MatrixMode( (PGLenum)mode );
}

void StaticPropsGL_PopMirror( void )
{
	PGLint mode = PGL_MODELVIEW;
	qgl.GetIntegerv( PGL_MATRIX_MODE, &mode );
	if ( mode != PGL_MODELVIEW )
		qgl.MatrixMode( PGL_MODELVIEW );
	qgl.PopMatrix();
	if ( mode != PGL_MODELVIEW )
		qgl.MatrixMode( (PGLenum)mode );
}
