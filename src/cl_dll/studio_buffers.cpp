//=========================================================
// SBO 2.4: monsters, players, their weapons and other moving studio models drawn from OpenGL buffers.
//
// The engine sends every corner of every triangle of a model with calls of its own, a few thousand for one monster. The
// triangles and texture coordinates of a model never change: they are put into the buffers of the props
// (static_props_gl.h) when it is drawn for the first time, for each body and skin that is seen. For a draw the vertices
// are worked out from the bones and lit once each. Handing something to the card costs the same for a few vertices as for
// thousands, so the models of a view are collected and go there together, when the engine comes to the entity that
// stands for the env_static props (StaticPropsDraw_End, after all monsters and players), one draw call per texture.
//
// The picture is the one the engine draws (static_props_studio.h): its meshes in the engine's order with their state, the
// light that was set up for the model (StudioSetupLighting), and the fullbright textures in a second pass
// (StudioRenderFullbright). Only the additive meshes (the glass of a door) wait until all models are drawn: they write no
// depth, so with the engine a model that came after them covered them. Bones, events and attachments are not touched. The
// reflection of a model (env_mirror) is another one with its bones across the mirror.
//
// The engine draws, as before: the view model, a model with another render mode or a glow shell, a small one, one that an
// entity light (a muzzle flash) reaches, which the engine adds per vertex, one with baked light, a model whose colors a
// player can choose, and all of them when the props are not drawn from buffers either (StaticPropsDraw_Begin).
//=========================================================

#include <string>		// before cl_util.h (its fabs macro breaks the standard headers)
#include <unordered_map>
#include <vector>

#include "hud.h"
#include "cl_util.h"
#include "const.h"
#include "cl_entity.h"
#include "com_model.h"
#include "studio.h"
#include "triangleapi.h"
#include "r_studioint.h"
#include "studio_util.h"
#include "StudioModelRenderer.h"
#include "GameStudioModelRenderer.h"
#include "entity_glow.h"
#include "static_props_draw.h"
#include "static_props_gl.h"
#include "static_props_light.h"
#define SBO_SERVER_MENU_PREVIEW_ENGINE
#include "server_menu_preview.h"
#include "static_props_moving.h"
#include "mirror.h"
#include "mirror_gl.h"
#include "studio_buffers.h"

#include <string.h>

extern engine_studio_api_t IEngineStudio;

#define MAX_BODIES		512		// models with their bodies and skins
#define MIN_VERTICES	100		// a smaller model is as fast with the engine

// a body of a model
struct studio_key_t
{
	const studiohdr_t	*hdr;
	int					body, skin;

	bool operator==( const studio_key_t &o ) const { return hdr == o.hdr && body == o.body && skin == o.skin; }
};
struct studio_key_hash_t
{
	size_t operator()( const studio_key_t &k ) const { return ( (size_t)k.hdr >> 4 ) * 31 + (size_t)k.body * 101 + (size_t)k.skin; }
};
struct studio_body_t
{
	char			name[64];	// of the header, and its length: the engine may have put another model in its place
	int				length;
	int				made;		// StaticPropsGL_Made
	int				room;		// of SPGL_STREAM_VERTICES: its vertices, and after them the coordinates of its chrome meshes
	bool			usable;		// false: the engine draws it
	spm_prop_t		prop;
	spgl_place_t	place;
};
static std::unordered_map<studio_key_t, studio_body_t, studio_key_hash_t>	s_Bodies;
static int		s_iBuiltFrame = -1;		// one body is put into the buffers in a frame

// a model that is drawn at the end of the view
struct studio_waiting_t
{
	const studio_body_t	*body;
	int					first;		// its first vertex
	int					textures;	// its first one in s_Textures, one for each group
	int					mirror;		// a reflection: the number of the mirror (Mirror_Get), else -1
	bool				additive;	// it has additive meshes
};
static std::vector<studio_waiting_t>	s_Waiting;
static std::vector<unsigned int>		s_Textures;		// OpenGL names
static float		*s_pVertices = NULL;	// the memory of StaticPropsGL_StreamOpen
static int			s_iVertices = 0;		// used of it
static bool			s_bCollect = false;		// between ViewStart and ViewEnd
static bool			s_bAdditive, s_bMirrors;	// a model that waits has additive meshes, is a reflection
static model_t		*s_pAnyModel = NULL;

