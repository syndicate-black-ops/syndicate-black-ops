//=========================================================
// SBO 2.3 env_static: the props drawn from OpenGL buffers (static_props_gl.h).
//
// The engine works out every vertex and every normal of a model again in each frame and sends them one by one. An
// env_static never moves: a prop with a normal render mode, no render effect and a pose that stands still is put into
// buffers, its vertices where they stand in the world, and every frame needs one draw call per texture. That is done
// while the props of a map arrive, a few in each frame and wherever the player is: getting to a new part of the map
// takes no time. The engine gets one entity for all props (StaticPropsDraw_End) and calls the studio renderer with it in
// every view it draws: the main view, the 3D sky, screens and the spectator inset.
//
// The picture is the one the engine draws: the props in its order, and of each one its meshes in their order and with
// their state (SPS_BuildGroups), its light (SPS_EngineLight with the light sample it has for the prop), its fullbright
// pass (StudioRenderFullbright) and its reflections (StudioDrawMirrorCopies). A prop with baked light
// (static_props_light.cpp) has its baked colors, and dynamic light in a pass over them (StudioDrawBakedPropDynamic).
//
// An animated prop (static_props_moving.h) has the vertices of the parts that the view shows worked out from its bones
// in every view, and its colors when its light or the direction of a bone changes; the rest of it is in the buffers.
//
// The light sample is the engine's own (StudioDynamicLight). It is taken again when a dynamic light reaches the prop,
// in every frame while light styles change it, and otherwise a few times a second; the colors are made again when it is
// another one, or when gamma or brightness change.
//
// Some props are drawn as any other model (StudioDrawModel), in their place in the order: with a render effect or
// sequence events, animated with baked light, or not in the buffers yet; and for a frame a prop that an entity light
// reaches (the engine adds it per vertex) and an animated one that a mirror shows. Handed to the engine one by one: props with another render mode (it sorts them by their
// distance), and every prop on the software renderer, without buffer objects, with r_drawentities 2 and up,
// r_fullbright 2 and up or r_shadows.
//=========================================================

#include <vector>	// before cl_util.h (its fabs macro breaks the standard headers)

#include "hud.h"
#include "cl_util.h"
#include "const.h"
#include "entity_types.h"
#include "cl_entity.h"
#include "com_model.h"
#include "pm_defs.h"
#include "studio.h"
#include "dlight.h"
#include "r_efx.h"
#include "triangleapi.h"
#include "r_studioint.h"
#include "studio_util.h"
#include "StudioModelRenderer.h"
#include "GameStudioModelRenderer.h"
#include "mirror.h"
#include "mirror_gl.h"
#include "static_props.h"
#include "static_props_draw.h"
#include "static_props_gl.h"
#include "static_props_light.h"
#include "static_props_moving.h"
#include "static_props_shared.h"
#include "static_props_studio.h"
#include "studio_buffers.h"

#include <string.h>
#include <math.h>

extern engine_studio_api_t IEngineStudio;
extern "C" playermove_t *pmove;	// pm_shared.c (the client's player move: the engine's hull functions)

#define LIST_ENT_TAG		0x5350524C	// "SPRL": curstate.iuser3 of the entity that stands for the props

#define BUILD_VERTICES		8192		// put into buffers in one frame; the props after these are drawn as models till then
#define MAX_OUTSIDE			128			// points that stand for the parts of a prop outside its box
#define LIGHT_INTERVAL		0.25f		// seconds: a light sample is at most this old
#define STYLE_INTERVAL		0.05f		// and that of a prop whose light a light style has changed before
#define STYLE_TIME			10.0f		// seconds after such a change in which it is sampled every frame

enum
{
	PROP_NEW,		// not looked at yet
	PROP_WAITING,	// stands still, not in the buffers yet
	PROP_BUILT,		// in the buffers
	PROP_MODEL,		// drawn as a model
	PROP_ENGINE,	// handed to the engine
};

struct static_draw_t
{
	int				state;		// PROP_*
	cl_entity_t		*ent;
	bool			sky;		// drawn in the sky pass only

	sps_box_t		box;		// around its vertices, for the view cone (PROP_BUILT)
	vec3_t			mins, maxs;	// the box of its visibility test (StaticPropsDraw_Add)
	bool			measured;	// outside is known
	std::vector<float>	outside;	// points of its parts outside that box, three floats each
	vec3_t			outmins, outmaxs;	// around these points
	size_t			seen;		// the point that was in sight last
	spgl_place_t	place;
	int				vertices;
	std::vector<sps_group_t> groups;	// its triangles, in the order they are drawn
	bool			animated;	// its pose changes
	spm_prop_t		*moving;	// an animated prop in the buffers, NULL: another one
	int				points;		// its first vertex of those the view brought (StaticPropsGL_StartPoints)
	bool			baked;		// it has baked light
	bool			engineLight;	// some of the vertices have the engine's light

	bool			lit;		// the light sample below was taken
	int				ambient, shade;
	float			color[3], lightvec[3];
	double			lightTime;	// when
	double			styleTime;	// until then it is taken every frame (0: no light style has changed it)
	bool			dynamic;	// a dynamic light reached the prop then
	bool			colors;		// the colors in the buffer are those of the sample
	int				gamma;		// and of this gamma table (static_prop_gamma_t.made)

	// baked light: what the sample has over it, and what the second colors in the buffer were made of
	bool			added;
	int				addAmbient, addShade, addGamma;
	float			addColor[3], addVec[3];
};

static static_draw_t	s_Draw[ STATICPROP_MAX_PROPS ];
static int				s_List[ STATICPROP_MAX_PROPS ];		// this frame's props
static int				s_iList = 0;
static bool				s_bActive = false;	// this frame's props can be drawn from buffers
static bool				s_bRebuild = false;	// start over with the next frame
static int				s_iBuild = 0;		// vertices that can still be put into buffers in this frame
static int				s_iHighest = 0;		// props in s_Draw are below this index
static cl_entity_t		s_ListEntity;

static cvar_t			*s_pDrawEntities, *s_pFullbright, *s_pShadows;

