//=========================================================
// env_static -- a decorative studio model drawn by the clients only: no model precache slot, no entity updates,
// and no edict for a prop without a name. Not solid (a clip brush gives collision where needed).
//
// The idea and the keys are XDM's env_static (Xawari, XDM source dlls/environment.cpp CEnvStatic and
// cl_dll/cl_msg_fx.cpp __MsgFunc_StaticEnt; Half-Life 1 SDK license): the server sends each prop in a
// message, the client loads the model by name. The code is written for SBO (XDM keeps an edict per prop and draws
// with its own render system). docs/ENV_STATIC.md.
//
//   * Map load (Spawn): the model is checked (a studio model file of version 10) and offered for download with
//     PRECACHE_GENERIC (plus its texture file and sequence groups), never PRECACHE_MODEL. The prop goes into a
//     table; a prop without a targetname then removes its edict at once (the slot is reused by the next entity).
//   * The clients get the table after their HUD is (re)initialised, a few props at a time (EnvStatic_SendQueued,
//     client_sendqueue.h, like env_particle), so a map with hundreds of props never fills a
//     client's reliable channel; first the props that are drawn where the player is (by their zones). A named prop's
//     "Use" shows or hides it for everybody (one message); removing it (killtarget) hides it for good.
//   * SBO 2.1: flag 4 "In the 3D sky": the clients draw the prop only in the env_sky pass (it stands in the sky room).
//   * SBO 2.3: key "zones": the clients draw the prop only while their view is inside one of the named
//     func_prop_zone brushes (an AABB test per frame). The zone boxes go to the client with the props; the names are
//     looked up when every entity has spawned (EnvStatic_ServerActivate). env_model takes the same key: the server
//     sends it only to players whose view is inside one of its zones (EnvStatic_ZoneSend, AddToFullPack). A prop whose
//     zones have more boxes than fit is shown everywhere, never hidden in the boxes that do not fit
//     (EnvStatic_PropZones).
//   * SBO 2.3: key "fademaxdist" (Source's prop_static key, without its fade band): the clients draw the prop only
//     while their view is at most this far from the prop's box (cl_dll/static_props.cpp).
//   * Everything else is fixed at map start: no key changes, no movement, no parent.
//=========================================================

#include	"extdll.h"
#include	"util.h"
#include	"cbase.h"
#include	"player.h"
#include	"studio.h"
#include	"static_props_shared.h"
#include	"client_sendqueue.h"
#include	"light_origin.h"	// SBO 2.0: "lightorigin"
#include	"com_model.h"	// MAX_EDICTS (SBO 2.3 env_model zones)
#include	<math.h>

extern int gmsgStaticProp;

#define SF_ENVSTATIC_START_INVISIBLE	2	// XDM
#define SF_ENVSTATIC_SKY				4	// SBO 2.1: in the env_sky sky room, drawn in the 3D sky

#define ENVSTATIC_QUEUE_DELAY		0.5f	// after the client's InitHUD, before its first props
#define ENVSTATIC_SEND_INTERVAL		0.1f
#define ENVSTATIC_HOST_INTERVAL		0.05f	// SBO 2.4: to the player who hosts the game, who has no network in between
#define ENVSTATIC_QUEUE_BYTES		600		// props to one client per ENVSTATIC_SEND_INTERVAL (bytes)

struct static_model_t
{
	string_t	name;
	BOOL		valid;
};

struct static_prop_t
{
	int		model;		// index in s_Models
	Vector	origin;
	Vector	angles;
	int		rendermode, renderfx, renderamt;
	Vector	rendercolor;
	int		body, skin, sequence;
	float	scale, framerate;
	BOOL	visible;
	BOOL	sky;		// SBO 2.1: SF_ENVSTATIC_SKY
	string_t	lightorigin;	// SBO 2.0: the info_light_origin it is lit from (light_origin.h)
	int		light;		// in s_Lights, -1: none (EnvStatic_FindShared)
	string_t	zones;		// SBO 2.3: "zones", names of func_prop_zone brushes (iStringNull: drawn everywhere)
	int		zoneList;	// in s_ZoneLists, -1: none, drawn everywhere (EnvStatic_FindShared)
	int		fadeMaxDist;	// SBO 2.3: "fademaxdist" in units (0: drawn at any distance)
};

// What props share, by their names in the map: an info_light_origin, the boxes of a "zones" value. Looked up once per
// map, when every entity has spawned.
struct static_light_t
{
	string_t	name;
	BOOL		found;
	Vector		origin;
};
struct static_zonelist_t
{
	string_t	names;
	static_zones_t	zones;	// empty: none of them exists
};

static static_model_t s_Models[ STATICPROP_MAX_MODELS ];
static int s_iModels;
static static_prop_t s_Props[ STATICPROP_MAX_PROPS ];
static int s_iProps;
static static_light_t s_Lights[ STATICPROP_MAX_PROPS ];
static int s_iLights;
static static_zonelist_t s_ZoneLists[ STATICPROP_MAX_PROPS ];
static int s_iZoneLists;
static BOOL s_bSharedFound;
static BOOL s_bFullNoted;		// the mapper was told of the limits of props and models (once per map each)
static BOOL s_bModelsFullNoted;
static BOOL s_bLightChecked;	// SBO 2.0 baked vertex light: maps/<map>.vlt looked for on this map

