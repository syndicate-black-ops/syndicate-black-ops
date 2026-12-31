//=========================================================
// SBO 2.0 env_static baked vertex light (docs/ENV_STATIC.md "Baked light"). The engine lights a model with one sample at
// its origin; a big prop gets one light level. scripts/bake_prop_lighting.py computes the light at every vertex of every
// env_static (lights, sun, sky, world shadows, one bounce) and writes maps/<map>.vlt; on OpenGL the client draws those
// props itself, each mesh by the flags of its texture (static_props_studio.h): the baked colors, full light for a
// fullbright texture, the engine's own light for an additive one (CStudioModelRenderer::StudioDrawBakedProp below).
// The engine draws the prop with the software renderer, without a file, with a file for another build of the map
// (CRC-32 of the .bsp) or a record that does not match its prop, and with a rendermode or renderfx set.
//
// File format and reader: static_props_light_file.{h,cpp}.
//
// GL functions are looked up in the current context as mirror_gl.cpp does. Every state changed is read first and
// put back (the engine caches the bound texture, the texture environment and the shade model).
//=========================================================

#include "hud.h"
#include "cl_util.h"
#include "const.h"
#include "com_model.h"
#include "studio.h"
#include "entity_state.h"
#include "cl_entity.h"
#include "dlight.h"
#include "triangleapi.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

#include "studio_util.h"
#include "r_studioint.h"
#include "StudioModelRenderer.h"
#include "static_props.h"
#include "static_props_light.h"
#include "static_props_light_file.h"
#include "static_props_shared.h"
#include "static_props_studio.h"
#include "dlights.h"

#ifdef _WIN32
#include <windows.h>
#define SGL_APIENTRY APIENTRY
#else
#include <SDL2/SDL_video.h>
#define SGL_APIENTRY
#endif

extern engine_studio_api_t IEngineStudio;

//--------------------------------------------------------- the bake file

struct vlt_prop_t
{
	vlt_record_t	rec;
	int				state;		// 0 not checked against the prop yet, 1 matches, 2 does not
};

static bool s_bLoaded;			// the current map's file was looked for
static unsigned char *s_pData;	// the file (malloc)
static int s_Record[ STATICPROP_MAX_PROPS ];	// index in s_Recs per prop id, -1 none
static vlt_prop_t s_Recs[ STATICPROP_MAX_PROPS ];

// the texture headers of models with a <model>T.mdl (StaticPropLight_TextureHeader)
#define BAKED_TEXHDR_CACHE	128
static struct { model_t *model; model_t *texmodel; } s_TexHdr[ BAKED_TEXHDR_CACHE ];
static int s_iTexHdr;

// dynamic light on a baked prop: the engine's light for the prop (lightmap under its origin + dynamic lights, which
// StudioDynamicLight folds into ambient and shade) against the lowest it has been, the part that is not baked
static float s_flBaseAmbient[ STATICPROP_MAX_PROPS ];
static float s_flBaseShade[ STATICPROP_MAX_PROPS ];

#define BAKED_ELIGHT_RANGE	512.0f	// an env_elight this far past its own reach still counts as near a prop

void StaticPropLight_Reset( void )
{
	if ( s_pData )
		free( s_pData );
	s_pData = NULL;
	s_bLoaded = false;
	for ( int i = 0; i < STATICPROP_MAX_PROPS; i++ )
	{
		s_Record[i] = -1;
		s_flBaseAmbient[i] = s_flBaseShade[i] = -1.0f;
	}
	s_iTexHdr = 0;	// a new map may load the models again
}

