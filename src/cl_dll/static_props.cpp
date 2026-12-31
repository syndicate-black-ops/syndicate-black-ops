//=========================================================
// SBO 2.0 env_static, client side: see static_props.h, game_shared/static_props_shared.h and docs/ENV_STATIC.md.
//
// Written for SBO (XDM draws its env_static with its own render system). Each prop is a cl_entity_t of this file. The
// model is loaded by name (IEngineStudio.Mod_ForName), so it takes no slot in the precache list the server sends; the
// server offers the file for download (PRECACHE_GENERIC). No model: no prop. Loading takes 0.01 to 0.2 seconds each, so
// warm large models at InitHUD and resolve each name when its first prop arrives.
//
// How they are drawn: every frame (HUD_CreateEntities) the props go to static_props_draw.cpp, which draws them in each
// view: the main view, its 3D sky, and the second view of a frame (a spectator's inset, the Game Master's window). A
// prop that has to be drawn by the engine (StaticPropsDraw_Add) is handed to it with CL_CreateVisibleEntity.
//
// What a view shows (static_props_draw.cpp InView; the engine gets its props when a view of the frame before showed them,
// and GameStudioModelRenderer.cpp R_StudioDrawModel leaves them out of the view that does not):
// - The view's PVS (TriAPI BoxInPVS: the leaves the engine marked last) holds a leaf that a cube around the prop's origin
//   reaches, as wide as the box of the model's header turned any way (StaticProps_UpdateBox). It is wider than the prop:
//   the PVS knows the map's open space only, and what stands outside the map, behind its sky brushes, is seen all the
//   same. A model that is larger than its header says (none there: 64 units) also shows while one of its parts outside
//   the cube is in sight; with a right box in the header there is no such part. Not wider than this: the PVS holds much
//   that is hidden, and the sky hides nothing, a prop of another area drawn by mistake is seen through it.
// - Zones (env_static "zones", func_prop_zone boxes): the view's origin is inside one of the prop's boxes.
// - "fademaxdist" (Source's prop_static key, without its fade band): the view is at most that far
//   from the prop's box (the model's box turned and scaled as the prop stands), the distance shrunk by the zoom (a scope
//   keeps a prop as long as it keeps its size on the screen). A sky prop's distance is measured in the sky room, from
//   the sky camera's eye (view.cpp V_SkyViewStart), in sky-room units. A hard cut: a fade needs a transparent render
//   mode, which drops the baked light and changes how masked textures draw.
// - A prop flagged "In the 3D sky" stands in the env_sky sky room: only while the 3D sky is on, and only in the sky pass
//   (the engine's props: GameStudioModelRenderer.cpp R_StudioDrawModel, StaticProps_IsSkyProp). Its PVS is that of the
//   sky camera's eye, so on a map with several sky rooms each sky pass draws only that room's props. It holds a sky prop
//   by its box or by its origin (StaticProps_PropInPVS): what flies high over the sky room is all outside the map, where
//   there is no leaf. For the engine's props: that of the last sky pass (StaticProps_SkyPassDone); until the first one,
//   and again after a SetSky (another camera, the sky on or off), every sky prop is handed over.
//=========================================================

#include "hud.h"
#include "cl_util.h"
#include "parsemsg.h"
#include "const.h"
#include "entity_types.h"
#include "cl_entity.h"
#include "com_model.h"
#include "studio.h"
#include "triangleapi.h"
#include "r_studioint.h"
#include "static_props.h"
#include "static_prop_preload.h"
#include "static_props_shared.h"
#include "static_props_light.h"
#include "static_props_draw.h"
#include "studio_buffers.h"
#include "studio_util.h"

#include <string.h>
#include <math.h>

extern engine_studio_api_t IEngineStudio;

struct client_static_model_t
{
	char		name[64];
	model_t		*model;
	BOOL		tried;		// Mod_ForName was called (a missing file is not looked for every frame)
	vec3_t		mins, maxs;	// the model's box at scale 1
	vec3_t		seqmins, seqmaxs;	// SBO 2.3: its sequences' boxes together (studiomdl makes them from the vertices),
								// else mins / maxs: for a prop whose own sequence has none (StaticProps_SequenceBox)
};