// SBO 2.3: func_prop_zone boxes, by zone id (several boxes may share a name: one area of several brushes)
struct static_zone_t
{
	string_t	name;
	Vector		mins, maxs;
	BOOL		partial;	// another box of this name did not fit in s_Zones
};
static static_zone_t s_Zones[ STATICPROP_MAX_ZONES ];
static int s_iZones;
static BOOL s_bZonesFull;	// the map has more boxes than fit in s_Zones

// the "zones" values with more than STATICPROP_MAX_PROP_ZONES boxes that the mapper was told of (one line per value)
#define ENVSTATIC_MAX_NOTED		16
static const char *s_pszZonesNoted[ ENVSTATIC_MAX_NOTED ];
static int s_iZonesNoted;

// a new map: no props (Spawn of the world, before any env_static)
void EnvStatic_Reset( void )
{
	s_iModels = 0;
	s_iProps = 0;
	s_iLights = 0;
	s_iZoneLists = 0;
	s_bSharedFound = FALSE;
	s_bFullNoted = FALSE;
	s_bModelsFullNoted = FALSE;
	s_bLightChecked = FALSE;
	s_iZones = 0;
	s_bZonesFull = FALSE;
	s_iZonesNoted = 0;
}

// SBO 2.3: the zone boxes whose name is in szNames (names split by spaces, commas or semicolons, any case): their ids
// in pIds (at most maxIds); returns how many, 0 when none is found (a name with no func_prop_zone is reported).
// fMore: the area has boxes that are not in pIds: over maxIds, or left out of the map's (CFuncPropZone::Spawn)
static int EnvStatic_FindZones( const char *szNames, unsigned char *pIds, int maxIds, const char *szWho, BOOL &fMore )
{
	fMore = FALSE;
	unsigned char taken[ STATICPROP_MAX_ZONES ];
	memset( taken, 0, sizeof( taken ) );
	int count = 0;
	char name[64];
	const char *c = szNames;

	while ( c && *c )
	{
		while ( *c == ' ' || *c == ',' || *c == ';' || *c == '\t' )
			c++;
		int n = 0;
		while ( *c && *c != ' ' && *c != ',' && *c != ';' && *c != '\t' )
		{
			if ( n < (int)sizeof( name ) - 1 )
				name[ n++ ] = *c;
			c++;
		}
		name[ n ] = '\0';
		if ( !n )
			continue;

		BOOL found = FALSE;
		for ( int z = 0; z < s_iZones; z++ )
		{
			if ( stricmp( STRING( s_Zones[z].name ), name ) )
				continue;
			found = TRUE;
			if ( s_Zones[z].partial )
				fMore = TRUE;
			if ( taken[z] )
				continue;
			if ( count >= maxIds )
			{
				fMore = TRUE;
				return count;
			}
			taken[z] = 1;
			pIds[ count++ ] = (unsigned char)z;
		}
		if ( !found )
		{
			ALERT( at_console, "%s: no func_prop_zone named \"%s\"\n", szWho, name );
			if ( s_bZonesFull )
				fMore = TRUE;	// it may be one that was left out
		}
	}

	return count;
}

// SBO 2.3: the boxes of the zones of one prop (env_static, env_model); none: it is shown everywhere. So is a prop whose
// zones have more boxes than are known here: with some of them only, it would be missing in the others
static void EnvStatic_PropZones( const char *szNames, static_zones_t *pZones, const char *szWho )
{
	unsigned char ids[ STATICPROP_MAX_PROP_ZONES ];
	BOOL fMore;
	const int count = EnvStatic_FindZones( szNames, ids, STATICPROP_MAX_PROP_ZONES, szWho, fMore );
	pZones->Clear();

	if ( !fMore )
	{
		for ( int i = 0; i < count; i++ )
			pZones->Add( ids[i] );
		if ( !count )
			ALERT( at_console, "%s: none of its zones \"%s\" exists, shown everywhere\n", szWho, szNames );
		return;
	}

	if ( count < STATICPROP_MAX_PROP_ZONES )
		return;	// over the map's limit: CFuncPropZone::Spawn told the mapper

	// on every server (not only with developer), once per value: the props of an area have the same one
	for ( int i = 0; i < s_iZonesNoted; i++ )
	{
		if ( !stricmp( s_pszZonesNoted[i], szNames ) )
			return;
	}
	if ( s_iZonesNoted < ENVSTATIC_MAX_NOTED )
	{
		s_pszZonesNoted[ s_iZonesNoted++ ] = szNames;
		g_engfuncs.pfnServerPrint( UTIL_VarArgs( "Map %s: %s: its zones \"%.200s\" have more than %d func_prop_zone boxes: "
			"every prop with these zones is shown everywhere\n", STRING( gpGlobals->mapname ), szWho, szNames,
			STATICPROP_MAX_PROP_ZONES ) );
	}
}

// SBO 2.0: a light origin by its name, SBO 2.3: the boxes of a prop's "zones": the index in s_Lights and s_ZoneLists, -1
// when the map has none of them
static int EnvStatic_FindLight( const static_prop_t *p )
{
	if ( FStringNull( p->lightorigin ) )
		return -1;

	int i = 0;
	while ( i < s_iLights && stricmp( STRING( s_Lights[i].name ), STRING( p->lightorigin ) ) )
		i++;
	if ( i == s_iLights )
	{
		static_light_t *l = &s_Lights[ s_iLights++ ];
		l->name = p->lightorigin;
		l->found = LightOrigin_Find( STRING( p->lightorigin ), l->origin );
	}
	return s_Lights[i].found ? i : -1;
}

