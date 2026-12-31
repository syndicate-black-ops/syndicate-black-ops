//=========================================================
// point_camera: a camera in the map. A vgui_screen whose key "camera" has its name shows what it sees, live; the picture is
// made by each client (cl_dll/camera_feed.cpp).
//
// The server tells the clients where the cameras are (WSCREEN_OP_CAMERA). One on a parent they move themselves; any other
// movement is sent while somebody watches the camera.
//
// It sends each player, besides what is in his own PVS, the entities that a camera sees whose screen he can see himself.
// Those entities are marked (kRenderFxCameraEntityBit): his own view leaves them out. They must never cost him an entity
// of his own, nor fill his update: the engine sends nothing at all of one that is larger than MAX_DATAGRAM. So they get
// what his own leave of CAMERA_PACKET_BYTES. One that he has not had for long is taken as large as from its baseline,
// the others as large as from a like one in the same update: that is how the engine sends them when he has lost all.
// In number they get what his own leave of CAMERA_PACKET_ENTITIES less CAMERA_PACKET_RESERVE, and new ones only
// CAMERA_NEW_BYTES in 0.1 seconds. A player comes with everything that is attached to him (outfits), or not at all, and
// players before the rest.
//=========================================================

#include	<vector>

#include	"extdll.h"
#include	"util.h"
#include	"cbase.h"
#include	"player.h"
#include	"saverestore.h"
#include	"movewith.h"
#include	"movewith_shared.h"
#include	"entity_state.h"
#include	"semiclip.h"
#include	"entity_leafs.h"
#include	"vgui_screen_shared.h"
#include	"point_camera.h"

extern int gmsgWScreen;
extern int CountPlayers( void );
bool EnvStatic_ZoneSeenFrom( int e, const edict_t *ent, const Vector &vecView );	// env_static.cpp

#define SF_POINT_CAMERA_START_OFF	1

#define CAMERA_MAX_SCREENS		32
#define CAMERA_NEW_BYTES		384		// in 0.1 seconds, for those that were not in his last update: each is sent whole until his
										// client has answered. About 40 pieces of the map, or 10 monsters
#define CAMERA_PACKET_ENTITIES	256		// of an update, on every engine
#define CAMERA_PACKET_RESERVE	24		// for more of his own than in his last update
#define CAMERA_PACKET_BYTES		3200	// of the engine's 4000 (MAX_DATAGRAM), for all entities of an update; the rest is for
										// his own state, weapons, events and effects
#define CAMERA_UNLISTED_BYTES	32		// an entity that was made since the last count
#define CAMERA_KNOWN_BYTES		8		// at least, for one that he has had for CAMERA_KNOWN_TIME
#define CAMERA_KNOWN_TIME		1.0f	// seconds: his client has answered by then, or it gets an update without a base
#define CAMERA_CONE_MARGIN		10.0f	// degrees: a turning camera, and the way to the client
#define CAMERA_SIGHT_TIME		0.05f	// seconds that a camera's list of entities is used, for all players
#define CAMERA_MIN_FOV			5.0f
#define CAMERA_MAX_FOV			140.0f	// all pictures of a frame share one field of view: above 150 the engine cuts it
#define CAMERA_FRAMERATE		15.0f	// pictures a second
#define CAMERA_MIN_FRAMERATE	1.0f
#define CAMERA_MAX_FRAMERATE	60.0f
#define CAMERA_MSG_OVERHEAD		3		// the user message's id and length
#define CAMERA_MOVE_TIME		0.08f	// seconds from one message about a moved camera to the next
#define CAMERA_MOVE_WATCHED		0.5f	// seconds since a player last watched it

class CPointCamera : public CPointEntity
{
public:
	void	Spawn( void );
	void	KeyValue( KeyValueData *pkvd );
	void	Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value );
	void	UpdateOnRemove( void );
	void	RuntimeKeyValueChanged( const char *keyName );
	CKeyValue	GetKeyValue( const char *keyName );

	virtual int		Save( CSave &save );
	virtual int		Restore( CRestore &restore );
	static	TYPEDESCRIPTION m_SaveData[];

	void	CheckFramerate( void );

	// pev->framerate: "framerate", pictures a second
	float	m_flFov;		// "FOV": degrees across a 4:3 picture
	BOOL	m_bOn;
};

LINK_ENTITY_TO_CLASS( point_camera, CPointCamera );

TYPEDESCRIPTION	CPointCamera::m_SaveData[] =
{
	DEFINE_FIELD( CPointCamera, m_flFov, FIELD_FLOAT ),
	DEFINE_FIELD( CPointCamera, m_bOn, FIELD_BOOLEAN ),
};

IMPLEMENT_SAVERESTORE( CPointCamera, CPointEntity );

// what an active camera sees from where it is
struct camera_sight_t
{
	bool				made;
	Vector				origin;
	std::vector<byte>	pvs;
	int					parent;		// entity index: what it is on (movewith), the client places it there; 0: nothing
	float				listed;		// when "sees" was made
	std::vector<byte>	sees;		// by entity index
};

// what the clients know of a camera that can change without a call of its functions (a plugin sets pev->framerate)
struct camera_place_t
{
	Vector	origin, angles;
	int		parent;						// as entity_state_t::iuser4, 0: none
	Vector	localOrigin, localAngles;
	int		framerate;
};

struct camera_told_t
{
	bool			any;		// a player has it
	bool			differs;	// not all players have the same
	camera_place_t	place;
	float			watched;	// when a player last watched it
};

struct camera_screen_t
{
	EHANDLE				screen;
	Vector				mins, maxs;		// that leafs are of
	std::vector<byte>	leafs;
};