struct client_static_prop_t
{
	BOOL		used;
	BOOL		visible;
	BOOL		sky;		// SBO 2.1: STATICPROP_F_SKY
	BOOL		skyInPVS;	// SBO 2.3: a sky prop in the last sky pass's PVS (StaticProps_SkyPassDone)
	BOOL		engine;		// SBO 2.3: drawn by the engine, not by static_props_draw.cpp
	BOOL		mainInPVS;	// and in the main view's PVS (StaticProps_SetView; with a second view only)
	float		feedTime;	// when a camera's view last showed it (StaticProps_FeedDone); 0: never
	int			model;
	cl_entity_t	ent;
	BOOL		hasLightOrigin;	// SBO 2.0 info_light_origin: lit from lightorigin
	vec3_t		lightorigin;
	bool		hasZones;		// SBO 2.3: drawn only with the view in one of these boxes, else everywhere
	static_zones_t	zones;
	float		fadeMaxDist;	// SBO 2.3: "fademaxdist", 0 drawn at any distance
	vec3_t		boxmin, boxmax;	// SBO 2.3: the model's box as the prop stands (turned, scaled)
	vec3_t		absmin, absmax;	// for the PVS test
};

// SBO 2.3: func_prop_zone boxes, by zone id
struct client_static_zone_t
{
	BOOL		used;
	vec3_t		mins, maxs;
};
static client_static_zone_t s_Zones[ STATICPROP_MAX_ZONES ];

// SBO 2.0 info_light_origin, by the number the server gave it
static vec3_t s_LightOrigins[ STATICPROP_MAX_PROPS ];

// SBO 2.3: the views of a frame: the main one (0) and a second one (1: a spectator's inset, the Game Master's window)
struct static_view_t
{
	vec3_t			origin;
	static_zones_t	zones;		// the zone boxes it is in (StaticProps_UpdateZones)
	bool			known;		// it has been in one since the map started
};
static static_view_t s_Views[3];	// STATICPROPS_VIEW_*
static int s_iView = 0;				// the one being drawn (StaticProps_SetView)
static int s_iFrame = 0;			// counts StaticProps_CreateEntities calls
static int s_iSecondFrame = -2;		// the last frame that had a second view

// SBO 2.0 info_light_origin: a prop's entity carries this in curstate.iuser3 and its id in iuser4, so the renderer
// finds the prop whatever copy of the entity the engine hands it
#define STATICPROP_ENT_TAG	0x53505250	// "SPRP"

#define STATICPROP_FEED_TIME	0.5f	// seconds: longer than between two pictures of a camera

static client_static_model_t s_Models[ STATICPROP_MAX_MODELS ];
static client_static_prop_t s_Props[ STATICPROP_MAX_PROPS ];
static int s_iHighest;	// props in use are below this index

// SBO 2.3: the sky camera the sky props' skyInPVS was tested from (a new one: every sky prop until the next test)
static vec3_t s_vecSkyTestPos;
static int s_iSkyTestMode = -1;

#ifdef SBO_TEST_COMMANDS
static float s_flTestClear;		// when the last CLEAR came
#endif

static void StaticProps_Clear( void )
{
	for ( int i = 0; i < STATICPROP_MAX_MODELS; i++ )
	{
		s_Models[i].name[0] = '\0';
		s_Models[i].model = NULL;
		s_Models[i].tried = FALSE;
	}
	for ( int i = 0; i < STATICPROP_MAX_PROPS; i++ )
		s_Props[i].used = FALSE;
	for ( int i = 0; i < STATICPROP_MAX_ZONES; i++ )
		s_Zones[i].used = FALSE;
	s_Views[0].known = s_Views[1].known = s_Views[2].known = false;
	s_iHighest = 0;
	s_iSkyTestMode = -1;
	StaticPropsDraw_Reset();
}