#ifdef SBO_TEST_COMMANDS
static int				s_iTestMode = 1;	// 2: the animated props as models
static int				s_iTestViews, s_iTestBuffers, s_iTestDraws, s_iTestModels, s_iTestSamples, s_iTestColors;	// since the last report

// test_cl_staticbuffers 0: every prop drawn by the engine, 1: from buffers again, 2: the animated ones as models; without
// a value: what was drawn since the last call
static void StaticPropsDraw_TestCommand( void )
{
	if ( gEngfuncs.Cmd_Argc() > 1 )
		s_iTestMode = atoi( gEngfuncs.Cmd_Argv( 1 ) );
	int built = 0, vertices = 0;
	for ( int i = 0; i < s_iHighest; i++ )
	{
		if ( s_Draw[i].state == PROP_BUILT )
		{
			built++;
			vertices += s_Draw[i].vertices;
		}
	}
	int chunks, kbytes;
	StaticPropsGL_Usage( &chunks, &kbytes );
	gEngfuncs.Con_Printf( "test_cl_staticbuffers %d: %d props in buffers (%d vertices, %d sets, %d KB); views %d, props from buffers %d in %d draws, as models %d, light samples %d, colors made %d\n",
		s_iTestMode, built, vertices, chunks, kbytes, s_iTestViews, s_iTestBuffers, s_iTestDraws, s_iTestModels, s_iTestSamples, s_iTestColors );
	s_iTestViews = s_iTestBuffers = s_iTestDraws = s_iTestModels = s_iTestSamples = s_iTestColors = 0;
}
#define TEST_COUNT( n )	( n )++
#else
#define TEST_COUNT( n )
#endif

//--------------------------------------------------------- the engine's dynamic lights

// The engine's arrays: a light is given out from the first free place on, and with none in use that is the first one
// (Trinity renderer: bsprenderer.cpp). Asked at every map start, the lowest address counts.
#define ENGINE_DLIGHTS	32
#define ENGINE_ELIGHTS	64
static dlight_t			*s_pDLights, *s_pELights;

struct frame_light_t
{
	float	origin[3], radius;
};
static frame_light_t	s_FrameDLights[ ENGINE_DLIGHTS ], s_FrameELights[ ENGINE_ELIGHTS ];
static int				s_iFrameDLights, s_iFrameELights;

static int FrameLights( const dlight_t *lights, int count, double time, frame_light_t *out )
{
	int n = 0;
	for ( int i = 0; lights && i < count; i++ )
	{
		if ( lights[i].die < time || lights[i].radius <= 0 )
			continue;
		VectorCopy( lights[i].origin, out[n].origin );
		out[n].radius = lights[i].radius;
		n++;
	}
	return n;
}

static float DistanceSquared( const float *a, const float *b )
{
	vec3_t d;
	VectorSubtract( a, b, d );
	return DotProduct( d, d );
}

// does the engine's light sample at this point hold a dynamic light?
static bool DynamicLightAt( const float *origin )
{
	for ( int i = 0; i < s_iFrameDLights; i++ )
	{
		if ( DistanceSquared( s_FrameDLights[i].origin, origin ) < s_FrameDLights[i].radius * s_FrameDLights[i].radius )
			return true;
	}
	return false;
}

// and that of a prop, taken at its origin or at its info_light_origin?
static bool DynamicLightOn( const cl_entity_t *ent )
{
	vec3_t lightOrigin;
	return s_iFrameDLights > 0 && ( DynamicLightAt( ent->origin ) ||
		( StaticProps_LightOrigin( ent, lightOrigin ) && DynamicLightAt( lightOrigin ) ) );
}

// does the engine add an entity light to a model here? It leaves out one that is weaker than 0.004: radius^2 /
// distance^2 (R_StudioEntityLight)
static bool EntityLightAt( const float *origin )
{
	for ( int i = 0; i < s_iFrameELights; i++ )
	{
		if ( DistanceSquared( s_FrameELights[i].origin, origin ) * 0.004f < s_FrameELights[i].radius * s_FrameELights[i].radius )
			return true;
	}
	return false;
}

bool StaticPropsDraw_EntityLightAt( const float *origin, double time )
{
	s_iFrameELights = FrameLights( s_pELights, ENGINE_ELIGHTS, time, s_FrameELights );
	return EntityLightAt( origin );
}

bool StaticPropsDraw_Active( void )
{
	return s_bActive;
}

//--------------------------------------------------------- the list

void StaticPropsDraw_Reset( void )
{
	for ( int i = 0; i < s_iHighest; i++ )
	{
		s_Draw[i].state = PROP_NEW;
		s_Draw[i].ent = NULL;
		std::vector<sps_group_t>().swap( s_Draw[i].groups );
		delete s_Draw[i].moving;
		s_Draw[i].moving = NULL;
		std::vector<float>().swap( s_Draw[i].outside );
	}
	s_iHighest = 0;
	s_iList = 0;
	s_bActive = s_bRebuild = false;
	StaticPropsGL_FreeAll();
}

void StaticPropsDraw_VidInit( void )
{
	StaticPropsDraw_Reset();

	if ( gEngfuncs.pEfxAPI )
	{
		dlight_t *dl = gEngfuncs.pEfxAPI->CL_AllocDlight( 0 );
		if ( dl && ( !s_pDLights || dl < s_pDLights ) )
			s_pDLights = dl;
		dl = gEngfuncs.pEfxAPI->CL_AllocElight( 0 );
		if ( dl && ( !s_pELights || dl < s_pELights ) )
			s_pELights = dl;
	}
	if ( IEngineStudio.GetCvar )
	{
		s_pDrawEntities = IEngineStudio.GetCvar( "r_drawentities" );
		s_pFullbright = IEngineStudio.GetCvar( "r_fullbright" );
		s_pShadows = IEngineStudio.GetCvar( "r_shadows" );
	}
#ifdef SBO_TEST_COMMANDS
	static bool s_bCommand = false;
	if ( !s_bCommand )
	{
		s_bCommand = true;
		gEngfuncs.pfnAddCommand( "test_cl_staticbuffers", StaticPropsDraw_TestCommand );
	}
#endif
}