// what an entity takes in an update at most
struct camera_bytes_t
{
	short	whole;		// from its baseline
	short	marked;		// the same with a bit in its renderfx that its baseline doesn't have
	short	known;		// from a like entity
};

struct camera_viewer_t
{
	int					cameras[ WSCREEN_MAX_CAMERAS ];	// that he watches (index)
	int					count;
	int					own, extra;			// entities in this update: his own, the cameras'
	float				fresh, updated;		// how many bytes of new ones may still come, and when his last update was made
	bool				waits;				// a new one had to wait in this update: no others before it
	int					ownBytes;			// what his own take
	int					room, roomBytes;	// for the cameras' ones in this update
	int					visible, visibleBytes;	// entities in his own PVS, when his eye was at countedAt
	float				counted;
	Vector				countedAt;
	int					update;				// counts his updates
	// by entity index
	std::vector<int>	last;				// the update that had it for a camera
	std::vector<int>	had;				// the update that had it at all
	std::vector<float>	since;				// when that began
};

static EHANDLE s_hCameras[ WSCREEN_MAX_CAMERAS ];	// NULL: removed since; its number is not given to another one
static int s_iCameras = 0;
static camera_sight_t s_Sights[ WSCREEN_MAX_CAMERAS ];
static camera_told_t s_Told[ WSCREEN_MAX_CAMERAS ];
static float s_flMoveCheck = 0;
static camera_screen_t s_Screens[ CAMERA_MAX_SCREENS ];
int g_iCameraScreens = 0;
static camera_viewer_t s_Viewers[ 33 ];
static std::vector<int> s_Sendable;		// the entities that an update can have, all of the map
static float s_flSendable = -1;			// when the list was made
// by entity index
static std::vector<entity_state_t> s_Baselines;	// what every client has of it
static std::vector<entity_state_t> s_States;	// of those in s_Sendable
static std::vector<camera_bytes_t> s_Bytes;
static std::vector<byte> s_Wearer;				// the player it is attached to, 0: none
static struct { int count, whole, known; } s_Groups[ 33 ];	// by player: what he takes with all that is attached to him

static void PointCamera_ResetViewer( int i )
{
	s_Viewers[i].count = 0;
	s_Viewers[i].counted = -1;
	s_Viewers[i].last.clear();
	s_Viewers[i].had.clear();
	s_Viewers[i].since.clear();
}

void PointCamera_ClientPutInServer( edict_t *pClient )
{
	const int iClient = ENTINDEX( pClient );
	if ( iClient >= 1 && iClient < (int)ARRAYSIZE( s_Viewers ) )
		PointCamera_ResetViewer( iClient );
}

void PointCamera_ServerDeactivate( void )
{
	for ( int i = 0; i < WSCREEN_MAX_CAMERAS; i++ )
	{
		s_hCameras[i] = NULL;
		s_Sights[i].made = false;
		s_Sights[i].sees.clear();
		s_Told[i] = camera_told_t();
	}
	s_flMoveCheck = 0;
	s_iCameras = 0;
	for ( int i = 0; i < g_iCameraScreens; i++ )
		s_Screens[i].screen = NULL;
	g_iCameraScreens = 0;
	for ( int i = 0; i < (int)ARRAYSIZE( s_Viewers ); i++ )
		PointCamera_ResetViewer( i );
	s_Sendable.clear();
	s_flSendable = -1;
	s_Baselines.clear();
	s_States.clear();
	s_Bytes.clear();
	s_Wearer.clear();
}

static CPointCamera *PointCamera_ByIndex( int i )
{
	return (CPointCamera *)(CBaseEntity *)s_hCameras[i];
}

// its index, given to it the first time a screen shows it; -1: the map has more than the clients can have
static int PointCamera_Index( CPointCamera *pCamera )
{
	for ( int i = 0; i < s_iCameras; i++ )
	{
		if ( PointCamera_ByIndex( i ) == pCamera )
			return i;
	}
	if ( s_iCameras >= WSCREEN_MAX_CAMERAS )
		return -1;
	s_hCameras[ s_iCameras ] = pCamera;
	return s_iCameras++;
}

int PointCamera_Find( const char *name )
{
	if ( !name || !name[0] )
		return 0;

	CBaseEntity *pEntity = NULL;
	while ( ( pEntity = UTIL_FindEntityByTargetname( pEntity, name ) ) != NULL )
	{
		if ( !FClassnameIs( pEntity->pev, "point_camera" ) )
			continue;
		const int i = PointCamera_Index( (CPointCamera *)pEntity );
		if ( i < 0 )
			ALERT( at_console, "point_camera \"%s\": the map's screens already show %d other cameras, so screens set to this "
				"one stay black\n", name, WSCREEN_MAX_CAMERAS );
		return i + 1;
	}
	return 0;
}

static void WriteAngle16( float a )
{
	WRITE_SHORT( (int)( a * ( 65536.0f / 360.0f ) ) & 0xFFFF );
}

void WScreen_WriteExact( const Vector &v )
{
	for ( int i = 0; i < 3; i++ )
	{
		float f = v[i];
		int bits;
		memcpy( &bits, &f, sizeof( bits ) );
		WRITE_LONG( bits );
	}
}

int PointCamera_MessageSize( int camera )
{
	return camera ? CAMERA_MSG_OVERHEAD + 1 + 1 + 1 + 6 + 6 + 1 + 2 + 12 + 6 + 1 + 12 : 0;
}

// also of what is no number
static float PointCamera_Framerate( float framerate )
{
	if ( !( framerate > 0 || framerate < 0 ) )
		return CAMERA_FRAMERATE;
	return framerate < CAMERA_MIN_FRAMERATE ? CAMERA_MIN_FRAMERATE : ( framerate > CAMERA_MAX_FRAMERATE ? CAMERA_MAX_FRAMERATE : framerate );
}