static int EnvStatic_FindZoneList( const static_prop_t *p )
{
	if ( FStringNull( p->zones ) )
		return -1;

	int i = 0;
	while ( i < s_iZoneLists && stricmp( STRING( s_ZoneLists[i].names ), STRING( p->zones ) ) )
		i++;
	if ( i == s_iZoneLists )
	{
		static_zonelist_t *l = &s_ZoneLists[ s_iZoneLists++ ];
		char who[96];
		snprintf( who, sizeof( who ), "env_static at (%.0f %.0f %.0f)", p->origin.x, p->origin.y, p->origin.z );
		l->names = p->zones;
		EnvStatic_PropZones( STRING( p->zones ), &l->zones, who );
	}
	return s_ZoneLists[i].zones.Empty() ? -1 : i;
}

static void EnvStatic_FindShared( void )
{
	if ( s_bSharedFound )
		return;
	s_bSharedFound = TRUE;
	for ( int i = 0; i < s_iProps; i++ )
	{
		s_Props[i].light = EnvStatic_FindLight( &s_Props[i] );
		s_Props[i].zoneList = EnvStatic_FindZoneList( &s_Props[i] );
	}
}

//=========================================================
// SBO 2.3: env_model "zones": sent only to players whose view is in one of its boxes (client.cpp AddToFullPack)
//=========================================================
static bool s_bEntZones[ MAX_EDICTS ];	// false: no zones (sent everywhere)
static static_zones_t s_EntZones[ MAX_EDICTS ];
static int s_iEntZoneSerial[ MAX_EDICTS ];

void EnvStatic_SetEntityZones( CBaseEntity *pEntity, const char *szNames )
{
	const int e = pEntity->entindex();
	if ( e <= 0 || e >= MAX_EDICTS )
		return;

	s_bEntZones[ e ] = false;
	if ( !szNames || !*szNames )
		return;

	char who[96];
	snprintf( who, sizeof( who ), "%s at (%.0f %.0f %.0f)", STRING( pEntity->pev->classname ), pEntity->pev->origin.x, pEntity->pev->origin.y, pEntity->pev->origin.z );
	EnvStatic_PropZones( szNames, &s_EntZones[ e ], who );
	s_bEntZones[ e ] = !s_EntZones[ e ].Empty();
	s_iEntZoneSerial[ e ] = pEntity->edict()->serialnumber;
}

void EnvStatic_ClearEntityZones( int e )
{
	if ( e > 0 && e < MAX_EDICTS )
		s_bEntZones[ e ] = false;
}

void EnvStatic_ClientPutInServer( int iPlayer );

void EnvStatic_ClearAllEntityZones( void )
{
	for ( int i = 0; i <= MAX_CLIENTS; i++ )
		EnvStatic_ClientPutInServer( i );
	memset( s_bEntZones, 0, sizeof( s_bEntZones ) );
}

static bool EnvStatic_PointInZone( int z, const Vector &p )
{
	const static_zone_t *b = &s_Zones[z];
	return p.x >= b->mins.x && p.x <= b->maxs.x && p.y >= b->mins.y && p.y <= b->maxs.y
		&& p.z >= b->mins.z && p.z <= b->maxs.z;
}

// SBO 2.3: is the point inside one of these zone boxes? (env_sky "zones")
bool EnvStatic_PointInZones( const unsigned char *pIds, int count, const Vector &p )
{
	for ( int i = 0; i < count; i++ )
	{
		if ( pIds[ i ] < s_iZones && EnvStatic_PointInZone( pIds[ i ], p ) )
			return true;
	}
	return false;
}

// SBO 2.3: is the point inside any func_prop_zone of the map?
bool EnvStatic_PointInAnyZone( const Vector &p )
{
	for ( int z = 0; z < s_iZones; z++ )
	{
		if ( EnvStatic_PointInZone( z, p ) )
			return true;
	}
	return false;
}

// SBO 2.3: env_sky "zones" (effects.cpp): the boxes of these func_prop_zone names that fit in the map's
int EnvStatic_ZoneIds( const char *szNames, unsigned char *pIds, int maxIds, const char *szWho )
{
	BOOL fMore;
	return EnvStatic_FindZones( szNames, pIds, maxIds, szWho, fMore );
}

// The zone boxes the view is in, per player: this frame's, or while it is in no zone at all (a gap the mapper
// left between areas) the last ones it was in; none yet (a player who has not been in a zone since he joined):
// every entity is sent, as the client draws every env_static then
static static_zones_t s_ViewZones[ MAX_CLIENTS + 1 ];
static bool s_bViewZones[ MAX_CLIENTS + 1 ];
static Vector s_vecView[ MAX_CLIENTS + 1 ];		// where the player sees from (EnvStatic_SetView)
static bool s_bViewNew[ MAX_CLIENTS + 1 ];		// its zones are not looked up yet

// a new player in this slot (ClientPutInServer): no last zone yet
void EnvStatic_ClientPutInServer( int iPlayer )
{
	if ( iPlayer >= 1 && iPlayer <= MAX_CLIENTS )
	{
		s_bViewZones[ iPlayer ] = false;
		s_bViewNew[ iPlayer ] = false;
	}
}