// the model of a prop, loaded the first time it is asked for; NULL if the file is missing or not a studio model
static model_t *StaticProps_Model( int i )
{
	client_static_model_t *m = &s_Models[i];

	if ( !m->tried )
	{
		m->tried = TRUE;
		m->model = NULL;
		if ( m->name[0] && IEngineStudio.Mod_ForName )
		{
			model_t *mod = IEngineStudio.Mod_ForName( m->name, 0 );
			if ( mod && mod->type == mod_studio )
			{
				m->model = mod;

				// the box: the studio header's clipping box, else its movement hull, else 64 units around
				studiohdr_t *pHdr = IEngineStudio.Mod_Extradata ? (studiohdr_t *)IEngineStudio.Mod_Extradata( mod ) : NULL;
				bool bBox = false;
				if ( pHdr )
				{
					if ( pHdr->bbmin[0] < pHdr->bbmax[0] )
					{
						VectorCopy( pHdr->bbmin, m->mins );
						VectorCopy( pHdr->bbmax, m->maxs );
						bBox = true;
					}
					else if ( pHdr->min[0] < pHdr->max[0] )
					{
						VectorCopy( pHdr->min, m->mins );
						VectorCopy( pHdr->max, m->maxs );
						bBox = true;
					}
				}
				if ( !bBox )
				{
					m->mins[0] = m->mins[1] = m->mins[2] = -64;
					m->maxs[0] = m->maxs[1] = m->maxs[2] = 64;
				}

				// SBO 2.3: the sequences' boxes (most models have no box in the header, and then the one above is a
				// guess)
				VectorCopy( m->mins, m->seqmins );
				VectorCopy( m->maxs, m->seqmaxs );
				bool bSeq = false;
				if ( pHdr && pHdr->numseq > 0 && pHdr->seqindex > 0 && pHdr->seqindex + pHdr->numseq * (int)sizeof( mstudioseqdesc_t ) <= pHdr->length )
				{
					const mstudioseqdesc_t *pSeq = (const mstudioseqdesc_t *)( (const byte *)pHdr + pHdr->seqindex );
					for ( int s = 0; s < pHdr->numseq; s++ )
					{
						if ( !( pSeq[s].bbmin[0] <= pSeq[s].bbmax[0] && pSeq[s].bbmin[1] <= pSeq[s].bbmax[1]
							&& pSeq[s].bbmin[2] <= pSeq[s].bbmax[2] ) )
							continue;
						for ( int k = 0; k < 3; k++ )
						{
							if ( !bSeq || pSeq[s].bbmin[k] < m->seqmins[k] )
								m->seqmins[k] = pSeq[s].bbmin[k];
							if ( !bSeq || pSeq[s].bbmax[k] > m->seqmaxs[k] )
								m->seqmaxs[k] = pSeq[s].bbmax[k];
						}
						bSeq = true;
					}
				}
			}
			else
				gEngfuncs.Con_DPrintf( "env_static: model \"%s\" missing or not a studio model\n", m->name );
		}
	}
	return m->model;
}

// SBO 2.3: the box of the sequence the prop plays, which never changes. The box around all of the model's sequences says
// little: a scientist's is 1735 units high, because one of them throws him across the room
static void StaticProps_SequenceBox( const client_static_prop_t *p, float *mins, float *maxs )
{
	VectorCopy( s_Models[ p->model ].seqmins, mins );
	VectorCopy( s_Models[ p->model ].seqmaxs, maxs );

	const studiohdr_t *pHdr = p->ent.model && IEngineStudio.Mod_Extradata ? (const studiohdr_t *)IEngineStudio.Mod_Extradata( p->ent.model ) : NULL;
	if ( !pHdr || pHdr->numseq <= 0 || pHdr->seqindex <= 0 || pHdr->seqindex + pHdr->numseq * (int)sizeof( mstudioseqdesc_t ) > pHdr->length )
		return;

	// a sequence the model does not have: the studio renderer plays the first one
	const int s = p->ent.curstate.sequence;
	const mstudioseqdesc_t *pSeq = (const mstudioseqdesc_t *)( (const byte *)pHdr + pHdr->seqindex ) + ( s >= 0 && s < pHdr->numseq ? s : 0 );
	if ( pSeq->bbmin[0] <= pSeq->bbmax[0] && pSeq->bbmin[1] <= pSeq->bbmax[1] && pSeq->bbmin[2] <= pSeq->bbmax[2] )
	{
		VectorCopy( pSeq->bbmin, mins );
		VectorCopy( pSeq->bbmax, maxs );
	}
}

static void StaticProps_UpdateBox( client_static_prop_t *p )
{
	const client_static_model_t *m = &s_Models[ p->model ];
	float scale = p->ent.curstate.scale > 0 ? p->ent.curstate.scale : 1.0f;

	// SBO 2.3: the sequences' box's eight corners turned as the studio renderer turns the model (StudioSetUpTransform: pitch
	// negated) and scaled around the origin
	vec3_t angles;
	VectorCopy( p->ent.angles, angles );
	angles[PITCH] = -angles[PITCH];
	float matrix[3][4];
	AngleMatrix( angles, matrix );
	vec3_t mins, maxs;
	StaticProps_SequenceBox( p, mins, maxs );
	for ( int c = 0; c < 8; c++ )
	{
		vec3_t corner, out;
		corner[0] = ( ( c & 1 ) ? maxs[0] : mins[0] ) * scale;
		corner[1] = ( ( c & 2 ) ? maxs[1] : mins[1] ) * scale;
		corner[2] = ( ( c & 4 ) ? maxs[2] : mins[2] ) * scale;
		VectorTransform( corner, matrix, out );
		for ( int k = 0; k < 3; k++ )
		{
			const float v = p->ent.origin[k] + out[k];
			if ( c == 0 || v < p->boxmin[k] )
				p->boxmin[k] = v;
			if ( c == 0 || v > p->boxmax[k] )
				p->boxmax[k] = v;
		}
	}

	// For the PVS: a cube around the origin that holds the box of the model's header turned any way. A body of a model (one
	// building of a street) may stand outside the map while the model as a whole reaches into it. A sky prop: the box
	// above, a cube would reach into the sky room next to it
	if ( p->sky )
	{
		VectorCopy( p->boxmin, p->absmin );
		VectorCopy( p->boxmax, p->absmax );
		return;
	}
	float r = 0;
	for ( int k = 0; k < 3; k++ )
	{
		const float a = fabs( m->mins[k] ), b = fabs( m->maxs[k] );
		r += ( a > b ? a : b ) * ( a > b ? a : b );
	}
	r = sqrt( r ) * scale;
	for ( int k = 0; k < 3; k++ )
	{
		p->absmin[k] = p->ent.origin[k] - r;
		p->absmax[k] = p->ent.origin[k] + r;
	}
}