static void PointCamera_Place( CPointCamera *pCamera, camera_place_t &p )
{
	p.origin = pCamera->pev->origin;
	p.angles = pCamera->pev->angles;
	p.framerate = (int)( PointCamera_Framerate( pCamera->pev->framerate ) + 0.5f );
	p.parent = 0;
	p.localOrigin = p.localAngles = g_vecZero;
	if ( !MoveWith_ClientFollows( pCamera ) || !MoveWith_ClientLink( pCamera, &p.parent, &p.localOrigin, &p.localAngles ) )
		p.parent = 0;
}

static bool PointCamera_Turned( const Vector &a, const Vector &b )
{
	for ( int i = 0; i < 3; i++ )
	{
		if ( fabs( UTIL_AngleDiff( a[i], b[i] ) ) > 0.1f )
			return true;
	}
	return false;
}

static bool PointCamera_Moved( const camera_place_t &a, const camera_place_t &b )
{
	if ( a.parent != b.parent || a.framerate != b.framerate )
		return true;
	if ( a.parent )		// the clients work out the rest
		return ( a.localOrigin - b.localOrigin ).Length() > 0.2f || PointCamera_Turned( a.localAngles, b.localAngles );
	return ( a.origin - b.origin ).Length() > 0.2f || PointCamera_Turned( a.angles, b.angles );
}

void PointCamera_StartFrame( void )
{
	const float now = gpGlobals->time;
	if ( now < s_flMoveCheck && s_flMoveCheck - now < 1.0f )
		return;
	s_flMoveCheck = now + CAMERA_MOVE_TIME;
	for ( int i = 0; i < s_iCameras; i++ )
	{
		const camera_told_t &t = s_Told[i];
		CPointCamera *pCamera = PointCamera_ByIndex( i );
		if ( !pCamera || !t.any || now - t.watched > CAMERA_MOVE_WATCHED )
			continue;
		camera_place_t place;
		PointCamera_Place( pCamera, place );
		if ( t.differs || PointCamera_Moved( place, t.place ) )
			PointCamera_Send( i + 1, NULL );
	}
}

void PointCamera_Send( int camera, CBasePlayer *pPlayer )
{
	CPointCamera *pCamera = ( camera >= 1 && camera <= WSCREEN_MAX_CAMERAS ) ? PointCamera_ByIndex( camera - 1 ) : NULL;
	if ( !pCamera )
		return;
	if ( !pPlayer && CountPlayers() == 0 )
		return;	// the players who come get it with their screens

	camera_place_t place;
	PointCamera_Place( pCamera, place );
	camera_told_t &t = s_Told[ camera - 1 ];
	t.differs = pPlayer && t.any && ( t.differs || PointCamera_Moved( place, t.place ) );
	t.any = true;
	t.place = place;

	const bool bFar = WScreen_IsFar( place.origin ) != 0;
	if ( pPlayer )
		MESSAGE_BEGIN( MSG_ONE, gmsgWScreen, NULL, pPlayer->pev );
	else
		MESSAGE_BEGIN( MSG_ALL, gmsgWScreen );
		WRITE_BYTE( WSCREEN_OP_CAMERA );
		WRITE_BYTE( camera );
		WRITE_BYTE( ( pCamera->m_bOn ? WSCREEN_CAMERA_ON : 0 ) | ( place.parent ? WSCREEN_CAMERA_PARENT : 0 ) |
			( bFar ? WSCREEN_CAMERA_FAR : 0 ) );
		WRITE_COORD( place.origin.x );
		WRITE_COORD( place.origin.y );
		WRITE_COORD( place.origin.z );
		WriteAngle16( place.angles.x );
		WriteAngle16( place.angles.y );
		WriteAngle16( place.angles.z );
		WRITE_BYTE( (int)pCamera->m_flFov );
		if ( place.parent )
		{
			WRITE_SHORT( place.parent );
			WScreen_WriteExact( place.localOrigin );
			WriteAngle16( place.localAngles.x );
			WriteAngle16( place.localAngles.y );
			WriteAngle16( place.localAngles.z );
		}
		WRITE_BYTE( place.framerate );
		if ( bFar )
			WScreen_WriteExact( place.origin );
	MESSAGE_END();
}

static void PointCamera_Changed( CPointCamera *pCamera )
{
	for ( int i = 0; i < s_iCameras; i++ )
	{
		if ( PointCamera_ByIndex( i ) == pCamera )
			PointCamera_Send( i + 1, NULL );
	}
}

// also of what is no number
static float PointCamera_Fov( float fov )
{
	if ( !( fov > 0 ) )
		return 90;
	return fov < CAMERA_MIN_FOV ? CAMERA_MIN_FOV : ( fov > CAMERA_MAX_FOV ? CAMERA_MAX_FOV : fov );
}

void CPointCamera::CheckFramerate( void )
{
	const float framerate = PointCamera_Framerate( pev->framerate );
	if ( pev->framerate != 0 && pev->framerate != framerate )
		ALERT( at_console, "point_camera \"%s\": Framerate %g is not between %g and %g, so it is %g\n", STRING( pev->targetname ),
			pev->framerate, CAMERA_MIN_FRAMERATE, CAMERA_MAX_FRAMERATE, framerate );
	pev->framerate = framerate;
}

void CPointCamera::Spawn( void )
{
	m_flFov = PointCamera_Fov( m_flFov );
	CheckFramerate();
	m_bOn = !( pev->spawnflags & SF_POINT_CAMERA_START_OFF );
	CPointEntity::Spawn();
}