void StaticPropsDraw_Changed( int id )
{
	if ( id < 0 || id >= STATICPROP_MAX_PROPS )
		return;
	if ( s_Draw[id].state == PROP_BUILT )
		s_bRebuild = true;	// its room in the buffers is given back with all the others'
	else
		s_Draw[id].state = PROP_NEW;
}

void StaticPropsDraw_Begin( void )
{
	bool fresh = false;
	s_iList = 0;
	s_iBuild = BUILD_VERTICES;
	s_bActive = IEngineStudio.IsHardware() == 1 && StaticPropsGL_Available( &fresh );
	if ( fresh || s_bRebuild )
	{
		const bool active = s_bActive;
		StaticPropsDraw_Reset();
		s_bActive = active;
	}
	if ( ( s_pDrawEntities && s_pDrawEntities->value >= 2 ) || ( s_pFullbright && s_pFullbright->value >= 2 ) ||
		( s_pShadows && s_pShadows->value ) )
		s_bActive = false;
#ifdef SBO_TEST_COMMANDS
	if ( !s_iTestMode )
		s_bActive = false;
#endif
}

// How a prop is drawn (PROP_*)
static int PropState( const cl_entity_t *ent, bool *animated )
{
	*animated = false;
	if ( ent->curstate.rendermode != kRenderNormal )
		return PROP_ENGINE;

	studiohdr_t *hdr = (studiohdr_t *)IEngineStudio.Mod_Extradata( ent->model );
	const studiohdr_t *texhdr = hdr ? (studiohdr_t *)StaticPropLight_TextureHeader( ent->model, hdr ) : NULL;
	if ( !texhdr )
		return PROP_MODEL;
	const mstudiotexture_t *tex = (mstudiotexture_t *)( (byte *)texhdr + texhdr->textureindex );
	bool palette = false;	// a paletted texture: only the engine sets its palette
	for ( int i = 0; i < texhdr->numtextures; i++ )
		palette |= ( tex[i].index >> 16 ) != 0;

	if ( palette || ent->curstate.renderfx != kRenderFxNone )
		return PROP_MODEL;
	if ( hdr->numbodyparts <= 0 || hdr->numbones <= 0 || hdr->numbones > MAXSTUDIOBONES || hdr->numseq <= 0 )
		return PROP_MODEL;
	const int sequence = ent->curstate.sequence > 0 && ent->curstate.sequence < hdr->numseq ? ent->curstate.sequence : 0;
	const mstudioseqdesc_t *seq = (mstudioseqdesc_t *)( (byte *)hdr + hdr->seqindex ) + sequence;
	if ( seq->numevents > 0 )
		return PROP_MODEL;
	*animated = seq->numframes > 1 && ent->curstate.framerate != 0;

	const int vertices = SPS_BodyEntries( hdr, ent->curstate.body );
	return vertices > 0 && vertices <= SPGL_MAX_VERTICES ? PROP_WAITING : PROP_MODEL;
}

bool StaticPropsDraw_Add( int id, cl_entity_t *ent, bool sky, const float *mins, const float *maxs )
{
	if ( !s_bActive || id < 0 || id >= STATICPROP_MAX_PROPS )
		return false;

	static_draw_t *d = &s_Draw[id];
	if ( d->state == PROP_NEW )
	{
		if ( id >= s_iHighest )
			s_iHighest = id + 1;
		d->state = PropState( ent, &d->animated );
		d->measured = false;
		d->outside.clear();
		d->lit = d->colors = d->dynamic = d->added = false;
		d->styleTime = 0;
		d->addGamma = -1;
		VectorCopy( mins, d->mins );
		VectorCopy( maxs, d->maxs );
	}
	if ( d->state == PROP_ENGINE )
		return false;
	d->ent = ent;
	d->sky = sky;
	s_List[ s_iList++ ] = id;
	return true;
}

void StaticPropsDraw_End( void )
{
	// the engine calls the studio renderer for a studio model. Without a prop the entity is still where the monsters and
	// players are drawn
	const cl_entity_t *first = s_iList ? s_Draw[ s_List[0] ].ent : NULL;
	model_t *model = first ? first->model : ( s_bActive ? StudioBuffers_AnyModel() : NULL );
	if ( !model )
		return;
	s_ListEntity = cl_entity_t();
	s_ListEntity.model = model;
	if ( first )
	{
		VectorCopy( first->origin, s_ListEntity.origin );
		VectorCopy( first->origin, s_ListEntity.curstate.origin );
	}
	s_ListEntity.curstate.solid = SOLID_NOT;
	s_ListEntity.curstate.movetype = MOVETYPE_NONE;
	s_ListEntity.curstate.iuser3 = LIST_ENT_TAG;
	gEngfuncs.CL_CreateVisibleEntity( ET_NORMAL, &s_ListEntity );
}

bool StaticPropsDraw_IsList( const cl_entity_t *ent )
{
	return ent->index == 0 && ent->curstate.iuser3 == LIST_ENT_TAG;
}

//--------------------------------------------------------- what goes into the buffers

static float s_Vertices[ SPGL_MAX_VERTICES * SPGL_VERTEX_FLOATS ];
static float s_Colors[ SPGL_MAX_VERTICES * SPGL_COLOR_FLOATS ];

// The renderer's current model, transform and bones for a prop; the header with its textures, NULL when the model is
// gone
studiohdr_t *CStudioModelRenderer::StudioStaticPropPose( cl_entity_t *ent )
{
	m_pCurrentEntity = ent;
	m_pPlayerInfo = NULL;
	m_pRenderModel = ent->model;
	m_pStudioHeader = (studiohdr_t *)IEngineStudio.Mod_Extradata( m_pRenderModel );
	if ( !m_pStudioHeader )
		return NULL;
	studiohdr_t *texhdr = (studiohdr_t *)StaticPropLight_TextureHeader( m_pRenderModel, m_pStudioHeader );
	IEngineStudio.StudioSetHeader( m_pStudioHeader );
	IEngineStudio.SetRenderModel( m_pRenderModel );
	StudioSetUpTransform( 0 );
	StudioSetupBones();
	return texhdr;
}