static void StaticPropLight_Load( void )
{
	s_bLoaded = true;

	const char *level = gEngfuncs.pfnGetLevelName();
	if ( !level || !level[0] )
		return;
	size_t n = strlen( level );
	if ( n < 5 || n >= 250 || stricmp( level + n - 4, ".bsp" ) )
		return;

	char name[256];
	memcpy( name, level, n - 4 );
	strcpy( name + n - 4, ".vlt" );

	int len = 0;
	unsigned char *file = gEngfuncs.COM_LoadFile( name, 5, &len );
	if ( !file )
		return;

	// the file belongs to one build of the map: CRC-32 and size of the .bsp
	int bspLen = 0;
	unsigned int bspCrc = 0;
	unsigned char *bsp = gEngfuncs.COM_LoadFile( (char *)level, 5, &bspLen );
	const bool haveBsp = bsp != NULL;
	if ( bsp )
	{
		bspCrc = VLT_Crc32( bsp, bspLen );
		gEngfuncs.COM_FreeFile( bsp );
	}

	s_pData = (unsigned char *)malloc( len > 0 ? len : 1 );
	if ( !s_pData )
	{
		gEngfuncs.COM_FreeFile( file );
		return;
	}
	memcpy( s_pData, file, len );
	gEngfuncs.COM_FreeFile( file );

	static vlt_record_t recs[ STATICPROP_MAX_PROPS ];
	int status = VLT_OK;
	int count = haveBsp ? VLT_Parse( s_pData, len, bspCrc, bspLen, recs, STATICPROP_MAX_PROPS, &status ) : 0;
	if ( !haveBsp || status != VLT_OK )
	{
		if ( status == VLT_OTHER_MAP )
			gEngfuncs.Con_Printf( "%s: made for another build of the map, not used\n", name );
		else
			gEngfuncs.Con_Printf( "%s: not a vertex light file of version 1\n", name );
		free( s_pData );
		s_pData = NULL;
		return;
	}

	int used = 0;
	for ( int i = 0; i < count; i++ )
	{
		if ( recs[i].id < 0 || recs[i].id >= STATICPROP_MAX_PROPS )
			continue;
		s_Recs[ used ].rec = recs[i];
		s_Recs[ used ].state = 0;
		s_Record[ recs[i].id ] = used++;
	}
	gEngfuncs.Con_DPrintf( "%s: baked light for %d props\n", name, used );
}

const unsigned char *StaticPropLight_Find( int id, const char *model, const float *origin, int body, const void *hdr )
{
	if ( !s_bLoaded )
		StaticPropLight_Load();
	if ( !s_pData || id < 0 || id >= STATICPROP_MAX_PROPS || s_Record[id] < 0 )
		return NULL;

	vlt_prop_t *r = &s_Recs[ s_Record[id] ];
	if ( r->state == 0 )
	{
		// the bake walked every mesh the body shows, whatever its texture, in the order they are drawn
		const int entries = SPS_BodyEntries( hdr, body );
		bool ok = !stricmp( r->rec.model, model ) && r->rec.body == body && r->rec.entries == entries;
		for ( int k = 0; ok && k < 3; k++ )
			ok = fabs( r->rec.origin[k] - origin[k] ) <= 1.0f;
		r->state = ok ? 1 : 2;
		if ( !ok )
			gEngfuncs.Con_DPrintf( "env_static %d: baked light is for another prop, not used (file: %s %.1f %.1f %.1f body %d, %d entries; prop: %s %.1f %.1f %.1f body %d, %d entries)\n",
				id, r->rec.model, r->rec.origin[0], r->rec.origin[1], r->rec.origin[2], r->rec.body, r->rec.entries, model, origin[0], origin[1], origin[2], body, entries );
	}
	return r->state == 1 && r->rec.body == body ? r->rec.rgb : NULL;
}

//--------------------------------------------------------- OpenGL

typedef unsigned int	SGLenum;
typedef unsigned char	SGLboolean;
typedef int				SGLint;
typedef unsigned int	SGLuint;
typedef float			SGLfloat;
typedef unsigned char	SGLubyte;

#define SGL_TEXTURE_2D			0x0DE1
#define SGL_TEXTURE_BINDING_2D	0x8069
#define SGL_TRIANGLE_STRIP		0x0005
#define SGL_TRIANGLE_FAN		0x0006
#define SGL_TEXTURE_ENV			0x2300
#define SGL_TEXTURE_ENV_MODE	0x2200
#define SGL_MODULATE			0x2100
#define SGL_SHADE_MODEL			0x0B54
#define SGL_SMOOTH				0x1D01
#define SGL_ALPHA_TEST			0x0BC0
#define SGL_ALPHA_TEST_FUNC		0x0BC1
#define SGL_ALPHA_TEST_REF		0x0BC2
#define SGL_GREATER				0x0204
#define SGL_BLEND				0x0BE2
#define SGL_BLEND_SRC			0x0BE1
#define SGL_BLEND_DST			0x0BE0
#define SGL_DEPTH_WRITEMASK		0x0B72
#define SGL_FOG					0x0B60
#define SGL_FOG_COLOR			0x0B66
#define SGL_ONE					1