void CPointCamera::KeyValue( KeyValueData *pkvd )
{
	if ( FStrEq( pkvd->szKeyName, "FOV" ) || FStrEq( pkvd->szKeyName, "fov" ) )
	{
		m_flFov = PointCamera_Fov( atof( pkvd->szValue ) );	// a plugin may set it later
		pkvd->fHandled = TRUE;
	}
	else
		CPointEntity::KeyValue( pkvd );
}

CKeyValue CPointCamera::GetKeyValue( const char *keyName )
{
	if ( stricmp( keyName, "fov" ) )
		return CPointEntity::GetKeyValue( keyName );
	CKeyValue keyvalue = g_emptyKeyValue;
	keyvalue.keyType = KEY_TYPE_FLOAT;
	keyvalue.keyName = "FOV";
	keyvalue.fVal = m_flFov;
	return keyvalue;
}

void CPointCamera::RuntimeKeyValueChanged( const char *keyName )
{
	if ( !stricmp( keyName, "fov" ) )
		m_flFov = PointCamera_Fov( m_flFov );
	else if ( !stricmp( keyName, "framerate" ) )
		CheckFramerate();
	else if ( stricmp( keyName, "origin" ) && stricmp( keyName, "angles" ) && stricmp( keyName, "movewith" ) )
		return;		// "movewith": also from trigger_changeparent (movewith.cpp)
	PointCamera_Changed( this );
}

void CPointCamera::Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value )
{
	if ( !ShouldToggle( useType, m_bOn ) )
		return;
	m_bOn = !m_bOn;
	PointCamera_Changed( this );
}

void CPointCamera::UpdateOnRemove( void )
{
	Use( NULL, NULL, USE_OFF, 0 );	// black on the screens that show it
	CPointEntity::UpdateOnRemove();
}

void PointCamera_AddScreen( CBaseEntity *pScreen )
{
	for ( int i = 0; i < g_iCameraScreens; i++ )
	{
		if ( (CBaseEntity *)s_Screens[i].screen == pScreen )
			return;
	}
	int n = 0;
	while ( n < g_iCameraScreens && (CBaseEntity *)s_Screens[n].screen )	// the place of one that was removed
		n++;
	if ( n >= CAMERA_MAX_SCREENS )
		return;		// more than a client can have (WORLDSCREEN_MAX)
	if ( n == g_iCameraScreens )
		g_iCameraScreens++;
	camera_screen_t &s = s_Screens[n];
	s.screen = pScreen;
	s.leafs.clear();
}

static bool PointCamera_InSet( const std::vector<byte> &leafs, const byte *pSet )
{
	for ( size_t i = 0; i < leafs.size(); i++ )
	{
		if ( leafs[i] & pSet[i] )
			return true;
	}
	return false;
}

// The set of leaves a camera sees, made again when it has moved. ENGINE_SET_PVS answers in one buffer for all callers.
static bool PointCamera_MakeSight( int i )
{
	CPointCamera *pCamera = PointCamera_ByIndex( i );
	camera_sight_t &s = s_Sights[i];
	s.parent = s_Told[i].place.parent & ( ( 1 << MOVEWITH_STATE_ATTACHMENT_SHIFT ) - 1 );

	const Vector origin = pCamera->pev->origin;
	if ( s.made && s.origin == origin )
		return true;
	const int bytes = EntityLeafs_SetBytes();
	if ( !bytes )
		return false;
	const byte *pSet = ENGINE_SET_PVS( (float *)&origin );
	if ( !pSet )
		return false;
	s.pvs.assign( pSet, pSet + bytes );
	s.origin = origin;
	s.made = true;
	return true;
}

void PointCamera_Baseline( int e, const struct entity_state_s *pBaseline )
{
	if ( s_Baselines.empty() )
		s_Baselines.assign( gpGlobals->maxEntities, entity_state_t() );
	if ( e >= 0 && e < (int)s_Baselines.size() )
		s_Baselines[e] = *pBaseline;
}

// The fields of an update in the order of delta.lst, with their bits. The engine sends those that differ, and a mask that
// has a byte for every eight fields up to the last one of them.
struct camera_field_t
{
	short	offset;
	byte	size, bits, kind;
};
#define FIELD_ORIGIN	1	// not sent for what follows another entity (Entity_Encode)
#define FIELD_FADES		2	// semiclip: differs from player to player
#define FIELD_FX		4
#define STATE( name, bits )				{ offsetof( entity_state_t, name ), sizeof( ( (entity_state_t *)0 )->name ), bits, 0 }
#define STATE_KIND( name, bits, kind )	{ offsetof( entity_state_t, name ), sizeof( ( (entity_state_t *)0 )->name ), bits, kind }
#define STATE_AT( name, i, bits )		{ offsetof( entity_state_t, name ) + ( i ) * 4, 4, bits, 0 }
#define STATE_ORIGIN( i, bits )			{ offsetof( entity_state_t, origin ) + ( i ) * 4, 4, bits, FIELD_ORIGIN }
#define STATE_BYTE( name, i, bits )		{ offsetof( entity_state_t, name ) + ( i ), 1, bits, 0 }
#define STATE_3( name, bits )			STATE_AT( name, 0, bits ), STATE_AT( name, 1, bits ), STATE_AT( name, 2, bits )
#define STATE_BYTES_3( name, bits )		STATE_BYTE( name, 0, bits ), STATE_BYTE( name, 1, bits ), STATE_BYTE( name, 2, bits )