// SetupVisibility (client.cpp), once per client and update, before its entities: the point he sees from, which is not
// always his eye (a camera, the watched player)
void EnvStatic_SetView( int iPlayer, const Vector &vecView )
{
	if ( iPlayer >= 1 && iPlayer <= MAX_CLIENTS )
	{
		s_vecView[ iPlayer ] = vecView;
		s_bViewNew[ iPlayer ] = true;
	}
}

// is the view of player h in one of these zone boxes? (see s_ViewZones)
static bool EnvStatic_InViewZones( int h, const static_zones_t &zones )
{
	// the zones of this player's view: once per update
	if ( s_bViewNew[ h ] )
	{
		s_bViewNew[ h ] = false;
		static_zones_t in;
		in.Clear();
		bool any = false;
		for ( int z = 0; z < s_iZones; z++ )
		{
			if ( EnvStatic_PointInZone( z, s_vecView[ h ] ) )
			{
				in.Add( z );
				any = true;
			}
		}
		if ( any )
		{
			s_ViewZones[ h ] = in;
			s_bViewZones[ h ] = true;
		}
	}

	return !s_bViewZones[ h ] || s_ViewZones[ h ].Meets( zones );
}

// FALSE: the entity has zones and the receiver's view is in none of them
bool EnvStatic_ZoneSend( int e, const edict_t *ent, const edict_t *host )
{
	if ( e <= 0 || e >= MAX_EDICTS || !s_bEntZones[ e ] || s_iEntZoneSerial[ e ] != ent->serialnumber || !host )
		return true;

	const int h = ENTINDEX( (edict_t *)host );
	return h < 1 || h > MAX_CLIENTS || EnvStatic_InViewZones( h, s_EntZones[ e ] );
}

// The same for a camera in the map (point_camera.cpp) that looks from this point; in no zone at all: true
bool EnvStatic_ZoneSeenFrom( int e, const edict_t *ent, const Vector &vecView )
{
	if ( e <= 0 || e >= MAX_EDICTS || !s_bEntZones[ e ] || s_iEntZoneSerial[ e ] != ent->serialnumber )
		return true;

	static_zones_t in;
	in.Clear();
	bool any = false;
	for ( int z = 0; z < s_iZones; z++ )
	{
		if ( EnvStatic_PointInZone( z, vecView ) )
		{
			in.Add( z );
			any = true;
		}
	}
	return !any || in.Meets( s_EntZones[ e ] );
}

// SBO 2.0 baked vertex light (scripts/bake_prop_lighting.py, cl_dll/static_props_light.cpp): the map's
// maps/<map>.vlt is offered for download with the first prop, when the server has the file
static void EnvStatic_OfferBakedLight( void )
{
	if ( s_bLightChecked )
		return;
	s_bLightChecked = TRUE;

	char name[96];
	snprintf( name, sizeof( name ), "maps/%s.vlt", STRING( gpGlobals->mapname ) );
	int length = 0;
	byte *pFile = LOAD_FILE_FOR_ME( name, &length );
	if ( !pFile )
		return;
	FREE_FILE( pFile );
	PRECACHE_GENERIC( (char *)STRING( ALLOC_STRING( name ) ) );
}

static int Clamp( int v, int lo, int hi ) { return v < lo ? lo : ( v > hi ? hi : v ); }

// The model file: a studio model of version 10 that the engine would load. Offered for download with its texture
// file (models without textures keep them in <name>T.mdl) and its sequence groups (<name>01.mdl ...).
static BOOL EnvStatic_CheckModel( const char *szModel )
{
	int length = 0;
	byte *pFile = LOAD_FILE_FOR_ME( (char *)szModel, &length );
	if ( !pFile )
	{
		ALERT( at_console, "env_static: model \"%s\" not found\n", szModel );
		return FALSE;
	}

	BOOL ok = FALSE;
	int numtextures = 0, numseqgroups = 0;

	if ( length >= (int)sizeof( studiohdr_t ) )
	{
		studiohdr_t *pHdr = (studiohdr_t *)pFile;
		if ( !memcmp( &pHdr->id, "IDST", 4 ) && pHdr->version == 10 && pHdr->length > 0 && pHdr->length <= length )
		{
			ok = TRUE;
			numtextures = pHdr->numtextures;
			numseqgroups = pHdr->numseqgroups;
		}
	}
	FREE_FILE( pFile );

	if ( !ok )
	{
		ALERT( at_console, "env_static: \"%s\" is not a studio model the game can load\n", szModel );
		return FALSE;
	}

	PRECACHE_GENERIC( (char *)szModel );

	char base[128];
	size_t n = strlen( szModel );
	if ( n < 4 || n - 4 >= sizeof( base ) - 8 )
		return TRUE;
	memcpy( base, szModel, n - 4 );
	base[ n - 4 ] = '\0';

	char extra[ sizeof( base ) ];
	if ( numtextures == 0 )
	{
		snprintf( extra, sizeof( extra ), "%sT.mdl", base );
		PRECACHE_GENERIC( (char *)STRING( ALLOC_STRING( extra ) ) );
	}
	for ( int i = 1; i < numseqgroups && i < MAXSTUDIOGROUPS; i++ )
	{
		snprintf( extra, sizeof( extra ), "%s%02d.mdl", base, i );
		PRECACHE_GENERIC( (char *)STRING( ALLOC_STRING( extra ) ) );
	}
	return TRUE;
}