static void StaticProps_Set( const static_prop_msg_t *m )
{
	client_static_prop_t *p = &s_Props[ m->id ];
	memset( p, 0, sizeof( *p ) );
	p->used = TRUE;
	p->visible = m->visible;
	p->sky = m->sky;
	p->skyInPVS = p->mainInPVS = TRUE;	// SBO 2.3: until they are tested
	p->feedTime = 0;
	p->model = m->model;
	p->hasLightOrigin = m->light >= 0 && m->light < STATICPROP_MAX_PROPS;
	if ( p->hasLightOrigin )
		VectorCopy( s_LightOrigins[ m->light ], p->lightorigin );
	p->hasZones = !m->zones.Empty();
	p->zones = m->zones;
	p->fadeMaxDist = (float)m->fade;

	cl_entity_t *ent = &p->ent;
	for ( int k = 0; k < 3; k++ )
	{
		ent->origin[k] = m->origin[k] / 8.0f;
		ent->angles[k] = (signed char)m->angles[k] * ( 360.0f / 256.0f );	// as READ_ANGLE
	}
	VectorCopy( ent->origin, ent->curstate.origin );
	VectorCopy( ent->angles, ent->curstate.angles );
	ent->curstate.rendermode = m->render[0];
	ent->curstate.renderfx = m->render[1];
	ent->curstate.rendercolor.r = m->render[2];
	ent->curstate.rendercolor.g = m->render[3];
	ent->curstate.rendercolor.b = m->render[4];
	ent->curstate.renderamt = m->render[5];
	ent->curstate.body = m->body;
	ent->curstate.skin = m->skin;
	ent->curstate.sequence = m->sequence;
	ent->curstate.scale = m->scale / 256.0f;
	ent->curstate.framerate = m->framerate / 256.0f;
	ent->curstate.animtime = gEngfuncs.GetClientTime();
	ent->curstate.solid = SOLID_NOT;
	ent->curstate.movetype = MOVETYPE_NONE;
	ent->index = 0;		// not a server entity
	ent->curstate.iuser3 = STATICPROP_ENT_TAG;	// SBO 2.0: StaticProps_LightOrigin
	ent->curstate.iuser4 = m->id;
	ent->baseline = ent->curstate;
	ent->prevstate = ent->curstate;

	ent->model = StaticProps_Model( p->model );
	if ( ent->model )
		StaticProps_UpdateBox( p );

	if ( m->id + 1 > s_iHighest )
		s_iHighest = m->id + 1;
	StaticPropsDraw_Changed( m->id );
}