static struct
{
	void	( SGL_APIENTRY *Begin )( SGLenum mode );
	void	( SGL_APIENTRY *End )( void );
	void	( SGL_APIENTRY *Color4ub )( SGLubyte r, SGLubyte g, SGLubyte b, SGLubyte a );
	void	( SGL_APIENTRY *Color4f )( SGLfloat r, SGLfloat g, SGLfloat b, SGLfloat a );
	void	( SGL_APIENTRY *TexCoord2f )( SGLfloat s, SGLfloat t );
	void	( SGL_APIENTRY *Vertex3fv )( const SGLfloat *v );
	void	( SGL_APIENTRY *BindTexture )( SGLenum target, SGLuint texture );
	void	( SGL_APIENTRY *GetIntegerv )( SGLenum pname, SGLint *params );
	void	( SGL_APIENTRY *GetTexEnviv )( SGLenum target, SGLenum pname, SGLint *params );
	void	( SGL_APIENTRY *TexEnvi )( SGLenum target, SGLenum pname, SGLint param );
	void	( SGL_APIENTRY *ShadeModel )( SGLenum mode );
	void	( SGL_APIENTRY *Enable )( SGLenum cap );
	void	( SGL_APIENTRY *Disable )( SGLenum cap );
	SGLboolean	( SGL_APIENTRY *IsEnabled )( SGLenum cap );
	void	( SGL_APIENTRY *AlphaFunc )( SGLenum func, SGLfloat ref );
	void	( SGL_APIENTRY *GetFloatv )( SGLenum pname, SGLfloat *params );
	void	( SGL_APIENTRY *GetBooleanv )( SGLenum pname, SGLboolean *params );
	void	( SGL_APIENTRY *BlendFunc )( SGLenum sfactor, SGLenum dfactor );
	void	( SGL_APIENTRY *DepthMask )( SGLboolean flag );
	void	( SGL_APIENTRY *Fogfv )( SGLenum pname, const SGLfloat *params );
} qgl;

static void *s_pContext;
static bool s_bAvailable;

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
	return gl ? (void *)GetProcAddress( gl, name ) : NULL;	// GL 1.1 only: opengl32.dll exports them all
#else
	return SDL_GL_GetProcAddress( name );
#endif
}

template <typename T> static bool Resolve( T &fn, const char *name )
{
	fn = (T)GetProc( name );
	return fn != NULL;
}

static bool GLAvailable( void )
{
	void *context = CurrentContext();
	if ( !context )
		return false;
	if ( context != s_pContext )
	{
		s_pContext = context;
		s_bAvailable =
			Resolve( qgl.Begin, "glBegin" ) &&
			Resolve( qgl.End, "glEnd" ) &&
			Resolve( qgl.Color4ub, "glColor4ub" ) &&
			Resolve( qgl.Color4f, "glColor4f" ) &&
			Resolve( qgl.TexCoord2f, "glTexCoord2f" ) &&
			Resolve( qgl.Vertex3fv, "glVertex3fv" ) &&
			Resolve( qgl.BindTexture, "glBindTexture" ) &&
			Resolve( qgl.GetIntegerv, "glGetIntegerv" ) &&
			Resolve( qgl.GetTexEnviv, "glGetTexEnviv" ) &&
			Resolve( qgl.TexEnvi, "glTexEnvi" ) &&
			Resolve( qgl.ShadeModel, "glShadeModel" ) &&
			Resolve( qgl.Enable, "glEnable" ) &&
			Resolve( qgl.Disable, "glDisable" ) &&
			Resolve( qgl.IsEnabled, "glIsEnabled" ) &&
			Resolve( qgl.AlphaFunc, "glAlphaFunc" ) &&
			Resolve( qgl.GetFloatv, "glGetFloatv" ) &&
			Resolve( qgl.GetBooleanv, "glGetBooleanv" ) &&
			Resolve( qgl.BlendFunc, "glBlendFunc" ) &&
			Resolve( qgl.DepthMask, "glDepthMask" ) &&
			Resolve( qgl.Fogfv, "glFogfv" );
	}
	return s_bAvailable;
}

// the engine's light gamma table: s_LightGamma for the baked colors, which are lightmap samples, s_ModelGamma for the
// light the engine works out itself (static_props_studio.h). Made again when brightness, gamma or lightgamma change.
static unsigned char s_LightGamma[256];
static int s_ModelGamma[ SPS_GAMMA_ENTRIES ];
static float s_flGammaKey[3] = { -1, -1, -1 };
static int s_iGammaMade;	// how often

static float GammaCvar( cvar_t **cvar, const char *name )
{
	if ( !*cvar )
		*cvar = IEngineStudio.GetCvar( name );
	return *cvar ? ( *cvar )->value : gEngfuncs.pfnGetCvarFloat( (char *)name );
}