// TRUE if an earlier prop already checked this model and found it usable
static BOOL EnvStatic_ModelKnownGood( string_t iszModel )
{
	for ( int i = 0; i < s_iModels; i++ )
	{
		if ( !stricmp( STRING( s_Models[i].name ), STRING( iszModel ) ) )
			return s_Models[i].valid;
	}
	return FALSE;
}

// the model's index in s_Models, -1 if the model can't be used
static int EnvStatic_Model( string_t iszModel )
{
	for ( int i = 0; i < s_iModels; i++ )
	{
		if ( !stricmp( STRING( s_Models[i].name ), STRING( iszModel ) ) )
			return s_Models[i].valid ? i : -1;
	}

	if ( s_iModels >= STATICPROP_MAX_MODELS )
	{
		if ( !s_bModelsFullNoted )
		{
			// on every server (not only with developer)
			g_engfuncs.pfnServerPrint( UTIL_VarArgs( "Map %s: more than %d different env_static models: \"%.100s\" and the "
				"models after it are left out\n", STRING( gpGlobals->mapname ), STATICPROP_MAX_MODELS, STRING( iszModel ) ) );
			s_bModelsFullNoted = TRUE;
		}
		return -1;
	}

	static_model_t *m = &s_Models[ s_iModels ];
	m->name = iszModel;
	m->valid = EnvStatic_CheckModel( STRING( iszModel ) );
	s_iModels++;
	return m->valid ? s_iModels - 1 : -1;
}

// a prop as the PROP message carries it
static void EnvStatic_PropMessage( int iProp, static_prop_msg_t *m )
{
	const static_prop_t *p = &s_Props[ iProp ];

	m->id = iProp;
	m->model = p->model;
	m->visible = p->visible != FALSE;
	m->sky = p->sky != FALSE;
	for ( int i = 0; i < 3; i++ )
	{
		m->origin[i] = Clamp( (int)( p->origin[i] * 8.0f ), -0x800000, 0x7fffff );
		m->angles[i] = (int)( fmod( (double)p->angles[i], 360.0 ) * 256.0 / 360.0 ) & 255;	// as the engine's WRITE_ANGLE
		m->render[ 2 + i ] = Clamp( (int)p->rendercolor[i], 0, 255 );
	}
	m->render[0] = Clamp( p->rendermode, 0, 255 );
	m->render[1] = Clamp( p->renderfx, 0, 255 );
	m->render[5] = Clamp( p->renderamt, 0, 255 );
	m->body = Clamp( p->body, 0, 255 );
	m->skin = Clamp( p->skin, 0, 255 );
	m->sequence = Clamp( p->sequence, 0, 32767 );
	m->framerate = Clamp( (int)( p->framerate * 256.0f ), -32768, 32767 );
	m->scale = Clamp( (int)( p->scale * 256.0f ), 0, 32767 );
	m->light = p->light;
	if ( p->zoneList >= 0 )
		m->zones = s_ZoneLists[ p->zoneList ].zones;
	else
		m->zones.Clear();
	m->fade = p->fadeMaxDist;
}

// SBO 2.3: a zone box as the ZONE message carries it: whole units, not smaller than the brush
static void EnvStatic_ZoneMessage( int iZone, int box[6] )
{
	for ( int i = 0; i < 3; i++ )
	{
		box[i] = Clamp( (int)floor( s_Zones[ iZone ].mins[i] ), -32768, 32767 );
		box[ 3 + i ] = Clamp( (int)ceil( s_Zones[ iZone ].maxs[i] ), -32768, 32767 );
	}
}

// a prop was shown or hidden: one message to everybody
extern int CountPlayers( void );	// multiplay_gamerules.cpp

static void EnvStatic_SendVisible( int iProp )
{
	// nobody in the game yet (the map's own start): a client gets the props as they are at its HUD init
	// (EnvStatic_SendQueued), and stock HLDS prints "Unknown User Msg" for a broadcast before the first client has joined
	if ( !gmsgStaticProp || CountPlayers() == 0 )
		return;

	MESSAGE_BEGIN( MSG_ALL, gmsgStaticProp );
		WRITE_BYTE( STATICPROP_VISIBLE );
		WRITE_SHORT( iProp );
		WRITE_BYTE( s_Props[ iProp ].visible ? 1 : 0 );
	MESSAGE_END();
}

//=========================================================

class CEnvStatic : public CPointEntity
{
public:
	void Spawn( void );
	void KeyValue( KeyValueData *pkvd );
	void Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value );
	void UpdateOnRemove( void );

	int m_iProp;	// index in s_Props, -1 none
	string_t m_iszLightOrigin;	// SBO 2.0: "lightorigin"
	string_t m_iszZones;		// SBO 2.3: "zones"
	int m_iFadeMaxDist;			// SBO 2.3: "fademaxdist"
};

LINK_ENTITY_TO_CLASS( env_static, CEnvStatic );