static hull_t *MapHull( void )	// its point hull
{
	const cl_entity_t *world = gEngfuncs.GetEntityByIndex( 0 );
	hull_t *hull = world && world->model ? &world->model->hulls[0] : NULL;
	return hull && hull->clipnodes && hull->planes && hull->firstclipnode < hull->lastclipnode ? hull : NULL;
}

// open space of the map, all that a PVS can hold: not in a wall and not in a sky brush
static bool InOpenSpace( const float *point )
{
	hull_t *hull = MapHull();
	if ( !hull || !pmove || !pmove->PM_HullPointContents )
		return false;
	const int contents = pmove->PM_HullPointContents( hull, hull->firstclipnode, (float *)point );
	return contents != CONTENTS_SOLID && contents != CONTENTS_SKY;
}

// is a point in the PVS of the view being drawn, and nothing of the map between it and the eye?
static bool InSight( const float *eye, const float *point )
{
	static_assert( sizeof( sps_node_t ) == sizeof( dclipnode_t ) && sizeof( sps_plane_t ) == sizeof( mplane_t ), "the engine's hull_t" );
	if ( !StaticProps_InPVS( point, point ) )
		return false;
	const hull_t *hull = MapHull();
	return hull && SPS_InSight( (const sps_node_t *)hull->clipnodes, hull->firstclipnode, hull->lastclipnode,
		(const sps_plane_t *)hull->planes, eye, point );
}

// The vertices of a prop as it stands go to s_Vertices, in the order of the triangle commands: that of the baked record.
// Then the parts of it that are outside the box of its visibility test. Returns its meshes; triangles: how many it has
int CStudioModelRenderer::StudioMeasureStaticProp( struct static_draw_t *d, const studiohdr_t *texhdr, int *triangles )
{
	const studiohdr_t *hdr = m_pStudioHeader;
	const byte *base = (byte *)hdr;
	const mstudiotexture_t *tex = (mstudiotexture_t *)( (byte *)texhdr + texhdr->textureindex );
	const int body = d->ent->curstate.body, skin = d->ent->curstate.skin;

	static vec3_t verts[ MAXSTUDIOVERTS ];
	const void *submodel = NULL;	// the one verts holds
	bool outside = false;
	int meshes = 0;
	*triangles = 0;
	d->vertices = 0;
	sps_mesh_t m;
	SPS_FirstMesh( &m );
	while ( SPS_NextMesh( hdr, texhdr, body, skin, d->baked, &m ) )
	{
		const mstudiomodel_t *sub = (const mstudiomodel_t *)m.submodel;
		const int numverts = min( sub->numverts, MAXSTUDIOVERTS );
		if ( submodel != m.submodel )
		{
			const vec3_t *pverts = (vec3_t *)( base + sub->vertindex );
			const byte *bone = base + sub->vertinfoindex;
			for ( int v = 0; v < numverts; v++ )
				VectorTransform( pverts[v], (*m_pbonetransform)[ bone[v] ], verts[v] );
			submodel = m.submodel;
		}

		const float s = tex[ m.texture ].width > 0 ? 1.0f / tex[ m.texture ].width : 1.0f;
		const float t = tex[ m.texture ].height > 0 ? 1.0f / tex[ m.texture ].height : 1.0f;
		float *out = s_Vertices + m.entry * SPGL_VERTEX_FLOATS;
		const short *cmds = m.tricmds;
		int c;
		while ( ( c = *cmds++ ) != 0 )
		{
			for ( c = abs( c ); c > 0; c--, cmds += 4, out += SPGL_VERTEX_FLOATS )
			{
				VectorCopy( verts[ cmds[0] >= 0 && cmds[0] < numverts ? cmds[0] : 0 ], out );
				out[3] = cmds[2] * s;
				out[4] = cmds[3] * t;
				for ( int k = 0; k < 3; k++ )
					outside |= out[k] < d->mins[k] || out[k] > d->maxs[k];
			}
		}
		d->vertices = m.entry + m.entries;
		*triangles += m.triangles;
		meshes++;
	}

	d->measured = true;
	d->outside.clear();
	d->seen = 0;
	if ( !outside )
		return meshes;
	static std::vector<unsigned short> indices;
	indices.resize( *triangles * 3 + 1 );
	int numIndices = 0;
	SPS_FirstMesh( &m );
	while ( SPS_NextMesh( hdr, texhdr, body, skin, d->baked, &m ) )
		numIndices += SPS_MeshIndices( m.tricmds, m.entry, &indices[ numIndices ] );
	static float points[ MAX_OUTSIDE * 3 ];
	const int count = SPS_PointsOutside( s_Vertices, SPGL_VERTEX_FLOATS, &indices[0], numIndices, d->mins, d->maxs, InOpenSpace, points, MAX_OUTSIDE );
	d->outside.assign( points, points + count * 3 );
	for ( int i = 0; i < count; i++ )
	{
		for ( int k = 0; k < 3; k++ )
		{
			const float v = points[ i * 3 + k ];
			d->outmins[k] = i == 0 ? v : min( d->outmins[k], v );
			d->outmaxs[k] = i == 0 ? v : max( d->outmaxs[k], v );
		}
	}
	return meshes;
}