static void BuildLightGamma( void )
{
	static cvar_t *s_pBrightness, *s_pGamma, *s_pLightGamma;
	float brightness = GammaCvar( &s_pBrightness, "brightness" );
	float gamma = GammaCvar( &s_pGamma, "gamma" );
	float lightgamma = GammaCvar( &s_pLightGamma, "lightgamma" );
	if ( brightness == s_flGammaKey[0] && gamma == s_flGammaKey[1] && lightgamma == s_flGammaKey[2] )
		return;
	s_iGammaMade++;
	s_flGammaKey[0] = brightness;
	s_flGammaKey[1] = gamma;
	s_flGammaKey[2] = lightgamma;
	SPS_BuildGammaTable( gamma, lightgamma, brightness, s_ModelGamma );

	float g = gamma < 1.8f ? 1.8f : ( gamma > 3.0f ? 3.0f : gamma );
	if ( lightgamma <= 0.0f )
		lightgamma = 2.5f;
	float g3;
	if ( brightness <= 0.0f )
		g3 = 0.125f;
	else if ( brightness > 1.0f )
		g3 = 0.05f;
	else
		g3 = 0.125f - brightness * brightness * 0.075f;

	for ( int i = 0; i < 256; i++ )
	{
		// a lightmap byte at the normal style value 264 (R_BuildLightMap: (v * 264) >> 6, a 1024 entry table)
		int idx = ( i * 264 ) >> 6;
		if ( idx > 1023 )
			idx = 1023;
		float f = powf( idx / 1023.0f, lightgamma );
		if ( brightness > 1.0f )
			f *= brightness;
		if ( f <= g3 )
			f = ( f / g3 ) * 0.125f;
		else
			f = 0.125f + ( ( f - g3 ) / ( 1.0f - g3 ) ) * 0.875f;
		int v = (int)( 255.0f * powf( f, 1.0f / g ) + 0.5f );
		s_LightGamma[i] = (unsigned char)( v < 0 ? 0 : ( v > 255 ? 255 : v ) );
	}
}

void StaticPropLight_Gamma( static_prop_gamma_t *out )
{
	BuildLightGamma();
	out->baked = s_LightGamma;
	out->model = s_ModelGamma;
	out->made = s_iGammaMade;
}

//--------------------------------------------------------- drawing

// the header that holds a model's textures: its own, or the engine's copy of <model>T.mdl (loaded with the model;
// its textures are uploaded and carry their GL names, as in the model's own header). Only the T.mdl's model_t is
// kept: its data lives in the engine's model cache, which moves or frees it when other models load, so the header
// comes from Mod_Extradata on every call (it loads the data again when it was freed).

void *StaticPropLight_TextureHeader( model_t *model, void *pvHdr )
{
	studiohdr_t *hdr = (studiohdr_t *)pvHdr;
	if ( hdr->numtextures > 0 && hdr->textureindex )
		return hdr;
	if ( !IEngineStudio.Mod_Extradata )
		return NULL;

	model_t *t = NULL;
	bool found = false;
	for ( int i = 0; i < s_iTexHdr; i++ )
	{
		if ( s_TexHdr[i].model == model )
		{
			t = s_TexHdr[i].texmodel;
			found = true;
			break;
		}
	}
	if ( !found )
	{
		size_t n = strlen( model->name );
		if ( n > 4 && n < 250 && IEngineStudio.Mod_ForName )
		{
			char name[256];
			memcpy( name, model->name, n - 4 );
			strcpy( name + n - 4, "T.mdl" );
			t = IEngineStudio.Mod_ForName( name, 0 );
			if ( t && t->type != mod_studio )
				t = NULL;
		}
		if ( s_iTexHdr < BAKED_TEXHDR_CACHE )
		{
			s_TexHdr[ s_iTexHdr ].model = model;
			s_TexHdr[ s_iTexHdr ].texmodel = t;
			s_iTexHdr++;
		}
	}
	if ( !t )
		return NULL;
	studiohdr_t *texhdr = (studiohdr_t *)IEngineStudio.Mod_Extradata( t );
	if ( !texhdr || texhdr->numtextures <= 0 || !texhdr->textureindex )
		return NULL;
	return texhdr;
}

// the GL state the drawing changes; blending and depth writes only for additive meshes and passes
struct baked_gl_state_t
{
	SGLboolean	alphaTest;
	SGLint		alphaFunc, texEnv, shadeModel;
	SGLfloat	alphaRef;
};

struct baked_gl_blend_t
{
	SGLboolean	blend, depthMask;
	SGLint		src, dst;
};