static int MsgFunc_StaticProp( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );

	int type = READ_BYTE();

	switch ( type )
	{
	case STATICPROP_CLEAR:
		StaticProps_Clear();
#ifdef SBO_TEST_COMMANDS
		s_flTestClear = gEngfuncs.GetClientTime();
#endif
		break;

	case STATICPROP_MODEL:
	{
		int id = READ_BYTE();
		const char *name = READ_STRING();
		if ( !READ_OK() || id < 0 || id >= STATICPROP_MAX_MODELS )
			break;
		client_static_model_t *m = &s_Models[id];
		strncpy( m->name, name, sizeof( m->name ) - 1 );
		m->name[ sizeof( m->name ) - 1 ] = '\0';
		m->model = NULL;
		m->tried = FALSE;
		break;
	}

	case STATICPROP_PROP:
	{
		const unsigned char *data = (const unsigned char *)pbuf;
		static_prop_msg_t m;
		m.zones.Clear();	// no prop before the first one
		int size;
		for ( int at = 1; at < iSize && ( size = StaticProp_Unpack( data + at, iSize - at, &m ) ) > 0; at += size )
			StaticProps_Set( &m );
		break;
	}

	case STATICPROP_VISIBLE:
	{
		int id = READ_SHORT();
		int visible = READ_BYTE();
		if ( READ_OK() && id >= 0 && id < STATICPROP_MAX_PROPS && s_Props[id].used )
		{
			s_Props[id].visible = visible != 0;
			if ( visible )
				s_Props[id].ent.curstate.animtime = gEngfuncs.GetClientTime();	// XDM: the animation starts again
		}
		break;
	}

	case STATICPROP_LIGHTORIGIN:	// SBO 2.0 info_light_origin
	{
		static_prop_reader_t r = { (const unsigned char *)pbuf, iSize, 1 };
		const int number = r.Get( 2 );
		vec3_t origin;
		for ( int k = 0; k < 3; k++ )
			origin[k] = r.GetSigned( 3 ) / 8.0f;
		if ( r.at <= iSize && number < STATICPROP_MAX_PROPS )
			VectorCopy( origin, s_LightOrigins[ number ] );
		break;
	}

	case STATICPROP_ZONE:	// SBO 2.3 func_prop_zone
	{
		static_prop_reader_t r = { (const unsigned char *)pbuf, iSize, 1 };
		for ( int id = r.Get( 1 ); id < STATICPROP_MAX_ZONES; id++ )
		{
			client_static_zone_t z;
			z.used = TRUE;
			for ( int k = 0; k < 3; k++ )
				z.mins[k] = (float)r.GetSigned( 2 );
			for ( int k = 0; k < 3; k++ )
				z.maxs[k] = (float)r.GetSigned( 2 );
			if ( r.at > iSize )
				break;
			s_Zones[id] = z;
		}
		break;
	}
	default:
		break;
	}

	return 1;
}

// SBO 2.3: the squared distance from a point to a box (0 inside it)
static float StaticProps_BoxDistSq( const float *org, const float *mins, const float *maxs )
{
	float d = 0;
	for ( int k = 0; k < 3; k++ )
	{
		float e = 0;
		if ( org[k] < mins[k] )
			e = mins[k] - org[k];
		else if ( org[k] > maxs[k] )
			e = org[k] - maxs[k];
		d += e * e;
	}
	return d;
}

// SBO 2.3: the zone boxes a view is in: this frame's, or while the view is in no zone at all (a gap the mapper left
// between areas) the last ones it was in; none yet since the map started: every prop is drawn
static void StaticProps_UpdateZones( static_view_t *v )
{
	const float *org = v->origin;
	static_zones_t in;
	in.Clear();
	bool any = false;
	for ( int i = 0; i < STATICPROP_MAX_ZONES; i++ )
	{
		const client_static_zone_t *z = &s_Zones[i];
		if ( z->used && org[0] >= z->mins[0] && org[0] <= z->maxs[0] && org[1] >= z->mins[1] && org[1] <= z->maxs[1]
			&& org[2] >= z->mins[2] && org[2] <= z->maxs[2] )
		{
			in.Add( i );
			any = true;
		}
	}
	if ( any )
	{
		v->zones = in;
		v->known = true;
	}
}

// is one of the prop's zones a zone of the view? (a prop without zones, or no view zone yet: always)
static bool StaticProps_InZones( const static_view_t *v, const client_static_prop_t *p )
{
	return !p->hasZones || !v->known || v->zones.Meets( p->zones );
}

// SBO 2.3: the sky camera's eye for a view's origin (view.cpp V_SkyViewStart: SoHL 1.8 parallax)
static void StaticProps_SkyEye( const float *org, float *eye )
{
	if ( gHUD.m_iSkyScale > 0 )
		VectorMA( gHUD.m_vecSkyPos, 1.0f / gHUD.m_iSkyScale, org, eye );
	else
		VectorCopy( gHUD.m_vecSkyPos, eye );
}

// where a view sees a prop from
static void StaticProps_EyeFor( const static_view_t *v, const client_static_prop_t *p, float *eye )
{
	if ( p->sky )
		StaticProps_SkyEye( v->origin, eye );
	else
		VectorCopy( v->origin, eye );
}