// Put a prop's triangles into the buffers; its colors come later. False: it does not fit there.
bool CStudioModelRenderer::StudioBuildStaticProp( struct static_draw_t *d )
{
	const studiohdr_t *texhdr = StudioStaticPropPose( d->ent );
	if ( !texhdr )
		return false;
	const studiohdr_t *hdr = m_pStudioHeader;
	const mstudiotexture_t *tex = (mstudiotexture_t *)( (byte *)texhdr + texhdr->textureindex );
	d->baked = StaticProps_BakedLight( d->ent, hdr ) != NULL;
	int triangles;
	const int meshes = StudioMeasureStaticProp( d, texhdr, &triangles );
	if ( d->animated )
		return StudioBuildMovingProp( d, texhdr );

	static std::vector<unsigned short> indices;
	static std::vector<sps_group_t> groups;
	indices.resize( triangles * 3 + 1 );
	groups.resize( meshes + 1 );
	int numIndices = 0;
	const int numGroups = SPS_BuildGroups( hdr, texhdr, d->ent->curstate.body, d->ent->curstate.skin, d->baked, &indices[0],
		&numIndices, &groups[0], meshes );
	if ( numGroups <= 0 )
		return false;
	for ( int i = 0; i < numGroups; i++ )
		groups[i].texture = (unsigned int)tex[ groups[i].texture ].index;

	if ( !StaticPropsGL_Alloc( d->vertices, numIndices > 0 ? numIndices : 1, &d->place ) )
		return false;
	for ( int i = 0; i < numIndices; i++ )
		indices[i] = (unsigned short)( indices[i] + d->place.vertex );
	StaticPropsGL_SetGeometry( &d->place, s_Vertices, d->vertices, &indices[0], numIndices );
	d->groups.assign( groups.begin(), groups.begin() + numGroups );

	SPS_BoxAround( s_Vertices, d->vertices, SPGL_VERTEX_FLOATS, *m_protationmatrix, &d->box );
	d->colors = false;
	return true;
}

// The same for an animated prop: its texture coordinates and triangles
bool CStudioModelRenderer::StudioBuildMovingProp( struct static_draw_t *d, const studiohdr_t *texhdr )
{
	if ( d->baked )
		return false;	// lit in one pose (StudioDrawBakedProp)
	spm_prop_t *p = new spm_prop_t;
	const int body = d->ent->curstate.body, skin = d->ent->curstate.skin;
	if ( !SPM_Build( m_pStudioHeader, texhdr, body, skin, p ) || p->indices.empty() ||
		!StaticPropsGL_Alloc( (int)p->shade.size(), (int)p->indices.size(), &d->place ) )
	{
		delete p;
		return false;
	}
	const int vertices = (int)p->shade.size();
	for ( int i = 0; i < vertices; i++ )
	{
		float *v = s_Vertices + i * SPGL_VERTEX_FLOATS;
		v[0] = v[1] = v[2] = 0;	// not used
		v[3] = p->coords[ i * 2 ];
		v[4] = p->coords[ i * 2 + 1 ];
	}
	StaticPropsGL_SetGeometry( &d->place, s_Vertices, vertices, &p->indices[0], (int)p->indices.size() );
	const mstudiotexture_t *tex = (mstudiotexture_t *)( (byte *)texhdr + texhdr->textureindex );
	d->groups = p->groups;
	for ( size_t i = 0; i < d->groups.size(); i++ )
		d->groups[i].texture = (unsigned int)tex[ d->groups[i].texture ].index;
	d->vertices = vertices;
	d->moving = p;
	d->engineLight = p->engineLight;
	return true;
}

// The engine's light for the vertices of a mesh's triangle commands: a light sample and its direction; transforms: the
// bones' light transforms
static void EngineColors( const studiohdr_t *hdr, const sps_mesh_t &m, const float transforms[][3][4], const int *gamma,
	int ambient, int shade, const float *color, const float *lightvec, float *out )
{
	const mstudiomodel_t *sub = (const mstudiomodel_t *)m.submodel;
	const vec3_t *norms = (vec3_t *)( (byte *)hdr + sub->normindex );
	const byte *normbone = (byte *)hdr + sub->norminfoindex;
	const bool flatshade = ( m.flags & STUDIO_NF_FLATSHADE ) != 0;
	const short *cmds = m.tricmds;
	vec3_t light = { 0, 0, 0 };
	int n, last = -1, bone = -1;
	float l = 0;
	while ( ( n = *cmds++ ) != 0 )
	{
		for ( n = abs( n ); n > 0; n--, cmds += 4, out += SPGL_COLOR_FLOATS )
		{
			const int ni = cmds[1] >= 0 && cmds[1] < sub->numnorms ? cmds[1] : 0;
			if ( ni != last )
			{
				if ( normbone[ni] != bone )
				{
					bone = normbone[ni];
					SPS_BoneLight( transforms[bone], lightvec, light );
				}
				l = SPS_EngineLight( gamma, ambient, (float)shade, flatshade, DotProduct( norms[ni], light ) );
				last = ni;
			}
			out[0] = l * color[0];
			out[1] = l * color[1];
			out[2] = l * color[2];
		}
	}
}

// The colors of a prop's vertices with the light sample it has
void CStudioModelRenderer::StudioColorStaticProp( struct static_draw_t *d, const struct static_prop_gamma_t &gamma )
{
	const studiohdr_t *texhdr = StudioStaticPropPose( d->ent );
	if ( !texhdr )
		return;
	const studiohdr_t *hdr = m_pStudioHeader;
	const unsigned char *rgb = StaticProps_BakedLight( d->ent, hdr );
	const float full = SPS_FullLight( gamma.model );

	d->engineLight = false;
	sps_mesh_t m;
	SPS_FirstMesh( &m );
	while ( SPS_NextMesh( hdr, texhdr, d->ent->curstate.body, d->ent->curstate.skin, rgb != NULL, &m ) )
	{
		if ( m.draw.chrome )
			continue;	// sent by hand

		float *out = s_Colors + m.entry * SPGL_COLOR_FLOATS;
		const unsigned char *c = rgb ? rgb + 3 * m.entry : NULL;

		if ( m.draw.light == SPS_LIGHT_BAKED )
		{
			for ( int i = 0; i < m.entries * 3; i++ )
				out[i] = gamma.baked[ c[i] ] * ( 1.0f / 255.0f );
			continue;
		}
		if ( m.draw.light == SPS_LIGHT_FULL )
		{
			for ( int i = 0; i < m.entries * 3; i++ )
				out[i] = full;
			continue;
		}

		d->engineLight = true;
		EngineColors( hdr, m, *m_plighttransform, gamma.model, d->ambient, d->shade, d->color, d->lightvec, out );
	}

	StaticPropsGL_SetColors( &d->place, s_Colors, d->vertices );
	d->colors = true;
	d->gamma = gamma.made;
	TEST_COUNT( s_iTestColors );
}