static void SaveState( baked_gl_state_t *st )
{
	st->alphaTest = qgl.IsEnabled( SGL_ALPHA_TEST );
	st->alphaFunc = SGL_GREATER;
	st->alphaRef = 0.0f;
	st->texEnv = SGL_MODULATE;
	st->shadeModel = SGL_SMOOTH;
	qgl.GetIntegerv( SGL_ALPHA_TEST_FUNC, &st->alphaFunc );
	qgl.GetFloatv( SGL_ALPHA_TEST_REF, &st->alphaRef );
	qgl.GetTexEnviv( SGL_TEXTURE_ENV, SGL_TEXTURE_ENV_MODE, &st->texEnv );
	qgl.GetIntegerv( SGL_SHADE_MODEL, &st->shadeModel );
}

static void RestoreState( const baked_gl_state_t *st )
{
	if ( st->alphaTest )
		qgl.Enable( SGL_ALPHA_TEST );
	else
		qgl.Disable( SGL_ALPHA_TEST );
	qgl.AlphaFunc( (SGLenum)st->alphaFunc, st->alphaRef );
	qgl.TexEnvi( SGL_TEXTURE_ENV, SGL_TEXTURE_ENV_MODE, st->texEnv );
	qgl.ShadeModel( (SGLenum)st->shadeModel );
}

static void SaveBlend( baked_gl_blend_t *st )
{
	st->blend = qgl.IsEnabled( SGL_BLEND );
	st->src = 1;
	st->dst = 0;
	st->depthMask = 1;
	qgl.GetIntegerv( SGL_BLEND_SRC, &st->src );
	qgl.GetIntegerv( SGL_BLEND_DST, &st->dst );
	qgl.GetBooleanv( SGL_DEPTH_WRITEMASK, &st->depthMask );
}

static void RestoreBlend( const baked_gl_blend_t *st )
{
	if ( st->blend )
		qgl.Enable( SGL_BLEND );
	else
		qgl.Disable( SGL_BLEND );
	qgl.BlendFunc( (SGLenum)st->src, (SGLenum)st->dst );
	qgl.DepthMask( st->depthMask );
}

#define MAX_BAKED_TEXTURES	256		// studiomdl's limit is 100 (MAXSTUDIOSKINS)

// The baked colors the current entity is drawn with, and the header that holds its textures. NULL: the engine draws
// it: not a prop, no bake that matches it, a rendermode or renderfx set, the glow shell's pass, or nothing to draw it
// with (the software renderer, GL functions missing).
const unsigned char *CStudioModelRenderer::StudioBakedLight( studiohdr_t **pptexhdr )
{
	if ( m_pCurrentEntity->index != 0 || IEngineStudio.IsHardware() != 1 || IEngineStudio.GetForceFaceFlags() )
		return NULL;
	if ( m_pCurrentEntity->curstate.rendermode != kRenderNormal || m_pCurrentEntity->curstate.renderfx != kRenderFxNone )
		return NULL;
	if ( !m_pStudioHeader || !m_pRenderModel )
		return NULL;
	const unsigned char *rgb = StaticProps_BakedLight( m_pCurrentEntity, m_pStudioHeader );
	if ( !rgb || !GLAvailable() )
		return NULL;

	studiohdr_t *texhdr = (studiohdr_t *)StaticPropLight_TextureHeader( m_pRenderModel, m_pStudioHeader );
	if ( !texhdr )
		return NULL;
	if ( texhdr->numtextures > MAX_BAKED_TEXTURES )
		return NULL;
	// with a driver that has paletted textures a texture's number holds its palette too, which only the engine sets
	const mstudiotexture_t *ptexture = (mstudiotexture_t *)( (byte *)texhdr + texhdr->textureindex );
	for ( int i = 0; i < texhdr->numtextures; i++ )
	{
		if ( ptexture[i].index >> 16 )
			return NULL;
	}

	*pptexhdr = texhdr;
	return rgb;
}

// what one draw of a prop works out once
static vec3_t s_Verts[ MAXSTUDIOVERTS ];		// the current submodel's vertices where the prop stands
static vec3_t s_ChromeRight[ MAXSTUDIOBONES ], s_ChromeUp[ MAXSTUDIOBONES ];
static bool s_bChromeBone[ MAXSTUDIOBONES ];	// that bone's axes are worked out

void CStudioModelRenderer::StudioBakedVerts( const mstudiomodel_t *submodel )
{
	const vec3_t *pverts = (vec3_t *)( (byte *)m_pStudioHeader + submodel->vertindex );
	const byte *pvertbone = (byte *)m_pStudioHeader + submodel->vertinfoindex;
	for ( int v = 0; v < submodel->numverts && v < MAXSTUDIOVERTS; v++ )
		VectorTransform( pverts[v], (*m_pbonetransform)[ pvertbone[v] ], s_Verts[v] );
}