// SBO 2.3 fademaxdist: is the prop near enough to the view (a sky prop: to the sky camera's eye)? The zoom's share of the
// distance: the FOV the frame is drawn with, against the player's own
static bool StaticProps_InDistance( const static_view_t *v, const client_static_prop_t *p )
{
	if ( p->fadeMaxDist <= 0 )
		return true;

	vec3_t eye;
	StaticProps_EyeFor( v, p, eye );
	float flZoom = 1.0f;
	const int iOwnFOV = gHUD.OwnFOV();
	const int iFOV = gHUD.m_iRenderFOV > 0 ? gHUD.m_iRenderFOV : iOwnFOV;
	if ( iFOV > 0 && iFOV < iOwnFOV && iOwnFOV < 180 )
		flZoom = tan( iFOV * ( M_PI / 360.0 ) ) / tan( iOwnFOV * ( M_PI / 360.0 ) );
	const float d = p->fadeMaxDist / flZoom;
	return StaticProps_BoxDistSq( eye, p->boxmin, p->boxmax ) <= d * d;
}

bool StaticProps_InPVS( const float *mins, const float *maxs )
{
	return !gEngfuncs.pTriAPI || !gEngfuncs.pTriAPI->BoxInPVS || gEngfuncs.pTriAPI->BoxInPVS( (float *)mins, (float *)maxs );
}

// is a prop in the PVS, by the box of its visibility test? A sky prop also by its origin, which stands in its sky room
bool StaticProps_PropInPVS( const cl_entity_t *ent, bool sky, const float *mins, const float *maxs )
{
	return StaticProps_InPVS( mins, maxs ) || ( sky && StaticProps_InPVS( ent->origin, ent->origin ) );
}

// does a view show the prop, apart from what is behind walls?
static bool StaticProps_Reaches( const static_view_t *v, const client_static_prop_t *p )
{
	return StaticProps_InZones( v, p ) && StaticProps_InDistance( v, p );
}

bool StaticProps_InReach( int id )
{
	return StaticProps_Reaches( &s_Views[ s_iView ], &s_Props[id] );
}

void StaticProps_Eye( int id, float *eye )
{
	StaticProps_EyeFor( &s_Views[ s_iView ], &s_Props[id], eye );
}

// was one of the engine's props in the PVS of a view of the last frame? last: the view drawn last (BoxInPVS answers for
// it), else the main view of two; a sky prop: that of the last sky pass (its own sky room)
static bool StaticProps_WasInPVS( const client_static_prop_t *p, bool last )
{
	if ( p->sky )
		return p->skyInPVS != FALSE;
	return last ? StaticProps_InPVS( p->absmin, p->absmax ) : p->mainInPVS != FALSE;
}

void StaticProps_SetView( const float *org, int view )
{
	s_iView = view;
	static_view_t *v = &s_Views[ s_iView ];
	if ( view == STATICPROPS_VIEW_FEED )
		v->known = false;	// another camera than the last time
	else if ( view == STATICPROPS_VIEW_SECOND )
	{
		if ( s_iFrame - s_iSecondFrame > 1 )
			v->known = false;	// a new one: nothing of where the last one was
		s_iSecondFrame = s_iFrame;

		// for the engine's props in the next frame: the leaves marked now are still those of the main view
		for ( int i = 0; i < s_iHighest; i++ )
		{
			client_static_prop_t *p = &s_Props[i];
			if ( p->used && p->engine && p->ent.model )
				p->mainInPVS = StaticProps_InPVS( p->absmin, p->absmax ) ? TRUE : FALSE;
		}
	}
	VectorCopy( org, v->origin );
	StaticProps_UpdateZones( v );
}

// which of the engine's props the camera's view shows (BoxInPVS answers for the view drawn last): in the next frames the
// engine gets them for its next picture; the other views leave them out (StaticProps_IsHidden)
void StaticProps_FeedDone( void )
{
	const float now = gEngfuncs.GetClientTime();
	for ( int i = 0; i < s_iHighest; i++ )
	{
		client_static_prop_t *p = &s_Props[i];
		if ( p->used && p->engine && !p->sky && p->ent.model && StaticProps_Reaches( &s_Views[ STATICPROPS_VIEW_FEED ], p ) &&
			StaticProps_InPVS( p->absmin, p->absmax ) )
			p->feedTime = now;
	}
}

static bool StaticProps_InFeed( const client_static_prop_t *p )
{
	if ( p->feedTime <= 0 )
		return false;
	const float age = gEngfuncs.GetClientTime() - p->feedTime;
	return age >= 0 && age < STATICPROP_FEED_TIME;
}

bool StaticProps_IsHidden( const cl_entity_t *ent )
{
	if ( ent->index != 0 || ent->curstate.iuser3 != STATICPROP_ENT_TAG )
		return false;
	const int id = ent->curstate.iuser4;
	if ( id < 0 || id >= STATICPROP_MAX_PROPS || !s_Props[id].used )
		return false;
	const client_static_prop_t *p = &s_Props[id];
	return !( StaticProps_InReach( id ) && StaticProps_PropInPVS( &p->ent, p->sky != FALSE, p->absmin, p->absmax ) );
}