// The second colors of a baked prop: the light that its sample has over the baked light (ambient, shade), as
// StudioDrawBakedPropDynamic adds it. False: no room for them.
bool CStudioModelRenderer::StudioAddLightStaticProp( struct static_draw_t *d, const struct static_prop_gamma_t &gamma, int ambient, int shade )
{
	if ( d->addGamma == gamma.made && d->addAmbient == ambient && d->addShade == shade &&
		VectorCompare( d->addColor, d->color ) && VectorCompare( d->addVec, d->lightvec ) )
		return true;

	const studiohdr_t *texhdr = StudioStaticPropPose( d->ent );
	if ( !texhdr )
		return false;
	sps_mesh_t m;
	SPS_FirstMesh( &m );
	while ( SPS_NextMesh( m_pStudioHeader, texhdr, d->ent->curstate.body, d->ent->curstate.skin, true, &m ) )
	{
		if ( m.draw.dynamic && !m.draw.chrome )
			EngineColors( m_pStudioHeader, m, *m_plighttransform, gamma.model, ambient, shade, d->color, d->lightvec, s_Colors + m.entry * SPGL_COLOR_FLOATS );
	}
	if ( !StaticPropsGL_SetLight( &d->place, s_Colors, d->vertices ) )
		return false;
	d->addAmbient = ambient;
	d->addShade = shade;
	d->addGamma = gamma.made;
	VectorCopy( d->color, d->addColor );
	VectorCopy( d->lightvec, d->addVec );
	TEST_COUNT( s_iTestColors );
	return true;
}

// Take the engine's light sample of a prop (dynamic: a dynamic light reaches it); true when a light style that was still
// for some time has changed it
bool CStudioModelRenderer::StudioLightStaticProp( struct static_draw_t *d, bool dynamic )
{
	alight_t lighting = alight_t();
	vec3_t dir = { 0, 0, 0 };
	lighting.plightvec = dir;
	for ( int k = 0; k < 3; k++ )
		(*m_protationmatrix)[k][3] = d->ent->origin[k];	// the engine measures the dynamic lights from it
	StudioDynamicLight_LightOrigin( d->ent, &lighting, m_protationmatrix );
	TEST_COUNT( s_iTestSamples );

	const bool changed = !d->lit || lighting.ambientlight != d->ambient || lighting.shadelight != d->shade ||
		!VectorCompare( lighting.color, d->color ) || !VectorCompare( dir, d->lightvec );
	const bool style = changed && d->lit && !dynamic && !d->dynamic, still = m_clTime >= d->styleTime;
	if ( style )
		d->styleTime = m_clTime + STYLE_TIME;
	d->ambient = lighting.ambientlight;
	d->shade = lighting.shadelight;
	VectorCopy( lighting.color, d->color );
	VectorCopy( dir, d->lightvec );
	d->lightTime = m_clTime;
	d->dynamic = dynamic;
	d->lit = true;
	if ( changed && d->engineLight )
		d->colors = false;
	return style && still;
}

//--------------------------------------------------------- animated props

static std::vector<float> s_Points;	// the vertices of the view's animated props

// An animated prop as it is now: the vertices of its parts in the view go to s_Points, from number *points on, which
// then counts the prop's too, and new colors to the buffer. False: the view shows nothing of it.
bool CStudioModelRenderer::StudioPoseMovingProp( struct static_draw_t *d, const struct static_prop_gamma_t &gamma, const float planes[5][4], int *points )
{
	spm_prop_t *p = d->moving;
	if ( !StudioStaticPropPose( d->ent ) )
		return false;
	bool chrome = false;	// sent by hand, whole
	for ( size_t i = 0; i < d->groups.size(); i++ )
		chrome |= d->groups[i].chrome;
	if ( !SPM_Cull( p, *m_pbonetransform, planes ) && !chrome )
		return false;

	d->points = *points;
	*points += d->vertices;
	if ( s_Points.size() < (size_t)*points * SPGL_POINT_FLOATS )
		s_Points.resize( (size_t)*points * SPGL_POINT_FLOATS );
	SPM_Points( p, *m_pbonetransform, &s_Points[ d->points * SPGL_POINT_FLOATS ] );

	const spm_light_t light = { gamma.model, gamma.made, d->ambient, d->shade, d->color, d->lightvec };
	for ( size_t i = 0; i < p->blocks.size(); i++ )
	{
		spm_block_t *b = &p->blocks[i];
		if ( p->seen[ b->part ] && SPM_Colors( p, b, *m_plighttransform, &light, s_Colors ) )
		{
			StaticPropsGL_SetColorsAt( &d->place, b->vertex, s_Colors, b->vertices );
			TEST_COUNT( s_iTestColors );
		}
	}
	return true;
}

// What StudioPoseMovingProp worked out, into the buffer: the vertices that lie together in one go
static void SetPoints( const static_draw_t *d )
{
	const spm_prop_t *p = d->moving;
	for ( size_t i = 0; i < p->blocks.size(); )
	{
		if ( !p->seen[ p->blocks[i].part ] )
		{
			i++;
			continue;
		}
		const int first = p->blocks[i].vertex;
		int end = first;
		for ( ; i < p->blocks.size() && p->seen[ p->blocks[i].part ]; i++ )
			end = p->blocks[i].vertex + p->blocks[i].vertices;
		StaticPropsGL_SetPoints( d->points + first, &s_Points[ ( d->points + first ) * SPGL_POINT_FLOATS ], end - first );
	}
}