// Draw one mesh of a prop (s_Verts holds its submodel); rgb: the baked colors of its first vertex.
void CStudioModelRenderer::StudioDrawBakedMesh( const sps_mesh_t &m, const mstudiotexture_t *tex, const unsigned char *rgb )
{
	const mstudiomodel_t *sub = (const mstudiomodel_t *)m.submodel;
	const vec3_t *pnorms = (vec3_t *)( (byte *)m_pStudioHeader + sub->normindex );
	const byte *pnormbone = (byte *)m_pStudioHeader + sub->norminfoindex;
	const int numverts = min( sub->numverts, MAXSTUDIOVERTS );
	const float s = tex->width > 0 ? 1.0f / tex->width : 1.0f;
	const float t = tex->height > 0 ? 1.0f / tex->height : 1.0f;

	qgl.BindTexture( SGL_TEXTURE_2D, tex->index );
	if ( m.draw.light == SPS_LIGHT_FULL )
	{
		const float l = SPS_FullLight( s_ModelGamma );
		qgl.Color4f( l, l, l, 1.0f );
	}

	const short *ptricmds = m.tricmds;
	int c;
	while ( ( c = *( ptricmds++ ) ) != 0 )
	{
		if ( c < 0 )
		{
			qgl.Begin( SGL_TRIANGLE_FAN );
			c = -c;
		}
		else
			qgl.Begin( SGL_TRIANGLE_STRIP );

		for ( ; c > 0; c--, ptricmds += 4 )
		{
			const int vi = ptricmds[0] >= 0 && ptricmds[0] < numverts ? ptricmds[0] : 0;
			const int ni = ptricmds[1] >= 0 && ptricmds[1] < sub->numnorms ? ptricmds[1] : 0;

			if ( m.draw.light == SPS_LIGHT_BAKED )
			{
				qgl.Color4ub( s_LightGamma[ rgb[0] ], s_LightGamma[ rgb[1] ], s_LightGamma[ rgb[2] ], 255 );
				rgb += 3;
			}
			else if ( m.draw.light == SPS_LIGHT_ENGINE )
			{
				vec3_t lightvec;
				SPS_BoneLight( (*m_plighttransform)[ pnormbone[ni] ], m_vLightVec, lightvec );
				const float l = SPS_EngineLight( s_ModelGamma, m_lighting.ambientlight, m_lighting.shadelight,
					( m.flags & STUDIO_NF_FLATSHADE ) != 0, DotProduct( pnorms[ni], lightvec ) );
				qgl.Color4f( l * m_lighting.color[0], l * m_lighting.color[1], l * m_lighting.color[2], 1.0f );
			}

			if ( m.draw.chrome )
			{
				const int b = pnormbone[ni];
				if ( !s_bChromeBone[b] )
				{
					SPS_ChromeAxes( (*m_plighttransform)[b], m_vRenderOrigin, m_vRight, s_ChromeRight[b], s_ChromeUp[b] );
					s_bChromeBone[b] = true;
				}
				float st[2];
				SPS_ChromeCoords( pnorms[ni], s_ChromeRight[b], s_ChromeUp[b], st );
				qgl.TexCoord2f( st[0] * s, st[1] * t );
			}
			else
				qgl.TexCoord2f( ptricmds[2] * s, ptricmds[3] * t );
			qgl.Vertex3fv( s_Verts[ vi ] );
		}
		qgl.End();
	}
}

// Draw one mesh of the current entity (its header, bones and light are set) with the state that is set: a chrome mesh of
// a prop that is drawn from buffers (static_props_draw.cpp). engineLight: with that light also where the bake has colors
void CStudioModelRenderer::StudioDrawStaticMesh( const studiohdr_t *texhdr, int part, int index, bool engineLight )
{
	if ( !GLAvailable() )
		return;
	BuildLightGamma();
	memset( s_bChromeBone, 0, sizeof( s_bChromeBone ) );

	const unsigned char *rgb = StaticProps_BakedLight( m_pCurrentEntity, m_pStudioHeader );
	sps_mesh_t m;
	SPS_FirstMesh( &m );
	while ( SPS_NextMesh( m_pStudioHeader, texhdr, m_pCurrentEntity->curstate.body, m_pCurrentEntity->curstate.skin, rgb != NULL, &m ) )
	{
		if ( m.part != part || m.index != index )
			continue;
		if ( engineLight )
			m.draw.light = SPS_LIGHT_ENGINE;
		StudioBakedVerts( (const mstudiomodel_t *)m.submodel );
		StudioDrawBakedMesh( m, (mstudiotexture_t *)( (byte *)texhdr + texhdr->textureindex ) + m.texture, rgb ? rgb + 3 * m.entry : NULL );
		return;
	}
}