// SBO 2.0 info_light_origin: the point a prop is lit from (FALSE: not a prop, or lit as usual)
BOOL StaticProps_LightOrigin( const cl_entity_t *ent, float *out )
{
	if ( ent->index != 0 || ent->curstate.iuser3 != STATICPROP_ENT_TAG )
		return FALSE;
	const int id = ent->curstate.iuser4;
	if ( id < 0 || id >= STATICPROP_MAX_PROPS || !s_Props[id].used || !s_Props[id].hasLightOrigin )
		return FALSE;
	VectorCopy( s_Props[id].lightorigin, out );
	return TRUE;
}

// SBO 2.1: a prop flagged "In the 3D sky" (drawn in the sky pass only)
bool StaticProps_IsSkyProp( const cl_entity_t *ent )
{
	if ( ent->index != 0 || ent->curstate.iuser3 != STATICPROP_ENT_TAG )
		return false;
	const int id = ent->curstate.iuser4;
	return id >= 0 && id < STATICPROP_MAX_PROPS && s_Props[id].used && s_Props[id].sky;
}

// SBO 2.0 baked vertex light: see static_props.h
const unsigned char *StaticProps_BakedLight( const cl_entity_t *ent, const void *hdr )
{
	if ( ent->index != 0 || ent->curstate.iuser3 != STATICPROP_ENT_TAG )
		return NULL;
	const int id = ent->curstate.iuser4;
	if ( id < 0 || id >= STATICPROP_MAX_PROPS || !s_Props[id].used )
		return NULL;
	const client_static_prop_t *p = &s_Props[id];
	return StaticPropLight_Find( id, s_Models[ p->model ].name, p->ent.origin, p->ent.curstate.body, hdr );
}

// SBO 2.3: right after the main view's sky pass (view.cpp V_SkyViewDone): the leaves the engine marked are those of
// the sky camera's eye, so BoxInPVS tells which sky props that pass could see
void StaticProps_SkyPassDone( void )
{
	for ( int i = 0; i < s_iHighest; i++ )
	{
		client_static_prop_t *p = &s_Props[i];
		if ( p->used && p->sky && p->ent.model )	// the box is known once the model is
			p->skyInPVS = StaticProps_PropInPVS( &p->ent, true, p->absmin, p->absmax ) ? TRUE : FALSE;
	}
}

#ifdef SBO_TEST_COMMANDS
// test_cl_staticlist: what this client has, as test_staticlist prints it on the server; and when each prop came (seconds
// after the CLEAR)
static void StaticProps_TestList( void )
{
	int zones = 0, props = 0;
	for ( int z = 0; z < STATICPROP_MAX_ZONES; z++ )
	{
		const client_static_zone_t *b = &s_Zones[z];
		if ( !b->used )
			continue;
		zones++;
		gEngfuncs.Con_Printf( "staticzone %d %d %d %d %d %d %d\n", z, (int)b->mins[0], (int)b->mins[1], (int)b->mins[2],
			(int)b->maxs[0], (int)b->maxs[1], (int)b->maxs[2] );
	}
	for ( int i = 0; i < s_iHighest; i++ )
	{
		const client_static_prop_t *p = &s_Props[i];
		if ( !p->used )
			continue;
		props++;
		const entity_state_t *e = &p->ent.curstate;
		static_prop_msg_t m = { i, p->model, p->visible != FALSE, p->sky != FALSE, { 0, 0, 0 }, { 0, 0, 0 },
			{ e->rendermode, e->renderfx, e->rendercolor.r, e->rendercolor.g, e->rendercolor.b, e->renderamt },
			e->body, e->skin, e->sequence, (int)( e->framerate * 256.0f ), (int)( e->scale * 256.0f ), -1, p->zones, (int)p->fadeMaxDist };
		int light[3];
		for ( int k = 0; k < 3; k++ )
		{
			m.origin[k] = (int)( p->ent.origin[k] * 8.0f );
			m.angles[k] = (int)( p->ent.angles[k] * ( 256.0f / 360.0f ) ) & 255;
			light[k] = (int)( p->lightorigin[k] * 8.0f );
		}
		char line[ 640 ];
		StaticProp_Describe( m, s_Models[ p->model ].name, p->hasLightOrigin ? light : NULL, line, sizeof( line ) );
		gEngfuncs.Con_Printf( "%s came %.2f\n", line, e->animtime - s_flTestClear );
	}
	gEngfuncs.Con_Printf( "test_cl_staticlist: %d zone boxes, %d props\n", zones, props );
}
#endif