void CEnvStatic::KeyValue( KeyValueData *pkvd )
{
	if ( FStrEq( pkvd->szKeyName, "type" ) )	// XDM's detail type: read, not used
		pkvd->fHandled = TRUE;
	else if ( FStrEq( pkvd->szKeyName, "lightorigin" ) )	// SBO 2.0 (Trinity renderer): lit from this marker
	{
		m_iszLightOrigin = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if ( FStrEq( pkvd->szKeyName, "zones" ) )	// SBO 2.3: drawn only in these func_prop_zone areas
	{
		m_iszZones = pkvd->szValue[0] ? ALLOC_STRING( pkvd->szValue ) : iStringNull;
		pkvd->fHandled = TRUE;
	}
	else if ( FStrEq( pkvd->szKeyName, "fademaxdist" ) )	// SBO 2.3 (Source prop_static): drawn up to this distance
	{
		// 0 or less (Source: 0 never fades), or not a number: drawn at any distance
		const double d = atof( pkvd->szValue );
		m_iFadeMaxDist = d > 0 ? ( d < 1000000.0 ? (int)ceil( d ) : 1000000 ) : 0;
		pkvd->fHandled = TRUE;
	}
	else
		CPointEntity::KeyValue( pkvd );
}

void CEnvStatic::Spawn( void )
{
	m_iProp = -1;

	// SBO 2.0: no model, the editor placeholder (models/editor/, the FGD default) or a file the server doesn't have is
	// never offered for download (once per model: a model an earlier prop checked is not loaded again)
	if ( !EnvStatic_ModelKnownGood( pev->model ) && UTIL_MapperModelUnusable( pev, STRING( pev->model ) ) )
	{
		REMOVE_ENTITY( ENT( pev ) );
		return;
	}

	const char *szModel = STRING( pev->model );
	size_t n = szModel ? strlen( szModel ) : 0;

	if ( n < 5 || stricmp( szModel + n - 4, ".mdl" ) )
	{
		ALERT( at_console, "env_static at (%.0f %.0f %.0f) without a studio model (\"%s\"): removed\n", pev->origin.x, pev->origin.y, pev->origin.z, szModel ? szModel : "" );
		pev->flags |= FL_KILLME;
		return;
	}

	int iModel = EnvStatic_Model( pev->model );

	if ( iModel >= 0 && s_iProps < STATICPROP_MAX_PROPS )
	{
		static_prop_t *p = &s_Props[ s_iProps ];
		p->model = iModel;
		p->origin = pev->origin;
		p->angles = pev->angles;
		p->rendermode = (int)pev->rendermode;
		p->renderfx = (int)pev->renderfx;
		p->renderamt = (int)pev->renderamt;
		p->rendercolor = pev->rendercolor;
		p->body = pev->body;
		p->skin = pev->skin;
		p->sequence = pev->sequence;
		p->scale = pev->scale;
		p->framerate = pev->framerate;
		p->visible = !( pev->spawnflags & SF_ENVSTATIC_START_INVISIBLE );
		p->sky = ( pev->spawnflags & SF_ENVSTATIC_SKY ) ? TRUE : FALSE;
		p->lightorigin = m_iszLightOrigin;
		p->light = -1;
		p->zones = m_iszZones;	// SBO 2.3
		p->zoneList = -1;
		p->fadeMaxDist = m_iFadeMaxDist;	// SBO 2.3
		m_iProp = s_iProps++;
		EnvStatic_OfferBakedLight();
	}
	else if ( iModel >= 0 && !s_bFullNoted )
	{
		// on every server (not only with developer)
		g_engfuncs.pfnServerPrint( UTIL_VarArgs( "Map %s: more than %d env_static props: the one at (%.0f %.0f %.0f), \"%.100s\", "
			"and the props after it are left out\n", STRING( gpGlobals->mapname ), STATICPROP_MAX_PROPS, pev->origin.x,
			pev->origin.y, pev->origin.z, szModel ) );
		s_bFullNoted = TRUE;
	}

	// nothing for the engine to send: no model, not solid, not drawn
	pev->model = iStringNull;
	pev->modelindex = 0;
	pev->solid = SOLID_NOT;
	pev->movetype = MOVETYPE_NONE;
	pev->effects |= EF_NODRAW;

	// a prop nobody can trigger needs no edict: the table has it
	if ( FStringNull( pev->targetname ) || m_iProp < 0 )
		pev->flags |= FL_KILLME;
}

// SBO 2.3: ServerActivate (client.cpp): every entity has spawned, so the map's zones are known. Not CEnvStatic::Activate:
// a prop without a name has no edict any more
void EnvStatic_ServerActivate( void )
{
	EnvStatic_FindShared();
}

// XDM: On shows, Off hides, Toggle toggles; for everybody
void CEnvStatic::Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value )
{
	if ( m_iProp < 0 || m_iProp >= s_iProps )
		return;

	static_prop_t *p = &s_Props[ m_iProp ];
	if ( !ShouldToggle( useType, p->visible ) )
		return;

	p->visible = !p->visible;
	EnvStatic_SendVisible( m_iProp );
}

// SBO 2.1: killtarget (or any removal of the named prop's edict) hides the prop for good: the table keeps it hidden
// for late joiners, and nothing can show it again
void CEnvStatic::UpdateOnRemove( void )
{
	if ( m_iProp >= 0 && m_iProp < s_iProps && s_Props[ m_iProp ].visible )
	{
		s_Props[ m_iProp ].visible = FALSE;
		EnvStatic_SendVisible( m_iProp );
	}
	m_iProp = -1;

	CPointEntity::UpdateOnRemove();
}