// Draw the current entity with its baked light, every mesh by the flags of its texture (SPS_MeshDraw): first those that
// are not additive, then the additive ones over them. 0: not such a prop, the engine draws it.
int CStudioModelRenderer::StudioDrawBakedProp( void )
{
	studiohdr_t *hdr = m_pStudioHeader, *texhdr;
	const unsigned char *rgb = StudioBakedLight( &texhdr );
	if ( !rgb )
		return 0;

	BuildLightGamma();
	memset( s_bChromeBone, 0, sizeof( s_bChromeBone ) );

	// the engine adds the light of the entity lights (env_elight) near a model to every vertex it lights: the meshes
	// that have the engine's light are left to it then
	const bool elight = DLights_ElightNear( m_pCurrentEntity->origin, BAKED_ELIGHT_RANGE );

	baked_gl_state_t state;
	baked_gl_blend_t blend;
	SGLint texture = 0;
	SaveState( &state );
	qgl.GetIntegerv( SGL_TEXTURE_BINDING_2D, &texture );
	qgl.TexEnvi( SGL_TEXTURE_ENV, SGL_TEXTURE_ENV_MODE, SGL_MODULATE );
	qgl.ShadeModel( SGL_SMOOTH );

	const mstudiotexture_t *ptexture = (mstudiotexture_t *)( (byte *)texhdr + texhdr->textureindex );
	bool alphaTest = state.alphaTest != 0;
	bool additive = false, engineLight = false, dynamic = false;	// the prop has such meshes
	for ( int pass = 0; pass < 2; pass++ )
	{
		if ( pass == 1 )
		{
			if ( !additive )
				break;
			SaveBlend( &blend );
			qgl.BlendFunc( SGL_ONE, SGL_ONE );
			qgl.Enable( SGL_BLEND );
			qgl.DepthMask( 0 );
		}

		const void *submodel = NULL;	// the one s_Verts holds
		sps_mesh_t m;
		SPS_FirstMesh( &m );
		while ( SPS_NextMesh( hdr, texhdr, m_pCurrentEntity->curstate.body, m_pCurrentEntity->curstate.skin, true, &m ) )
		{
			additive |= m.draw.additive;
			dynamic |= m.draw.dynamic;
			if ( m.draw.additive != ( pass == 1 ) )
				continue;
			if ( elight && m.draw.light == SPS_LIGHT_ENGINE )
			{
				engineLight = true;
				continue;
			}

			if ( submodel != m.submodel )
			{
				submodel = m.submodel;
				StudioBakedVerts( (const mstudiomodel_t *)submodel );
			}

			if ( m.draw.masked && !alphaTest )
			{
				qgl.Enable( SGL_ALPHA_TEST );
				qgl.AlphaFunc( SGL_GREATER, 0.5f );
			}
			else if ( !m.draw.masked && alphaTest )
				qgl.Disable( SGL_ALPHA_TEST );
			alphaTest = m.draw.masked;

			StudioDrawBakedMesh( m, &ptexture[ m.texture ], rgb + 3 * m.entry );
		}
	}

	if ( additive )
		RestoreBlend( &blend );
	qgl.BindTexture( SGL_TEXTURE_2D, (SGLuint)texture );
	RestoreState( &state );

	if ( engineLight )
	{
		StudioDrawBakedMeshes( texhdr, SPS_LIGHT_ENGINE );
		RestoreBlend( &blend );
		RestoreState( &state );
	}
	if ( dynamic )
		StudioDrawBakedPropDynamic( texhdr, elight );
	return 1;
}