static const camera_field_t s_PlayerFields[] =		// entity_state_player_t
{
	STATE( animtime, 8 ), STATE( frame, 8 ), STATE_ORIGIN( 0, 24 ), STATE_AT( angles, 0, 16 ), STATE_AT( angles, 1, 16 ),
	STATE_ORIGIN( 1, 24 ), STATE_ORIGIN( 2, 24 ), STATE( gaitsequence, 8 ), STATE( sequence, 8 ), STATE( modelindex, 10 ),
	STATE( movetype, 4 ), STATE_KIND( solid, 3, FIELD_FADES ), STATE_3( mins, 16 ), STATE_3( maxs, 16 ),
	STATE( weaponmodel, 10 ), STATE( team, 4 ), STATE( playerclass, 4 ), STATE( owner, 5 ), STATE( effects, 16 ),
	STATE_AT( angles, 2, 16 ), STATE( colormap, 16 ), STATE( framerate, 8 ), STATE( skin, 9 ), STATE_BYTES_3( controller, 8 ),
	STATE_BYTE( controller, 3, 8 ), STATE_BYTE( blending, 0, 8 ), STATE_BYTE( blending, 1, 8 ), STATE( body, 9 ),
	STATE_KIND( rendermode, 8, FIELD_FADES ), STATE_KIND( renderamt, 8, FIELD_FADES ), STATE_KIND( renderfx, 8, FIELD_FX ),
	STATE( scale, 16 ), STATE_BYTES_3( rendercolor, 8 ), STATE( friction, 16 ), STATE( usehull, 1 ), STATE( gravity, 16 ),
	STATE( aiment, 11 ), STATE_3( basevelocity, 16 ), STATE( spectator, 1 ),
};

static const camera_field_t s_EntityFields[] =		// entity_state_t
{
	STATE( animtime, 8 ), STATE( frame, 10 ), STATE_ORIGIN( 0, 19 ), STATE_AT( angles, 0, 16 ), STATE_AT( angles, 1, 16 ),
	STATE_ORIGIN( 1, 19 ), STATE_ORIGIN( 2, 19 ), STATE( iuser4, 14 ), STATE( sequence, 8 ), STATE( modelindex, 10 ),
	STATE( movetype, 4 ), STATE( solid, 3 ), STATE_3( mins, 16 ), STATE_3( maxs, 16 ), STATE_3( basevelocity, 16 ),
	STATE_3( startpos, 16 ), STATE( fuser1, 22 ), STATE( fuser2, 22 ), STATE( iuser1, 4 ), STATE_3( endpos, 16 ),
	STATE( weaponmodel, 10 ), STATE( owner, 5 ), STATE( effects, 8 ), STATE( eflags, 2 ), STATE_AT( angles, 2, 16 ),
	STATE( colormap, 16 ), STATE( framerate, 8 ), STATE( skin, 12 ), STATE_BYTES_3( controller, 8 ),
	STATE_BYTE( controller, 3, 8 ), STATE_BYTE( blending, 0, 8 ), STATE_BYTE( blending, 1, 8 ), STATE( body, 32 ),
	STATE_KIND( rendermode, 8, FIELD_FADES ), STATE_KIND( renderamt, 8, FIELD_FADES ), STATE_KIND( renderfx, 8, FIELD_FX ),
	STATE( scale, 16 ), STATE_BYTES_3( rendercolor, 8 ), STATE( aiment, 11 ), STATE( playerclass, 1 ),
};

static const camera_field_t s_BeamFields[] =		// custom_entity_state_t
{
	STATE( rendermode, 8 ), STATE_ORIGIN( 0, 19 ), STATE_ORIGIN( 1, 19 ), STATE_ORIGIN( 2, 19 ), STATE_3( angles, 17 ),
	STATE( sequence, 16 ), STATE( skin, 16 ), STATE( modelindex, 16 ), STATE( scale, 8 ), STATE( body, 8 ),
	STATE_BYTES_3( rendercolor, 8 ), STATE_KIND( renderfx, 8, FIELD_FX ), STATE( renderamt, 8 ), STATE( frame, 8 ),
	STATE( animtime, 8 ),
};

// always, never: kinds of fields that are sent whether they differ or not, and that are not sent
static int PointCamera_Differ( const entity_state_t &from, const entity_state_t &to, int always = 0 )
{
	const camera_field_t *fields = s_EntityFields;
	int count = ARRAYSIZE( s_EntityFields ), never = 0;
	if ( to.number <= gpGlobals->maxClients )
	{
		fields = s_PlayerFields;
		count = ARRAYSIZE( s_PlayerFields );
	}
	else if ( to.entityType == ENTITY_BEAM )
	{
		fields = s_BeamFields;
		count = ARRAYSIZE( s_BeamFields );
	}
	if ( to.movetype == MOVETYPE_FOLLOW && to.aiment )
		never = FIELD_ORIGIN;
	else if ( to.aiment != from.aiment )
		always |= FIELD_ORIGIN;

	int bits = 0, last = -1;
	for ( int i = 0; i < count; i++ )
	{
		const camera_field_t &f = fields[i];
		if ( f.kind & never )
			continue;
		const byte *a = (const byte *)&from + f.offset, *b = (const byte *)&to + f.offset;
		if ( !( f.kind & always )
			&& ( f.size == 4 ? *(const int *)a == *(const int *)b : f.size == 2 ? *(const short *)a == *(const short *)b : *a == *b ) )
			continue;
		bits += f.bits;
		last = i;
	}
	return ( bits + ( last / 8 + ( last >= 0 ) ) * 8 + 15 + 3 + 7 ) / 8;	// its number, and the size of the mask
}