void StaticProps_Init( void )
{
	gEngfuncs.pfnHookUserMsg( "StaticProp", MsgFunc_StaticProp );
#ifdef SBO_TEST_COMMANDS
	gEngfuncs.pfnAddCommand( "test_cl_staticlist", StaticProps_TestList );
#endif
}

extern unsigned StaticProp_ReadHeader( const char *path, void *header, int bytes );

#define PRELOAD_MIN_SIZE	( 4u * 1024 * 1024 )	// a smaller file loads fast enough when its first prop arrives
#define PRELOAD_MAX_TOTAL	( 128u * 1024 * 1024 )	// bounds the extra work on maps with many different models

// Warm the engine cache during map setup. Never retain model pointers across
// resets or populate the live prop table from the BSP. The server owns it.
void StaticProps_Preload()
{
	if ( s_iHighest )
		return;
	const char *level = gEngfuncs.pfnGetLevelName();
	if ( !level || !*level || !IEngineStudio.Mod_ForName )
		return;
	cl_entity_t *world = gEngfuncs.GetEntityByIndex( 0 );
	if ( !world || !world->model || world->model->type != mod_brush ||
		!world->model->entities || strcmp( world->model->name, level ) )
		return;

	unsigned remaining = PRELOAD_MAX_TOTAL;
	char names[STATICPROP_MAX_MODELS][64];
	const int count = prop_preload::Collect( world->model->entities, names, STATICPROP_MAX_PROPS );
	for ( int i = 0; i < count; ++i )
	{
		// The server normally checks the studio header before sending this path.
		studiohdr_t hdr;
		unsigned size = StaticProp_ReadHeader( names[i], &hdr, sizeof( hdr ) );
		if ( size >= PRELOAD_MIN_SIZE && size <= remaining && !memcmp( &hdr.id, "IDST", 4 ) &&
			hdr.version == 10 && hdr.length >= (int)sizeof( hdr ) && (unsigned)hdr.length <= size )
		{
			remaining -= size;
			IEngineStudio.Mod_ForName( names[i], 0 );
		}
	}
}

void StaticProps_Reset( void )
{
	StaticProps_Clear();
	StaticPropLight_Reset();
	StaticPropsDraw_VidInit();
	StudioBuffers_Reset();	// SBO 2.4: nor the other models in the buffers
}

void StaticProps_CreateEntities( void )
{
	StaticProps_UpdateZones( &s_Views[0] );	// with the boxes that have arrived since it was drawn
	const bool second = s_iSecondFrame == s_iFrame;	// the last frame had a second view
	s_iFrame++;

	// SBO 2.3: another sky camera (or the sky switched): every sky prop again until the next sky pass tests them
	if ( gHUD.m_iSkyMode != s_iSkyTestMode || !VectorCompare( gHUD.m_vecSkyPos, s_vecSkyTestPos ) )
	{
		s_iSkyTestMode = gHUD.m_iSkyMode;
		VectorCopy( gHUD.m_vecSkyPos, s_vecSkyTestPos );
		for ( int i = 0; i < s_iHighest; i++ )
			s_Props[i].skyInPVS = TRUE;
	}

	StaticPropsDraw_Begin();
	for ( int i = 0; i < s_iHighest; i++ )
	{
		client_static_prop_t *p = &s_Props[i];
		p->engine = FALSE;
		if ( !p->used || !p->visible || !p->ent.model )
			continue;

		// SBO 2.1: a sky prop only while there is a sky pass to draw it in
		if ( p->sky && gHUD.m_iSkyMode != SKY_ON )
			continue;

		// SBO 2.3: drawn by static_props_draw.cpp, in the views that show it
		p->engine = !StaticPropsDraw_Add( i, &p->ent, p->sky != FALSE, p->absmin, p->absmax );
	}
	// before the engine's props: its list has room for 512 entities, and this one stands for all the others
	StaticPropsDraw_End();

	// The engine draws a prop in every view of the frame and without a test for what is behind walls: only if a view of the
	// last frame showed it
	for ( int i = 0; i < s_iHighest; i++ )
	{
		client_static_prop_t *p = &s_Props[i];
		if ( p->engine && ( ( StaticProps_Reaches( &s_Views[0], p ) && StaticProps_WasInPVS( p, !second ) ) ||
			( second && StaticProps_Reaches( &s_Views[1], p ) && StaticProps_WasInPVS( p, true ) ) || StaticProps_InFeed( p ) ) )
			gEngfuncs.CL_CreateVisibleEntity( ET_NORMAL, &p->ent );
	}
}