void CStudioModelRenderer::StudioDrawMovingProp( struct static_draw_t *d )
{
	static std::vector<int> first, count;
	first.resize( d->moving->runs.size() + 1 );
	count.resize( d->moving->runs.size() + 1 );
	for ( size_t i = 0; i < d->groups.size(); i++ )
	{
		const sps_group_t *group = &d->groups[i];
		const int ranges = group->chrome ? 0 : SPM_Ranges( d->moving, (int)i, &first[0], &count[0] );
		if ( !ranges && !group->chrome )
			continue;
		StaticPropsGL_SetState( group );
		if ( group->chrome )
			StudioDrawStaticChrome( d, group, false );
		else
			StaticPropsGL_DrawMoving( &d->place, d->points, &first[0], &count[0], ranges );
		TEST_COUNT( s_iTestDraws );
	}
}

//--------------------------------------------------------- drawing

// Does the view being drawn show the prop? By its zones, its draw distance and the box around it against the view's PVS,
// or while a part of it outside of that box is in sight
static bool InView( int id, static_draw_t *d )
{
	if ( !StaticProps_InReach( id ) )
		return false;
	if ( StaticProps_PropInPVS( d->ent, d->sky, d->mins, d->maxs ) )
		return true;
	if ( d->outside.empty() || !StaticProps_InPVS( d->outmins, d->outmaxs ) )
		return false;
	vec3_t eye;
	StaticProps_Eye( id, eye );
	const size_t count = d->outside.size();
	for ( size_t i = 0; i < count; i += 3 )
	{
		const size_t at = ( d->seen + i ) % count;
		if ( InSight( eye, &d->outside[ at ] ) )
		{
			d->seen = at;
			return true;
		}
	}
	return false;
}

// what a view shows of the list
struct static_shown_t
{
	int				id;
	bool			view;		// in the view itself
	bool			model;		// drawn as a model
	unsigned int	mirrors;	// bit i: in mirror i (MAX_MIRRORS is 32)
};
static static_shown_t	s_Shown[ STATICPROP_MAX_PROPS ];

// the engine's studio state and ours for draws from the buffers
static bool s_bBuffers = false;

static void BuffersBegin( void )
{
	if ( s_bBuffers )
		return;
	s_bBuffers = true;
	gEngfuncs.pTriAPI->CullFace( TRI_FRONT );
	IEngineStudio.SetupRenderer( kRenderNormal );
	StaticPropsGL_Begin();
}

static void BuffersEnd( void )
{
	if ( !s_bBuffers )
		return;
	s_bBuffers = false;
	StaticPropsGL_End();
	IEngineStudio.RestoreRenderer();
}

// A chrome mesh of a prop, by hand; added: with the light that the light pass adds
void CStudioModelRenderer::StudioDrawStaticChrome( struct static_draw_t *d, const sps_group_t *group, bool added )
{
	const studiohdr_t *texhdr = StudioStaticPropPose( d->ent );
	if ( !texhdr )
		return;
	m_lighting.ambientlight = added ? d->addAmbient : d->ambient;
	m_lighting.shadelight = added ? d->addShade : d->shade;
	VectorCopy( d->color, m_lighting.color );
	VectorCopy( d->lightvec, m_vLightVec );
	m_lighting.plightvec = m_vLightVec;
	StudioDrawStaticMesh( texhdr, group->part, group->mesh, added );
}

// A prop from the buffers: its meshes, then the dynamic light over its baked ones
void CStudioModelRenderer::StudioDrawStaticProp( struct static_draw_t *d )
{
	for ( int pass = 0; pass < ( d->added ? 2 : 1 ); pass++ )
	{
		StaticPropsGL_LightPass( pass == 1 );
		for ( size_t i = 0; i < d->groups.size(); i++ )
		{
			const sps_group_t *group = &d->groups[i];
			if ( pass == 1 && !group->dynamic )
				continue;
			StaticPropsGL_SetState( group );
			if ( group->chrome )
				StudioDrawStaticChrome( d, group, pass == 1 );
			else
				StaticPropsGL_Draw( group, &d->place );
			TEST_COUNT( s_iTestDraws );
		}
	}
	StaticPropsGL_LightPass( false );
}

// What the mirrors show of a prop (mirrors: a bit for each), as StudioDrawMirrorCopies
void CStudioModelRenderer::StudioDrawStaticMirrors( struct static_draw_t *d, unsigned int mirrors )
{
	const bool winding = MirrorGL_BeginWinding();
	gEngfuncs.pTriAPI->CullFace( winding ? TRI_FRONT : TRI_NONE );
	const bool clip = MirrorGL_Begin();
	for ( int k = 0; k < Mirror_Count(); k++ )
	{
		if ( !( mirrors & ( 1u << k ) ) )
			continue;
		const sbo_mirror_t *mirror = Mirror_Get( k );
		if ( clip )
			MirrorGL_SetPlane( mirror->axis, mirror->plane, m_vRenderOrigin[ mirror->axis ] > mirror->plane ? -1 : 1,
				m_vRenderOrigin, m_vNormal, m_vRight, m_vUp );
		StaticPropsGL_PushMirror( mirror->axis, mirror->plane );
		StudioDrawStaticProp( d );
		StaticPropsGL_PopMirror();
	}
	if ( clip )
		MirrorGL_End();
	if ( winding )
		MirrorGL_EndWinding();
	gEngfuncs.pTriAPI->CullFace( TRI_FRONT );
}