// as AddToFullPack makes it for a client, without what depends on the client
static void PointCamera_State( int e, const edict_t *ent, entity_state_t &state )
{
	const entvars_t &v = ent->v;
	const bool player = e <= gpGlobals->maxClients;
	memset( &state, 0, sizeof( state ) );
	state.number = e;
	state.entityType = ( v.flags & FL_CUSTOMENTITY ) ? ENTITY_BEAM : ENTITY_NORMAL;
	state.animtime = (int)( 1000.0 * v.animtime ) / 1000.0;
	state.origin = v.origin;
	state.angles = v.angles;
	state.mins = v.mins;
	state.maxs = v.maxs;
	state.startpos = v.startpos;
	state.endpos = v.endpos;
	state.modelindex = v.modelindex;
	state.frame = v.frame;
	state.skin = v.skin;
	state.effects = v.effects;
	state.eflags = ( v.animtime && !player ) ? EFLAG_SLERP : 0;
	if ( v.flags & ( FL_CLIENT | FL_MONSTER ) )
		state.eflags |= EFLAG_FLESH_SOUND;
	state.scale = v.scale;
	state.solid = v.solid;
	state.colormap = v.colormap;
	state.movetype = v.movetype;
	state.sequence = v.sequence;
	state.framerate = v.framerate;
	state.body = v.body;
	memcpy( state.controller, v.controller, sizeof( state.controller ) );
	memcpy( state.blending, v.blending, 2 );
	state.rendermode = v.rendermode;
	state.renderamt = v.renderamt;
	state.renderfx = v.renderfx;
	state.rendercolor.r = v.rendercolor.x;
	state.rendercolor.g = v.rendercolor.y;
	state.rendercolor.b = v.rendercolor.z;
	state.aiment = v.aiment ? ENTINDEX( v.aiment ) : 0;
	const int owner = v.owner ? ENTINDEX( v.owner ) : 0;
	state.owner = owner <= gpGlobals->maxClients ? owner : 0;
	if ( player )
	{
		state.basevelocity = v.basevelocity;
		state.weaponmodel = MODEL_INDEX( STRING( v.weaponmodel ) );
		state.gaitsequence = v.gaitsequence;
		state.spectator = v.flags & FL_SPECTATOR;
		state.friction = v.friction;
		state.gravity = v.gravity;
		state.usehull = ( v.flags & FL_DUCKING ) ? 1 : 0;
		return;
	}
	state.playerclass = v.playerclass;
	if ( v.movetype == MOVETYPE_PUSH && ( v.velocity != g_vecZero || v.avelocity != g_vecZero ) )
	{
		// where a door or train goes to (MoverPrediction_FillState): all of it
		state.basevelocity = state.startpos = state.endpos = Vector( 1, 1, 1 );
		state.fuser1 = state.fuser2 = 1;
		state.iuser1 = 1;
	}
}

// What it takes from its baseline, and from a like entity that is before it in an update: the last one of its kind, or
// the last one with its model. (The engine takes the best of the 64 before it.)
static void PointCamera_CountBytes( int e, const entity_state_t *pKind, const entity_state_t *pModel )
{
	static const entity_state_t none = entity_state_t();	// made since the map's start
	const entity_state_t &state = s_States[e];
	const entity_state_t &baseline = e < (int)s_Baselines.size() ? s_Baselines[e] : none;
	const int fades = ( e <= gpGlobals->maxClients || s_Wearer[e] ) && Semiclip_Fades() ? FIELD_FADES : 0;

	camera_bytes_t &bytes = s_Bytes[e];
	bytes.whole = PointCamera_Differ( baseline, state, fades );
	bytes.marked = PointCamera_Differ( baseline, state, fades | FIELD_FX );
	bytes.known = bytes.whole;
	if ( pKind )
		bytes.known = min( (int)bytes.known, PointCamera_Differ( *pKind, state, fades ) );
	if ( pModel && pModel != pKind )
		bytes.known = min( (int)bytes.known, PointCamera_Differ( *pModel, state, fades ) );
	bytes.known = max( (int)bytes.known, CAMERA_KNOWN_BYTES );
}

// every entity that has a model and is not hidden (AddToFullPack leaves out more), once for all players
static void PointCamera_ListSendable( void )
{
	if ( s_flSendable == gpGlobals->time )
		return;
	s_flSendable = gpGlobals->time;
	s_Sendable.clear();
	static const camera_bytes_t unlisted = { CAMERA_UNLISTED_BYTES, CAMERA_UNLISTED_BYTES, CAMERA_UNLISTED_BYTES };
	s_Bytes.assign( gpGlobals->maxEntities, unlisted );
	s_Wearer.assign( gpGlobals->maxEntities, 0 );
	s_States.resize( gpGlobals->maxEntities );
	memset( s_Groups, 0, sizeof( s_Groups ) );
	const edict_t *pWorld = INDEXENT( 0 );
	if ( !pWorld )
		return;
	static std::vector<int> model;		// by model index: the last entity with it
	model.assign( model.size(), 0 );
	int kinds[4] = { 0, 0, 0, 0 };		// the last player, worn piece, beam, other
	const int last = gpGlobals->maxEntities;
	for ( int e = 1; e < last; e++ )
	{
		const edict_t *ent = pWorld + e;
		if ( ent->free || ent->v.modelindex <= 0 || ent->v.effects == EF_NODRAW )
			continue;
		s_Sendable.push_back( e );

		const bool player = e <= gpGlobals->maxClients;
		const int aiment = ( !player && ent->v.movetype == MOVETYPE_FOLLOW && ent->v.aiment ) ? ENTINDEX( ent->v.aiment ) : 0;
		if ( aiment >= 1 && aiment <= gpGlobals->maxClients )
			s_Wearer[e] = aiment;
		const int kind = player ? 0 : s_Wearer[e] ? 1 : ( ent->v.flags & FL_CUSTOMENTITY ) ? 2 : 3;
		if ( ent->v.modelindex >= (int)model.size() )
			model.resize( ent->v.modelindex + 1, 0 );
		const int same = kind < 2 ? 0 : model[ ent->v.modelindex ];	// a beam's model is that of its sprite

		PointCamera_State( e, ent, s_States[e] );
		PointCamera_CountBytes( e, kinds[ kind ] ? &s_States[ kinds[ kind ] ] : NULL,
			( same && s_States[ same ].entityType == s_States[e].entityType ) ? &s_States[ same ] : NULL );
		kinds[ kind ] = e;
		if ( kind >= 2 )
			model[ ent->v.modelindex ] = e;

		const int group = player ? e : s_Wearer[e];
		if ( group && group < (int)ARRAYSIZE( s_Groups ) )
		{
			s_Groups[ group ].count++;
			s_Groups[ group ].whole += s_Bytes[e].marked;
			s_Groups[ group ].known += s_Bytes[e].known;
		}
	}
}