#ifdef SBO_TEST_COMMANDS
static int	s_iTestMode = 1;	// 0: the engine draws them
static int	s_iTestDrawn, s_iTestEngine, s_iTestDraws;	// since the last report
static std::unordered_map<std::string, int>	s_TestReasons;	// a model that the engine drew, and why: how often

// test_cl_studiobuffers 0: every model drawn by the engine, 1: from buffers again; without a value: what was drawn since
// the last call
static void StudioBuffers_TestCommand( void )
{
	if ( gEngfuncs.Cmd_Argc() > 1 )
		s_iTestMode = atoi( gEngfuncs.Cmd_Argv( 1 ) );
	int usable = 0;
	for ( const auto &b : s_Bodies )
		usable += b.second.usable;
	gEngfuncs.Con_Printf( "test_cl_studiobuffers %d: %d bodies, %d in buffers; models from buffers %d in %d draws, by the engine %d\n",
		s_iTestMode, (int)s_Bodies.size(), usable, s_iTestDrawn, s_iTestDraws, s_iTestEngine );
	for ( const auto &r : s_TestReasons )
		gEngfuncs.Con_Printf( "  by the engine %d times: %s\n", r.second, r.first.c_str() );
	s_iTestDrawn = s_iTestEngine = s_iTestDraws = 0;
	s_TestReasons.clear();
}

static bool TestEngine( const studiohdr_t *hdr, const char *why )
{
	s_iTestEngine++;
	s_TestReasons[ std::string( hdr ? hdr->name : "?", hdr ? strnlen( hdr->name, sizeof( hdr->name ) ) : 1 ) + ", " + why ]++;
	return false;
}
#define ENGINE_DRAWS( why )	return TestEngine( m_pStudioHeader, why )
#else
#define ENGINE_DRAWS( why )	return false
#endif

void StudioBuffers_Reset( void )
{
	StudioBuffers_ViewStart();
	s_bCollect = false;
	s_Bodies.clear();
	s_iBuiltFrame = -1;
	s_pAnyModel = NULL;
#ifdef SBO_TEST_COMMANDS
	static bool s_bCommand = false;
	if ( !s_bCommand )
	{
		s_bCommand = true;
		gEngfuncs.pfnAddCommand( "test_cl_studiobuffers", StudioBuffers_TestCommand );
	}
#endif
}

// Can the client draw these textures? Not one with a palette of its own, which only the engine sets, and not one that
// takes a player's colors
static bool OwnTextures( const studiohdr_t *texhdr, const spm_prop_t &prop )
{
	const mstudiotexture_t *tex = (const mstudiotexture_t *)( (const byte *)texhdr + texhdr->textureindex );
	for ( const sps_group_t &g : prop.groups )
	{
		const mstudiotexture_t *t = &tex[ g.texture ];
		if ( ( t->index >> 16 ) != 0 || !strnicmp( t->name, "DM_Base", 7 ) || !strnicmp( t->name, "remap", 5 ) )
			return false;
	}
	return true;
}

static bool Build( const studiohdr_t *hdr, const studiohdr_t *texhdr, int body, int skin, studio_body_t *b )
{
	static std::vector<float> vertices;
	if ( !SPM_Build( hdr, texhdr, body, skin, &b->prop, true ) || b->prop.indices.empty() || !OwnTextures( texhdr, b->prop ) )
		return false;
	const int count = (int)b->prop.shade.size();
	b->room = count + ( ( count - b->prop.chrome ) * 2 + SPGL_STREAM_FLOATS - 1 ) / SPGL_STREAM_FLOATS;
	if ( count < MIN_VERTICES || b->room > SPGL_STREAM_VERTICES )
		return false;
	if ( !StaticPropsGL_Alloc( count, (int)b->prop.indices.size(), &b->place ) )
		return false;
	vertices.assign( count * SPGL_VERTEX_FLOATS, 0.0f );	// the place of a vertex is not used
	for ( int i = 0; i < count; i++ )
	{
		vertices[ i * SPGL_VERTEX_FLOATS + 3 ] = b->prop.coords[ i * 2 ];
		vertices[ i * SPGL_VERTEX_FLOATS + 4 ] = b->prop.coords[ i * 2 + 1 ];
	}
	StaticPropsGL_SetGeometry( &b->place, &vertices[0], count, &b->prop.indices[0], (int)b->prop.indices.size() );
	return true;
}