// The props, for one view (the engine's current entity is the one of StaticPropsDraw_End)
int CStudioModelRenderer::StudioDrawStaticProps( int flags )
{
	cl_entity_t *list = IEngineStudio.GetCurrentEntity();
	if ( flags & STUDIO_RENDER )
		StudioBuffers_ViewEnd();	// the monsters and players
	if ( !( flags & STUDIO_RENDER ) || !s_iList )
		return 0;

	IEngineStudio.GetTimes( &m_nFrameCount, &m_clTime, &m_clOldTime );
	IEngineStudio.GetViewInfo( m_vRenderOrigin, m_vUp, m_vRight, m_vNormal );
	s_iFrameDLights = FrameLights( s_pDLights, ENGINE_DLIGHTS, m_clTime, s_FrameDLights );
	s_iFrameELights = FrameLights( s_pELights, ENGINE_ELIGHTS, m_clTime, s_FrameELights );

	static_prop_gamma_t gamma;
	StaticPropLight_Gamma( &gamma );

	float projection[16], modelview[16], view[16], planes[5][4];
	StaticPropsGL_GetView( projection, modelview );
	SPS_ViewMatrix( projection, modelview, view );
	SPS_ViewPlanes( view, planes );
	const int mirrors = Mirror_Count();

	// what the view shows, with its light
	int shown = 0;
	bool styles = false;	// a light style changed the light of a prop
	for ( int i = 0; i < s_iList; i++ )
	{
		const int id = s_List[i];
		static_draw_t *d = &s_Draw[id];
		// into the buffers with it, whether this view shows it or not
		if ( d->state == PROP_WAITING && s_iBuild > 0 )
		{
			d->vertices = 0;
			d->state = StudioBuildStaticProp( d ) ? PROP_BUILT : PROP_MODEL;
			s_iBuild -= d->vertices;
			if ( d->state == PROP_BUILT )
			{
				StudioLightStaticProp( d, DynamicLightOn( d->ent ) );
				if ( !d->moving )
					StudioColorStaticProp( d, gamma );
			}
		}
		else if ( d->state == PROP_MODEL && !d->measured && s_iBuild > 0 )
		{
			d->measured = true;
			d->baked = false;
			const studiohdr_t *texhdr = StudioStaticPropPose( d->ent );
			const int vertices = texhdr ? SPS_BodyEntries( m_pStudioHeader, d->ent->curstate.body ) : 0;
			int triangles;
			if ( vertices > 0 && vertices <= SPGL_MAX_VERTICES )
				StudioMeasureStaticProp( d, texhdr, &triangles );
			s_iBuild -= vertices;
		}
		if ( d->sky != gHUD.m_bSkyDrawPass || !InView( id, d ) )
			continue;

		static_shown_t *v = &s_Shown[ shown ];
		v->id = id;
		v->mirrors = 0;
		bool model = d->state != PROP_BUILT || EntityLightAt( d->ent->origin );
		for ( int k = 0; k < mirrors && d->moving && !model; k++ )
			model = Mirror_Reflects( Mirror_Get( k ), d->ent->origin, m_vRenderOrigin );
#ifdef SBO_TEST_COMMANDS
		model |= d->moving && s_iTestMode == 2;
#endif
		if ( model )
		{
			v->model = true;	// StudioDrawModel looks for itself where it is seen
			shown++;
			continue;
		}
		v->model = false;
		v->view = d->moving || !SPS_BoxOutside( planes, &d->box );
		for ( int k = 0; k < mirrors && !d->moving; k++ )
		{
			const sbo_mirror_t *mirror = Mirror_Get( k );
			if ( !Mirror_Reflects( mirror, d->ent->origin, m_vRenderOrigin ) )
				continue;
			sps_box_t box;
			SPS_BoxReflect( &d->box, mirror->axis, mirror->plane, &box );
			if ( !SPS_BoxOutside( planes, &box ) )
				v->mirrors |= 1u << k;
		}
		if ( !v->view && !v->mirrors )
			continue;
		shown++;

		// the light sample, at most one in a frame
		if ( d->lit && d->lightTime == m_clTime )
			continue;
		const bool dynamic = DynamicLightOn( d->ent );
		// the props differ in this, or all of them would be sampled in the same frames
		const float interval = ( d->styleTime > 0 ? STYLE_INTERVAL : LIGHT_INTERVAL ) * ( 0.5f + 0.5f * ( ( id * 37 ) & 63 ) / 63.0f );
		if ( !d->lit || dynamic || d->dynamic || m_clTime < d->styleTime || fabs( m_clTime - d->lightTime ) >= interval )
			styles |= StudioLightStaticProp( d, dynamic );
	}

	int points = 0;	// the vertices of the animated ones
	for ( int i = 0; i < shown; i++ )
	{
		static_shown_t *v = &s_Shown[i];
		static_draw_t *d = &s_Draw[ v->id ];
		if ( v->model )
			continue;

		// the other props that this light style lights change in the same frame
		if ( styles && d->lightTime != m_clTime )
			StudioLightStaticProp( d, false );
		if ( d->moving )
		{
			v->view = StudioPoseMovingProp( d, gamma, planes, &points );
			continue;
		}
		if ( d->baked )
		{
			float ambient, shade;
			d->added = StaticPropLight_Dynamic( v->id, (float)d->ambient, (float)d->shade, &ambient, &shade );
			if ( d->added && !StudioAddLightStaticProp( d, gamma, (int)ambient, (int)shade ) )
				v->model = true;
		}
		if ( !v->model && ( !d->colors || d->gamma != gamma.made ) )
			StudioColorStaticProp( d, gamma );
	}
	if ( points )
	{
		const bool room = StaticPropsGL_StartPoints( points );
		for ( int i = 0; i < shown; i++ )
		{
			static_shown_t *v = &s_Shown[i];
			if ( v->model || !v->view || !s_Draw[ v->id ].moving )
				continue;
			if ( room )
				SetPoints( &s_Draw[ v->id ] );
			else
				v->model = true;
		}
	}

	TEST_COUNT( s_iTestViews );
	static cl_entity_t saved;
	saved = *list;
	for ( int i = 0; i < shown; i++ )
	{
		const static_shown_t *v = &s_Shown[i];
		static_draw_t *d = &s_Draw[ v->id ];
		if ( v->model )
		{
			BuffersEnd();
			*list = *d->ent;
			StudioDrawModel( flags );	// its reflections too
			TEST_COUNT( s_iTestModels );
			continue;
		}

		if ( !v->view && !v->mirrors )
			continue;
		BuffersBegin();
		( *m_pModelsDrawn )++;
		if ( v->view )
		{
			if ( d->moving )
				StudioDrawMovingProp( d );
			else
				StudioDrawStaticProp( d );
			TEST_COUNT( s_iTestBuffers );
		}
		if ( v->mirrors )
			StudioDrawStaticMirrors( d, v->mirrors );
	}
	BuffersEnd();

	*list = saved;
	m_pCurrentEntity = list;
	return 1;
}