//=========================================================
// Sending to a client
//=========================================================

// what a client has got since the CLEAR, a bit for each
struct static_sent_t
{
	unsigned int	props[ STATICPROP_MAX_PROPS / 32 ], models[ STATICPROP_MAX_MODELS / 32 ];
	unsigned int	lights[ STATICPROP_MAX_PROPS / 32 ];
};
static static_sent_t s_Sent[ MAX_CLIENTS + 1 ];

static bool HasBit( const unsigned int *bits, int i ) { return ( bits[ i >> 5 ] & ( 1u << ( i & 31 ) ) ) != 0; }
static void SetBit( unsigned int *bits, int i ) { bits[ i >> 5 ] |= 1u << ( i & 31 ); }

// the props of a PROP message, sent when no more fit
struct static_message_t
{
	unsigned char	data[ STATICPROP_MAX_MESSAGE - 1 ];
	int				size;
	static_zones_t	zones;	// SBO 2.3: of its last prop

	void Clear( void )
	{
		size = 0;
		zones.Clear();
	}
	void Flush( edict_t *pClient )
	{
		if ( !size )
			return;
		MESSAGE_BEGIN( MSG_ONE, gmsgStaticProp, NULL, pClient );
			WRITE_BYTE( STATICPROP_PROP );
			for ( int i = 0; i < size; i++ )
				WRITE_BYTE( data[i] );
		MESSAGE_END();
		Clear();
	}
};

// the client's HUD was (re)initialised (client_sendqueue.cpp): the cursor is 0 for the props (-1: the CLEAR first;
// -2 - z: zone box z next, SBO 2.3)
static int EnvStatic_SendQueued( CBasePlayer *pPlayer, int &iCursor, int &iBudget )
{
	const int h = pPlayer->entindex();
	if ( !gmsgStaticProp || !s_iProps || h < 1 || h > MAX_CLIENTS )
		return TRUE;

	edict_t *pClient = pPlayer->edict();
	static_sent_t *sent = &s_Sent[ h ];

	// everybody else keeps the queue's interval: with a slow line, twice the props fill the reliable buffer of an engine
	// (3990 bytes) and the player is dropped
	if ( h == 1 && !IS_DEDICATED_SERVER() )
		pPlayer->m_SendQueue[ SENDQUEUE_STATIC ].nextSend = gpGlobals->time + ENVSTATIC_HOST_INTERVAL;

	if ( iCursor == -1 )
	{
		EnvStatic_FindShared();
		memset( sent, 0, sizeof( *sent ) );
		MESSAGE_BEGIN( MSG_ONE, gmsgStaticProp, NULL, pClient );
			WRITE_BYTE( STATICPROP_CLEAR );
		MESSAGE_END();
		iCursor = s_iZones ? -2 : 0;
		iBudget -= STATICPROP_HEADER_BYTES + 1;
	}

	// SBO 2.3: the zone boxes (at most STATICPROP_MAX_ZONES), before the props that use them, paced
	while ( iCursor <= -2 )
	{
		const int first = -2 - iCursor;
		const int count = min( s_iZones - first, STATICPROP_MESSAGE_ZONES );
		if ( STATICPROP_ZONE_BYTES( count ) > iBudget && iBudget < ENVSTATIC_QUEUE_BYTES )
			return FALSE;
		MESSAGE_BEGIN( MSG_ONE, gmsgStaticProp, NULL, pClient );
			WRITE_BYTE( STATICPROP_ZONE );
			WRITE_BYTE( first );
			for ( int z = first; z < first + count; z++ )
			{
				int box[6];
				EnvStatic_ZoneMessage( z, box );
				for ( int k = 0; k < 6; k++ )
					WRITE_SHORT( box[k] );
			}
		MESSAGE_END();
		iBudget -= STATICPROP_ZONE_BYTES( count );
		iCursor = first + count < s_iZones ? iCursor - count : 0;
	}

	// SBO 2.3: first the props that are drawn where the player is now, then the others
	static_message_t msg;
	msg.Clear();
	for ( int pass = 0; pass < 2; pass++ )
	{
		for ( int i = 0; i < s_iProps; i++ )
		{
			if ( HasBit( sent->props, i ) )
				continue;
			const int list = s_Props[i].zoneList;
			if ( pass == 0 && list >= 0 && !EnvStatic_InViewZones( h, s_ZoneLists[ list ].zones ) )
				continue;

			static_prop_msg_t m;
			unsigned char data[ STATICPROP_PROP_MAX_BYTES ];
			EnvStatic_PropMessage( i, &m );
			int size = StaticProp_Pack( m, msg.zones, data );
			const bool begin = !msg.size || msg.size + size > (int)sizeof( msg.data );
			if ( begin )
			{
				static_zones_t none;
				none.Clear();
				size = StaticProp_Pack( m, none, data );
			}

			// what it shares with other props goes before the first of them
			const char *pszModel = STRING( s_Models[ m.model ].name );
			const bool model = !HasBit( sent->models, m.model );
			const bool light = m.light >= 0 && !HasBit( sent->lights, m.light );

			const int bytes = size + ( begin ? STATICPROP_HEADER_BYTES + 1 : 0 ) + ( model ? STATICPROP_MODEL_BYTES( pszModel ) : 0 )
				+ ( light ? STATICPROP_LIGHTORIGIN_BYTES : 0 );
			if ( bytes > iBudget && iBudget < ENVSTATIC_QUEUE_BYTES )
			{
				msg.Flush( pClient );
				return FALSE;
			}
			iBudget -= bytes;

			if ( model )
			{
				SetBit( sent->models, m.model );
				MESSAGE_BEGIN( MSG_ONE, gmsgStaticProp, NULL, pClient );
					WRITE_BYTE( STATICPROP_MODEL );
					WRITE_BYTE( m.model );
					WRITE_STRING( pszModel );
				MESSAGE_END();
			}
			if ( light )	// SBO 2.0
			{
				SetBit( sent->lights, m.light );
				MESSAGE_BEGIN( MSG_ONE, gmsgStaticProp, NULL, pClient );
					WRITE_BYTE( STATICPROP_LIGHTORIGIN );
					WRITE_SHORT( m.light );
					for ( int k = 0; k < 3; k++ )
					{
						unsigned char b[3];
						StaticProp_Put( b, 0, Clamp( (int)( s_Lights[ m.light ].origin[k] * 8.0f ), -0x800000, 0x7fffff ), 3 );
						for ( int n = 0; n < 3; n++ )
							WRITE_BYTE( b[n] );
					}
				MESSAGE_END();
			}

			if ( begin )
				msg.Flush( pClient );
			memcpy( msg.data + msg.size, data, size );
			msg.size += size;
			msg.zones = m.zones;
			SetBit( sent->props, i );
		}
	}
	msg.Flush( pClient );
	return TRUE;
}