// Let the engine draw the meshes of the current entity that have one kind of light (SPS_LIGHT_*), with the light that
// is set up in the engine; the prop's other meshes are left out.
void CStudioModelRenderer::StudioDrawBakedMeshes( studiohdr_t *texhdr, int light )
{
	mstudiotexture_t *ptexture = (mstudiotexture_t *)( (byte *)texhdr + texhdr->textureindex );
	int savedflags[ MAX_BAKED_TEXTURES ];
	bool leftout[ MAX_BAKED_TEXTURES ];
	for ( int i = 0; i < texhdr->numtextures; i++ )
	{
		sps_draw_t draw;
		savedflags[i] = ptexture[i].flags;
		SPS_MeshDraw( savedflags[i], true, &draw );
		leftout[i] = draw.light != light;
		// a mesh that is left out submits no triangles, but the engine still sets the blending of an additive texture
		// for it and switches it off after it, for the meshes that follow: no flags on its texture until the prop is
		// drawn (the texture table is in the engine's model cache)
		if ( leftout[i] )
			ptexture[i].flags = 0;
	}

	const int body = m_pCurrentEntity->curstate.body, skin = m_pCurrentEntity->curstate.skin;
	sps_mesh_t m;
	SPS_FirstMesh( &m );
	bool more = SPS_NextMesh( m_pStudioHeader, texhdr, body, skin, true, &m );
	while ( more )
	{
		// the meshes of one body part (its submodel is taken from the walk: what StudioSetupModel hands out are the
		// addresses of the engine's own pointers)
		const int part = m.part;
		mstudiomodel_t *submodel = (mstudiomodel_t *)m.submodel;
		bool hide[ MAXSTUDIOMESHES ];
		for ( ; more && m.part == part; more = SPS_NextMesh( m_pStudioHeader, texhdr, body, skin, true, &m ) )
		{
			if ( m.index < MAXSTUDIOMESHES )
				hide[ m.index ] = leftout[ m.texture ];
		}
		IEngineStudio.StudioSetupModel( part, (void **)&m_pBodyPart, (void **)&m_pSubModel );
		StudioDrawPointsWithout( submodel, hide );
	}

	for ( int i = 0; i < texhdr->numtextures; i++ )
		ptexture[i].flags = savedflags[i];
}

bool StaticPropLight_Dynamic( int id, float ambient, float shade, float *dynAmbient, float *dynShade )
{
	*dynAmbient = *dynShade = 0;
	if ( id < 0 || id >= STATICPROP_MAX_PROPS )
		return false;
	if ( s_flBaseAmbient[id] < 0 || ambient < s_flBaseAmbient[id] )
		s_flBaseAmbient[id] = ambient;
	if ( s_flBaseShade[id] < 0 || shade < s_flBaseShade[id] )
		s_flBaseShade[id] = shade;
	*dynAmbient = ambient - s_flBaseAmbient[id];
	*dynShade = shade - s_flBaseShade[id];
	return *dynAmbient + *dynShade >= 4.0f;
}

// Dynamic light on a baked prop: what the engine's light for the prop has above its lowest (dynamic lights such as
// muzzle flashes and env_dlight raise it), and the entity lights near it (env_elight; the engine adds them per vertex
// while it draws), drawn by the engine over the baked meshes in an additive pass with only that light. No such light:
// no pass.
void CStudioModelRenderer::StudioDrawBakedPropDynamic( studiohdr_t *texhdr, bool elight )
{
	float dAmbient, dShade;
	if ( !StaticPropLight_Dynamic( m_pCurrentEntity->curstate.iuser4, m_lighting.ambientlight, m_lighting.shadelight,
		&dAmbient, &dShade ) && !elight )
		return;

	// the engine's GL_SetRenderMode( kRenderTransAdd ) turns blending on (one, one) and depth writes off, and
	// GL_SetRenderMode( kRenderNormal ) changes nothing: put back what was set before the pass, or every model drawn
	// after this one in the frame is drawn additive and writes no depth
	baked_gl_state_t state;
	baked_gl_blend_t blend;
	SaveState( &state );	// the alpha test: masked meshes, StudioDrawPoints changes it
	SaveBlend( &blend );

	// the meshes below have their fog already: with black fog the light of this pass gets weaker in the distance and
	// the fog's color is not added again
	const bool fog = qgl.IsEnabled( SGL_FOG ) != 0;
	SGLfloat fogColor[4] = { 0, 0, 0, 0 };
	if ( fog )
	{
		static const SGLfloat black[4] = { 0, 0, 0, 0 };
		qgl.GetFloatv( SGL_FOG_COLOR, fogColor );
		qgl.Fogfv( SGL_FOG_COLOR, black );
	}

	alight_t dyn = m_lighting;
	vec3_t lightvec;
	VectorCopy( m_lighting.plightvec, lightvec );
	dyn.plightvec = lightvec;
	dyn.ambientlight = (int)dAmbient;
	dyn.shadelight = (int)dShade;
	IEngineStudio.StudioSetupLighting( &dyn );
	IEngineStudio.GL_SetRenderMode( kRenderTransAdd );
	if ( IEngineStudio.StudioSetRenderamt )
		IEngineStudio.StudioSetRenderamt( 255 );
	StudioDrawBakedMeshes( texhdr, SPS_LIGHT_BAKED );
	IEngineStudio.StudioSetupLighting( &m_lighting );

	if ( fog )
		qgl.Fogfv( SGL_FOG_COLOR, fogColor );
	RestoreBlend( &blend );
	RestoreState( &state );
}