// The current model with its bones and light, for the end of the view. False: the engine has to draw it.
bool CStudioModelRenderer::StudioDrawFromBuffers( void )
{
	if ( !s_pAnyModel && m_pRenderModel && m_pRenderModel->type == mod_studio )
		s_pAnyModel = m_pRenderModel;
	const studiohdr_t *hdr = m_pStudioHeader;
	const cl_entity_t *ent = m_pCurrentEntity;
	if ( !s_bCollect || !StaticPropsDraw_Active() || !hdr )
		ENGINE_DRAWS( "not now" );
	if ( ent->curstate.rendermode != kRenderNormal || ent == gEngfuncs.GetViewModel() )
		ENGINE_DRAWS( "render mode or view model" );
	if ( ServerMenuPreview_IsEntity( ent ) )	// its picture is taken right after this, not at the end of the view
		ENGINE_DRAWS( "a menu's preview" );
#ifdef SBO_TEST_COMMANDS
	if ( !s_iTestMode )
		return false;
#endif

	studiohdr_t *texhdr;
	if ( StudioBakedLight( &texhdr ) )
		ENGINE_DRAWS( "baked light" );
	// a player's weapon has no model of its own here (p_wong.mdl: no textures, but an index)
	if ( ( !hdr->textureindex || hdr->numtextures <= 0 ) && hdr != IEngineStudio.Mod_Extradata( m_pRenderModel ) )
		ENGINE_DRAWS( "textures in another file" );
	texhdr = (studiohdr_t *)StaticPropLight_TextureHeader( m_pRenderModel, m_pStudioHeader );
	if ( !texhdr )
		ENGINE_DRAWS( "no textures" );
	const studio_key_t key = { hdr, ent->curstate.body, ent->curstate.skin };
	auto it = s_Bodies.find( key );
	if ( it == s_Bodies.end() || it->second.made != StaticPropsGL_Made() || it->second.length != hdr->length ||
		memcmp( it->second.name, hdr->name, sizeof( hdr->name ) ) )
	{
		// one that is replaced may be among those that wait
		if ( s_iBuiltFrame == m_nFrameCount || ( it == s_Bodies.end() ? s_Bodies.size() >= MAX_BODIES : !s_Waiting.empty() ) )
			ENGINE_DRAWS( "not made yet" );
		s_iBuiltFrame = m_nFrameCount;
		studio_body_t *b = &s_Bodies[ key ];
		b->made = StaticPropsGL_Made();
		b->length = hdr->length;
		memcpy( b->name, hdr->name, sizeof( b->name ) );
		b->usable = Build( hdr, texhdr, key.body, key.skin, b );
		it = s_Bodies.find( key );
	}
	studio_body_t *b = &it->second;
	if ( !b->usable )
		ENGINE_DRAWS( "small, or a texture that only the engine draws" );
	if ( StaticPropsDraw_EntityLightAt( ent->origin, m_clTime ) )
		ENGINE_DRAWS( "near an entity light" );

	const int count = (int)b->prop.shade.size();
	if ( s_iVertices + b->room > SPGL_STREAM_VERTICES )
		ENGINE_DRAWS( "no room" );
	if ( !s_pVertices )
	{
		s_pVertices = StaticPropsGL_StreamOpen();
		if ( !s_pVertices )
			return false;
	}
	static_prop_gamma_t gamma;
	StaticPropLight_Gamma( &gamma );
	const spm_light_t light = { gamma.model, gamma.made, m_lighting.ambientlight, m_lighting.shadelight, m_lighting.color, m_vLightVec };
	float *vertices = s_pVertices + s_iVertices * SPGL_STREAM_FLOATS;
	SPM_Stream( &b->prop, *m_pbonetransform, *m_plighttransform, &light, vertices );
	if ( b->prop.chrome < count )
		SPM_StreamChrome( &b->prop, *m_plighttransform, m_vRenderOrigin, m_vRight, vertices + count * SPGL_STREAM_FLOATS );

	studio_waiting_t w = { b, s_iVertices, (int)s_Textures.size(), m_fMirrorPass ? m_iMirrorDrawn : -1, false };
	for ( const sps_group_t &g : b->prop.groups )
		w.additive |= g.additive;
	s_Waiting.push_back( w );
	s_bAdditive |= w.additive;
	s_bMirrors |= w.mirror >= 0;
	const mstudiotexture_t *tex = (const mstudiotexture_t *)( (const byte *)texhdr + texhdr->textureindex );
	for ( const sps_group_t &g : b->prop.groups )
		s_Textures.push_back( (unsigned int)tex[ g.texture ].index );
	s_iVertices += b->room;

	// as StudioRenderFinal_Hardware
	if ( !m_fMirrorPass )
		EntityGlow_Capture( m_pCurrentEntity, m_pStudioHeader, (const float (*)[3][4])m_pbonetransform );
	if ( m_fDoInterp )
		m_pCurrentEntity->trivial_accept = 0;
#ifdef SBO_TEST_COMMANDS
	s_iTestDrawn++;
#endif
	return true;
}