// Which entities a camera sees: in its PVS and in its picture, or near the picture's edge. An entity's box is taken as a
// ball. The cone's tip is moved back until everything inside is a ball that touches the picture's cone.
static void PointCamera_MakeList( int i )
{
	camera_sight_t &s = s_Sights[i];
	const float age = gpGlobals->time - s.listed;
	if ( !s.sees.empty() && age >= 0 && age < CAMERA_SIGHT_TIME )
		return;
	s.listed = gpGlobals->time;
	s.sees.assign( gpGlobals->maxEntities, 0 );

	const CPointCamera *pCamera = PointCamera_ByIndex( i );
	Vector forward;
	g_engfuncs.pfnAngleVectors( pCamera->pev->angles, forward, NULL, NULL );
	// to the corner of a 16:9 picture
	const float half = atan( tan( pCamera->m_flFov * M_PI / 360.0 ) * 1.53 ) + CAMERA_CONE_MARGIN * M_PI / 180.0;
	const bool all = half > 85.0f * M_PI / 180.0f;
	const float cosine = cos( half ), back = 1.0f / sin( half );

	PointCamera_ListSendable();
	const edict_t *pWorld = INDEXENT( 0 );
	for ( size_t n = 0; n < s_Sendable.size(); n++ )
	{
		const int e = s_Sendable[n];
		const edict_t *ent = pWorld + e;
		if ( !EntityLeafs_CheckVisibility( e, ent, &s.pvs[0] ) || !EnvStatic_ZoneSeenFrom( e, ent, s.origin ) )
			continue;
		const float radius = ( ent->v.absmax - ent->v.absmin ).Length() * 0.5f + 1.0f;
		const Vector to = ( ent->v.absmin + ent->v.absmax ) * 0.5f - pCamera->pev->origin + forward * ( radius * back );
		s.sees[e] = all || DotProduct( to, forward ) >= to.Length() * cosine;
	}
	if ( s.parent > 0 && s.parent < (int)s.sees.size() )
		s.sees[ s.parent ] = 1;
}

void PointCamera_SetView( edict_t *pClient, const Vector &vecEye )
{
	const int iClient = ENTINDEX( pClient );
	if ( iClient < 1 || iClient >= (int)ARRAYSIZE( s_Viewers ) )
		return;
	camera_viewer_t &v = s_Viewers[ iClient ];
	// None for the cameras in this one if he watched none in the last one: his own were not counted then. And if the last
	// one was full: some of his own may have been left out.
	const bool counted = v.count > 0 && v.own + v.extra < CAMERA_PACKET_ENTITIES;
	v.room = counted ? CAMERA_PACKET_ENTITIES - CAMERA_PACKET_RESERVE - v.own : 0;
	v.roomBytes = CAMERA_PACKET_BYTES - v.ownBytes;
	if ( !v.count || v.own + v.extra > 0 )
		v.update++;		// not when nothing was asked for the last one: no update came of it (test commands)
	v.count = v.own = v.extra = v.ownBytes = 0;
	v.waits = false;
	const float since = gpGlobals->time - v.updated;
	v.updated = gpGlobals->time;
	v.fresh = ( since >= 0 && since < 0.1f ) ? min( v.fresh + since * 10 * CAMERA_NEW_BYTES, CAMERA_NEW_BYTES ) : CAMERA_NEW_BYTES;
	if ( v.last.empty() )
	{
		v.last.assign( gpGlobals->maxEntities, -1 );
		v.had.assign( gpGlobals->maxEntities, -1 );
		v.since.assign( gpGlobals->maxEntities, 0 );
	}

	const byte *pSet = NULL;
	bool watched[ WSCREEN_MAX_CAMERAS ] = { false };
	for ( int i = 0; i < g_iCameraScreens; i++ )
	{
		camera_screen_t &s = s_Screens[i];
		CBaseEntity *pScreen = s.screen;
		Vector mins, maxs, front;
		float dist;
		const int camera = pScreen ? PointCamera_ScreenPlace( pScreen, mins, maxs, front, dist ) : 0;
		if ( !camera || watched[ camera - 1 ] )
			continue;
		CPointCamera *pCamera = PointCamera_ByIndex( camera - 1 );
		if ( !pCamera || !pCamera->m_bOn )
			continue;

		// as the client decides (worldscreen.cpp): near enough and in front of it
		const Vector toEye = vecEye - ( mins + maxs ) * 0.5f;
		if ( ( dist > 0 && toEye.Length() > dist ) || ( front != g_vecZero && DotProduct( toEye, front ) <= 0 ) )
			continue;
		if ( s.leafs.empty() || s.mins != mins || s.maxs != maxs )
		{
			s.leafs.assign( EntityLeafs_SetBytes(), 0 );
			if ( s.leafs.empty() || !EntityLeafs_Box( mins - Vector( 1, 1, 1 ), maxs + Vector( 1, 1, 1 ), &s.leafs[0] ) )
			{
				s.leafs.clear();
				continue;
			}
			s.mins = mins;
			s.maxs = maxs;
		}
		if ( !pSet )
			pSet = ENGINE_SET_PVS( (float *)&vecEye );
		if ( pSet && !PointCamera_InSet( s.leafs, pSet ) )
			continue;
		watched[ camera - 1 ] = true;
	}
	for ( int i = 0; i < WSCREEN_MAX_CAMERAS; i++ )
	{
		if ( !watched[i] )
			continue;
		s_Told[i].watched = gpGlobals->time;
		if ( !PointCamera_MakeSight( i ) )
			continue;
		PointCamera_MakeList( i );
		v.cameras[ v.count++ ] = i;
	}
}