static SendQueue_Sender s_StaticSender( SENDQUEUE_STATIC, EnvStatic_SendQueued, -1, ENVSTATIC_QUEUE_DELAY,
	ENVSTATIC_SEND_INTERVAL, ENVSTATIC_QUEUE_BYTES );

#ifdef SBO_TEST_COMMANDS
// test_staticlist (sbo_test.cpp): the zone boxes and the props as every client should have them
void EnvStatic_TestList( void ( *pfnPrint )( const char *fmt, ... ) )
{
	EnvStatic_FindShared();
	for ( int z = 0; z < s_iZones; z++ )
	{
		int box[6];
		EnvStatic_ZoneMessage( z, box );
		pfnPrint( "staticzone %d %d %d %d %d %d %d\n", z, box[0], box[1], box[2], box[3], box[4], box[5] );
	}
	for ( int i = 0; i < s_iProps; i++ )
	{
		static_prop_msg_t m;
		int light[3];
		char line[ 640 ];
		EnvStatic_PropMessage( i, &m );
		for ( int k = 0; k < 3; k++ )
			light[k] = m.light >= 0 ? (int)( s_Lights[ m.light ].origin[k] * 8.0f ) : 0;
		StaticProp_Describe( m, STRING( s_Models[ m.model ].name ), m.light >= 0 ? light : NULL, line, sizeof( line ) );
		pfnPrint( "%s\n", line );
	}
	pfnPrint( "test_staticlist: %d zone boxes, %d props\n", s_iZones, s_iProps );
}
#endif

//=========================================================
// SBO 2.3: func_prop_zone -- a brush entity that names an area for the "zones" of env_static, env_model and env_sky. Its
// box is kept and the edict removed: not solid, never drawn, nothing to trigger. The box is the bounds of all brushes of
// the entity; several entities with the same name make one area of several boxes.
//=========================================================
class CFuncPropZone : public CBaseEntity
{
public:
	void Spawn( void );
};

LINK_ENTITY_TO_CLASS( func_prop_zone, CFuncPropZone );

void CFuncPropZone::Spawn( void )
{
	pev->solid = SOLID_NOT;
	pev->movetype = MOVETYPE_NONE;
	SET_MODEL( ENT( pev ), STRING( pev->model ) );	// the brush model's bounds
	pev->effects |= EF_NODRAW;

	if ( FStringNull( pev->targetname ) )
		ALERT( at_console, "func_prop_zone at (%.0f %.0f %.0f) without a name: not used\n", pev->absmin.x, pev->absmin.y, pev->absmin.z );
	else if ( s_iZones >= STATICPROP_MAX_ZONES )
	{
		for ( int i = 0; i < s_iZones; i++ )
		{
			if ( !stricmp( STRING( s_Zones[i].name ), STRING( pev->targetname ) ) )
				s_Zones[i].partial = TRUE;
		}
		if ( !s_bZonesFull )
		{
			// on every server (not only with developer)
			const Vector center = ( pev->absmin + pev->absmax ) * 0.5f;
			g_engfuncs.pfnServerPrint( UTIL_VarArgs( "Map %s: more than %d func_prop_zone boxes: \"%.64s\" at (%.0f %.0f %.0f) and "
				"the boxes after it are left out: props with these zones are shown everywhere, an env_sky is not seen in "
				"them\n", STRING( gpGlobals->mapname ), STATICPROP_MAX_ZONES, STRING( pev->targetname ), center.x, center.y,
				center.z ) );
			s_bZonesFull = TRUE;
		}
	}
	else
	{
		static_zone_t *z = &s_Zones[ s_iZones++ ];
		z->name = pev->targetname;
		z->mins = pev->origin + pev->mins;
		z->maxs = pev->origin + pev->maxs;
		z->partial = FALSE;
	}

	pev->flags |= FL_KILLME;
}