void StudioBuffers_ViewStart( void )
{
	if ( s_pVertices )
		StaticPropsGL_StreamClose();	// a view that did not get to its end
	s_pVertices = NULL;
	s_iVertices = 0;
	s_Waiting.clear();
	s_Textures.clear();
	s_bAdditive = s_bMirrors = false;
	s_bCollect = true;
	// the buffers were emptied (a new map, "fullupdate"): the bodies are put in again, one in a frame.
	// While old ones are here, only the first model of a view can be put in (StudioDrawFromBuffers)
	static int s_iMade = 0;
	if ( s_iMade != StaticPropsGL_Made() )
	{
		s_iMade = StaticPropsGL_Made();
		s_Bodies.clear();
	}
}

// The models that wait: those without a mirror (-1) or the reflections in one; their additive meshes or the others
static void DrawWaiting( int mirror, bool additive )
{
	for ( const studio_waiting_t &w : s_Waiting )
	{
		if ( w.mirror != mirror || ( additive && !w.additive ) )
			continue;
		const spm_prop_t &p = w.body->prop;
		StaticPropsGL_Stream( &w.body->place, w.first );
		bool chrome = false;
		for ( size_t i = 0; i < p.groups.size(); i++ )
		{
			sps_group_t g = p.groups[i];
			if ( g.additive != additive )
				continue;
			g.texture = s_Textures[ w.textures + i ];
			StaticPropsGL_SetState( &g );
			if ( g.chrome != chrome )
			{
				// the coordinates of the chrome meshes lie after the vertices, from vertex p.chrome on
				chrome = g.chrome;
				const int floats = ( w.first + (int)p.shade.size() ) * SPGL_STREAM_FLOATS - p.chrome * 2;
				StaticPropsGL_StreamCoords( &w.body->place, chrome ? floats * (int)sizeof( float ) : -1 );
			}
			StaticPropsGL_Draw( &g, &w.body->place );
#ifdef SBO_TEST_COMMANDS
			s_iTestDraws++;
#endif
		}
	}
}

// The reflections, as StudioDrawMirrorCopies draws them: their triangles turn the other way around, and what is on the
// view's side of the mirror is cut off
static void DrawReflections( bool additive )
{
	vec3_t origin, up, right, normal;
	IEngineStudio.GetViewInfo( origin, up, right, normal );
	const bool winding = MirrorGL_BeginWinding();
	gEngfuncs.pTriAPI->CullFace( winding ? TRI_FRONT : TRI_NONE );
	const bool clip = MirrorGL_Begin();
	for ( int k = 0; k < Mirror_Count(); k++ )
	{
		const sbo_mirror_t *mirror = Mirror_Get( k );
		if ( clip )
			MirrorGL_SetPlane( mirror->axis, mirror->plane, origin[ mirror->axis ] > mirror->plane ? -1 : 1, origin, normal, right, up );
		DrawWaiting( k, additive );
	}
	if ( clip )
		MirrorGL_End();
	if ( winding )
		MirrorGL_EndWinding();
	gEngfuncs.pTriAPI->CullFace( TRI_FRONT );
}

void StudioBuffers_ViewEnd( void )
{
	s_bCollect = false;
	if ( !s_pVertices )
		return;
	s_pVertices = NULL;
	const bool kept = StaticPropsGL_StreamClose();
	if ( kept )
	{
		gEngfuncs.pTriAPI->CullFace( TRI_FRONT );
		IEngineStudio.SetupRenderer( kRenderNormal );
		StaticPropsGL_Begin();
		for ( int pass = 0; pass < ( s_bAdditive ? 2 : 1 ); pass++ )
		{
			if ( s_bMirrors )
				DrawReflections( pass == 1 );
			DrawWaiting( -1, pass == 1 );
		}
		StaticPropsGL_End();
		IEngineStudio.RestoreRenderer();
	}
	s_iVertices = 0;
	s_Waiting.clear();
	s_Textures.clear();
}

model_t *StudioBuffers_AnyModel( void )
{
	return s_pAnyModel;
}