// he had it in his last update, and long enough for his client to have it
static bool PointCamera_Known( const camera_viewer_t &v, int e )
{
	return v.had[e] >= v.update - 1 && gpGlobals->time - v.since[e] >= CAMERA_KNOWN_TIME;
}

static void PointCamera_Had( camera_viewer_t &v, int e )
{
	if ( v.had[e] < v.update - 1 || gpGlobals->time < v.since[e] )
		v.since[e] = gpGlobals->time;
	v.had[e] = v.update;
}

// How many the cameras may add. His own are counted also by what he can see now: he may have come to a busier place since
// his last update.
void PointCamera_SetRoom( edict_t *pClient, byte *pPVS )
{
	const int iClient = ENTINDEX( pClient );
	if ( iClient < 1 || iClient >= (int)ARRAYSIZE( s_Viewers ) || !s_Viewers[ iClient ].count )
		return;
	camera_viewer_t &v = s_Viewers[ iClient ];

	const float age = gpGlobals->time - v.counted;
	const Vector eye = pClient->v.origin + pClient->v.view_ofs;
	if ( v.counted < 0 || age < 0 || age >= CAMERA_SIGHT_TIME || ( eye - v.countedAt ).Length() > 16.0f )
	{
		const edict_t *pWorld = INDEXENT( 0 );
		v.visible = v.visibleBytes = 0;
		for ( size_t n = 0; n < s_Sendable.size(); n++ )
		{
			const int e = s_Sendable[n];
			if ( !EntityLeafs_CheckVisibility( e, pWorld + e, pPVS ) )
				continue;
			v.visible++;
			v.visibleBytes += PointCamera_Known( v, e ) ? s_Bytes[e].known : s_Bytes[e].whole;
		}
		v.counted = gpGlobals->time;
		v.countedAt = eye;
	}
	v.room = min( v.room, CAMERA_PACKET_ENTITIES - CAMERA_PACKET_RESERVE - v.visible );
	v.roomBytes = min( v.roomBytes, CAMERA_PACKET_BYTES - v.visibleBytes );
}

BOOL PointCamera_SendsTo( int e, const edict_t *ent, edict_t *pHost )
{
	const int iClient = ENTINDEX( pHost );
	if ( iClient < 1 || iClient >= (int)ARRAYSIZE( s_Viewers ) )
		return FALSE;
	camera_viewer_t &v = s_Viewers[ iClient ];
	if ( !v.count || e < 0 || e >= (int)v.last.size() || e >= (int)s_Wearer.size() )
		return FALSE;

	// What a player wears comes with him: he took the room for it (the engine asks in the order of the indexes).
	if ( s_Wearer[e] )
	{
		if ( v.last[ s_Wearer[e] ] != v.update )
			return FALSE;
		PointCamera_Had( v, e );
		return TRUE;
	}

	bool seen = false;
	for ( int i = 0; i < v.count && !seen; i++ )
		seen = s_Sights[ v.cameras[i] ].sees[e] != 0;
	if ( !seen )
		return FALSE;

	const bool known = PointCamera_Known( v, e );
	int count = 1, bytes = known ? s_Bytes[e].known : s_Bytes[e].marked;
	if ( e <= gpGlobals->maxClients && s_Groups[e].count > 0 )
	{
		count = s_Groups[e].count;
		bytes = known ? s_Groups[e].known : s_Groups[e].whole;
	}
	if ( v.extra + count > v.room || bytes > v.roomBytes )
		return FALSE;
	if ( v.last[e] < v.update - 1 )
	{
		// new: one that needs more than may come now gets it before those after him, and one that needs more than ever may
		// come at once (a player with a large outfit) gets it when there is all of it
		if ( v.waits || v.fresh < min( bytes, CAMERA_NEW_BYTES ) )
		{
			v.waits = true;
			return FALSE;
		}
		v.fresh -= bytes;
	}
	v.last[e] = v.update;
	PointCamera_Had( v, e );
	v.extra += count;
	v.roomBytes -= bytes;
	return TRUE;
}

void PointCamera_EntitySent( int e, edict_t *pHost, bool bMarked )
{
	const int iClient = ENTINDEX( pHost );
	if ( iClient < 1 || iClient >= (int)ARRAYSIZE( s_Viewers ) || !s_Viewers[ iClient ].count || e >= (int)s_Bytes.size() )
		return;
	camera_viewer_t &v = s_Viewers[ iClient ];
	v.own++;
	v.ownBytes += PointCamera_Known( v, e ) ? s_Bytes[e].known : bMarked ? s_Bytes[e].marked : s_Bytes[e].whole;
	PointCamera_Had( v, e );
}
