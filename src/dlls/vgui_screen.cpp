//=========================================================
// vgui_screen and vgui_control_proxy, see vgui_screen.h and docs/WORLD_SCREENS.md.
//
// SBO Source's vgui_screen, mapped to GoldSrc (no entity inputs and outputs, no networked variables for a point
// entity):
//   * SetActive / SetInactive: Use (ON, OFF, TOGGLE); spawnflag 1 "Start inactive".
//   * OnCommand: "target", fired on every button command; "~<command>": the target fired for that command.
//     Activator: the player who clicked.
//   * SetControlText / Enabled / Visible: vgui_control_proxy (keys "screen", "controlname", "mode", "text"), fired.
//   * The screen's data: the WScreen message, to everybody on a change and to every player who enters the game.
//     Unlike Source, the latest state of each control the map changed (text / value, enabled, visible), the
//     latest animation sequence per state group and the last click on each button are kept, in the order they were
//     made, and sent to players who join later, through the shared per-client send queue (client_sendqueue.h: a byte
//     budget per player and round, so a map with many screens can't overflow a joining client's reliable channel).
//   * Everybody sees the same screen: a player's click goes to the server with the button's name
//     (vgui_screen_click) and from there to every player, whose client plays the button's "anim:" commands on its own
//     panel. The clicking client played them already and gets the click back too: that is how it knows the order the
//     server has put its clicks and the others' in (cl_dll/worldscreen/worldscreen_clicks.h). Only names of buttons
//     in the layout the server has are taken, so no client can play a sequence that no button starts.
//   * Spawnflag 2 "Input Disabled": a display only screen; its commands are refused.
//   * The server checks a command: an active screen, a living player who is not spectating, standing in front of
//     the screen within "inputdistance" of its plane and its rectangle, not more than 10 commands a second.
//   * SBO 2.0 addition, "surface" (bound mode): the panel is shown on the faces of a brush entity (the carrier)
//     that have the tool texture {screen, stretched as the texture is aligned on them. The client reads those faces
//     from the map's .bsp itself; the server sends the carrier's entity index and submodel, sets the carrier's
//     render mode to Solid (amount 255) so that the {screen faces are invisible, and checks a command against the
//     carrier's box (absmin / absmax, which follow a moving carrier).
//=========================================================

#include	"worldscreen_layout_doc.h"	// game_shared: the layout's buttons (before util.h's min and max)
#include	"extdll.h"
#include	"util.h"
#include	"cbase.h"
#include	"player.h"
#include	"saverestore.h"
#include	"vgui_screen.h"
#include	"video_shared.h"	// game_shared: movie names
#include	"vgui_screen_shared.h"
#include	"client_sendqueue.h"
#include	"movewith.h"
#include	<string.h>

extern int gmsgWScreen;
extern int CountPlayers( void );

// The client's reach test, plus this much for movement and latency between the click and the command
#define VGUI_SCREEN_REACH_SLACK		32.0f
// A player's button commands: this many a second, and this many at once (a button may have several, and the client sends
// them in one go)
#define VGUI_SCREEN_COMMAND_RATE	10.0f
#define VGUI_SCREEN_COMMAND_BURST	8.0f

// The send queue (client_sendqueue.h), as point_worldtext's (names and strings of the same sizes): after the client's
// InitHUD this long before its first screens, then at most this many bytes of WScreen messages per round over all
// screens (a longer message goes alone), a round every this long
#define VGUI_SCREEN_QUEUE_DELAY		0.5f
#define VGUI_SCREEN_QUEUE_BYTES		800
#define VGUI_SCREEN_QUEUE_INTERVAL	0.1f
// the queue's cursor: entity index * this + the screen's next kept item (KeptItems), and two flags
#define VGUI_SCREEN_QUEUE_STRIDE	1024
#if 1 + VGUI_SCREEN_MAX_KEPT > VGUI_SCREEN_QUEUE_STRIDE
#error VGUI_SCREEN_QUEUE_STRIDE: a screen has more kept items
#endif
#define VGUI_SCREEN_QUEUE_RESTART	( 1 << 30 )	// only the screens to be started again (CVGuiScreen::Restart)
#define VGUI_SCREEN_QUEUE_PLACE		( VGUI_SCREEN_QUEUE_RESTART - 1 )
#define VGUI_SCREEN_MSG_OVERHEAD	3	// the user message's id and length

// All players' clicks together, in bytes: at most this much a second and this much at once. What the server sends to
// everybody in one frame shares one buffer of 4000 bytes on Valve's engine (sv.reliable_datagram), and more in it stops
// the server.
#define VGUI_SCREEN_CLICK_BYTES			3200.0f
#define VGUI_SCREEN_CLICK_BYTES_AT_ONCE	800.0f

static wscreen_limit_t s_CommandLimit[ 33 ];	// per player index: button commands
static wscreen_limit_t s_ClickLimit[ 33 ];	// per player index: clicks
static wscreen_limit_t s_AllClicksLimit;	// bytes sent for clicks
// per player index: the last click dealt with (its number, 1 .. 255) and whose it was (another player may have the slot
// now)
static int s_iLastClick[ 33 ], s_iLastClickUser[ 33 ];

// 1 .. 32, or 0: no player's
static int ClickIndex( CBasePlayer *pPlayer )
{
	const int index = pPlayer->entindex();
	return ( index >= 1 && index < (int)ARRAYSIZE( s_iLastClick ) ) ? index : 0;
}

// CVGuiScreen::m_iRestart
static int RestartBit( CBasePlayer *pPlayer )
{
	const int index = ClickIndex( pPlayer );
	return index ? 1 << ( index - 1 ) : 0;
}

static CVGuiScreen *ScreenByIndex( int index )
{
	if ( index <= gpGlobals->maxClients || index >= gpGlobals->maxEntities )
		return NULL;
	edict_t *pEdict = INDEXENT( index );
	if ( FNullEnt( pEdict ) || pEdict->free || !FClassnameIs( pEdict, "vgui_screen" ) )
		return NULL;
	return (CVGuiScreen *)CBaseEntity::Instance( pEdict );
}

LINK_ENTITY_TO_CLASS( vgui_screen, CVGuiScreen );

TYPEDESCRIPTION	CVGuiScreen::m_SaveData[] =
{
	DEFINE_FIELD( CVGuiScreen, m_iszPanelName, FIELD_STRING ),
	DEFINE_FIELD( CVGuiScreen, m_iszMovie, FIELD_STRING ),
	DEFINE_FIELD( CVGuiScreen, m_iszCamera, FIELD_STRING ),
	DEFINE_FIELD( CVGuiScreen, m_bCamera, FIELD_BOOLEAN ),
	DEFINE_FIELD( CVGuiScreen, m_bLooping, FIELD_BOOLEAN ),
	DEFINE_FIELD( CVGuiScreen, m_flRadius, FIELD_FLOAT ),
	DEFINE_FIELD( CVGuiScreen, m_flMovieStart, FIELD_TIME ),
	DEFINE_FIELD( CVGuiScreen, m_flWidth, FIELD_FLOAT ),
	DEFINE_FIELD( CVGuiScreen, m_flHeight, FIELD_FLOAT ),
	DEFINE_FIELD( CVGuiScreen, m_flInputDistance, FIELD_FLOAT ),
	DEFINE_FIELD( CVGuiScreen, m_iUpdateDist, FIELD_INTEGER ),
	DEFINE_FIELD( CVGuiScreen, m_bNoCursor, FIELD_BOOLEAN ),
	DEFINE_FIELD( CVGuiScreen, m_bActive, FIELD_BOOLEAN ),
	DEFINE_FIELD( CVGuiScreen, m_iszSurface, FIELD_STRING ),
	DEFINE_FIELD( CVGuiScreen, m_bBound, FIELD_BOOLEAN ),
	DEFINE_FIELD( CVGuiScreen, m_hCarrier, FIELD_EHANDLE ),
	DEFINE_FIELD( CVGuiScreen, m_iCommandTargets, FIELD_INTEGER ),
	DEFINE_ARRAY( CVGuiScreen, m_iszCommands, FIELD_STRING, VGUI_SCREEN_MAX_COMMAND_TARGETS ),
	DEFINE_ARRAY( CVGuiScreen, m_iszCommandTargets, FIELD_STRING, VGUI_SCREEN_MAX_COMMAND_TARGETS ),
	DEFINE_FIELD( CVGuiScreen, m_iKept, FIELD_INTEGER ),
	DEFINE_ARRAY( CVGuiScreen, m_iKeptOp, FIELD_INTEGER, VGUI_SCREEN_MAX_KEPT ),
	DEFINE_ARRAY( CVGuiScreen, m_iszKeptName, FIELD_STRING, VGUI_SCREEN_MAX_KEPT ),
	DEFINE_ARRAY( CVGuiScreen, m_iszKeptValue, FIELD_STRING, VGUI_SCREEN_MAX_KEPT ),
	DEFINE_ARRAY( CVGuiScreen, m_flKeptTime, FIELD_TIME, VGUI_SCREEN_MAX_KEPT ),
};

IMPLEMENT_SAVERESTORE( CVGuiScreen, CPointEntity );

void CVGuiScreen::KeyValue( KeyValueData *pkvd )
{
	if ( FStrEq( pkvd->szKeyName, "panelname" ) )
	{
		m_iszPanelName = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if ( FStrEq( pkvd->szKeyName, "moviefilename" ) )
	{
		if ( pkvd->szValue[0] )
			m_iszMovie = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if ( FStrEq( pkvd->szKeyName, "camera" ) )
	{
		// a camera screen is one from the start: at run time the key changes the camera only
		m_iszCamera = pkvd->szValue[0] ? ALLOC_STRING( pkvd->szValue ) : 0;
		pkvd->fHandled = TRUE;
	}
	else if ( FStrEq( pkvd->szKeyName, "looping" ) )
	{
		m_bLooping = atoi( pkvd->szValue ) != 0;
		pkvd->fHandled = TRUE;
	}
	else if ( FStrEq( pkvd->szKeyName, "radius" ) )
	{
		m_flRadius = atof( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if ( FStrEq( pkvd->szKeyName, "width" ) )
	{
		m_flWidth = atof( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if ( FStrEq( pkvd->szKeyName, "height" ) )
	{
		m_flHeight = atof( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if ( FStrEq( pkvd->szKeyName, "inputdistance" ) )
	{
		m_flInputDistance = atof( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if ( FStrEq( pkvd->szKeyName, "updatedist" ) )
	{
		// 0 (empty): the player's worldscreen_update_dist; > 0: this many units; -1: no limit
		m_iUpdateDist = atoi( pkvd->szValue );
		if ( m_iUpdateDist < 0 )
			m_iUpdateDist = -1;
		pkvd->fHandled = TRUE;
	}
	else if ( FStrEq( pkvd->szKeyName, "surface" ) )
	{
		if ( pkvd->szValue[0] )
			m_iszSurface = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if ( FStrEq( pkvd->szKeyName, "showcursor" ) )
	{
		m_bNoCursor = ( atoi( pkvd->szValue ) == 0 );
		pkvd->fHandled = TRUE;
	}
	else if ( pkvd->szKeyName[0] == '~' )
	{
		// Source's per-command output: "~floor1" "elevator_floor1"
		const char *command = pkvd->szKeyName + 1;
		if ( !WScreen_ValidName( command, WSCREEN_MAX_COMMAND, 1 ) || !pkvd->szValue[0] )
			ALERT( at_console, "vgui_screen: bad key \"%s\" \"%s\" (a button command and a target name)\n",
				pkvd->szKeyName, pkvd->szValue );
		else if ( m_iCommandTargets >= VGUI_SCREEN_MAX_COMMAND_TARGETS )
			ALERT( at_console, "vgui_screen: more than %d \"~<command>\" keys, \"%s\" ignored\n",
				VGUI_SCREEN_MAX_COMMAND_TARGETS, pkvd->szKeyName );
		else
		{
			m_iszCommands[ m_iCommandTargets ] = ALLOC_STRING( command );
			m_iszCommandTargets[ m_iCommandTargets ] = ALLOC_STRING( pkvd->szValue );
			m_iCommandTargets++;
		}
		pkvd->fHandled = TRUE;
	}
	else
		CPointEntity::KeyValue( pkvd );
}

void CVGuiScreen::Spawn( void )
{
	if ( IsMovie() && !VideoShared_IsValidName( STRING( m_iszMovie ), true ) )
	{
		// printed at every developer level: the mapper must see it
		g_engfuncs.pfnServerPrint( UTIL_VarArgs( "Error: vgui_screen at (%.0f %.0f %.0f): \"moviefilename\" \"%s\" refused (%s): "
			"removed\n", pev->origin.x, pev->origin.y, pev->origin.z, STRING( m_iszMovie ),
			VideoShared_NameError( STRING( m_iszMovie ), true ) ) );
		REMOVE_ENTITY( edict() );
		return;
	}
	// a movie screen shows no panel: "panelname" is not needed (the FGD's default is ignored)
	if ( IsMovie() )
		m_iszPanelName = MAKE_STRING( "movie" );
	else if ( !FStringNull( m_iszCamera ) )
	{
		m_bCamera = TRUE;
		m_iszPanelName = MAKE_STRING( "camera" );
	}
	if ( m_flRadius <= 0 )
		m_flRadius = VGUI_SCREEN_DEFAULT_MOVIE_RADIUS;

	if ( FStringNull( m_iszPanelName ) || !WScreen_ValidName( STRING( m_iszPanelName ), WSCREEN_MAX_PANELNAME, 0 ) )
	{
		ALERT( at_error, "vgui_screen at (%.0f %.0f %.0f): \"panelname\" missing or not a plain name (letters, digits, "
			"'_', '-', at most %d): removed\n", pev->origin.x, pev->origin.y, pev->origin.z, WSCREEN_MAX_PANELNAME - 1 );
		REMOVE_ENTITY( edict() );
		return;
	}

	// the FGD's defaults for keys the map leaves out (or sets to 0)
	if ( m_flWidth <= 0 )
		m_flWidth = 32;
	if ( m_flHeight <= 0 )
		m_flHeight = 32;
	if ( m_flInputDistance <= 0 )
		m_flInputDistance = WSCREEN_DEFAULT_INPUT_DISTANCE;
	if ( m_flInputDistance > WSCREEN_MAX_INPUT_DISTANCE )
		m_flInputDistance = WSCREEN_MAX_INPUT_DISTANCE;

	m_bActive = !( pev->spawnflags & SF_VGUI_SCREEN_START_INACTIVE );
	m_flMovieStart = gpGlobals->time;

	Precache();
	CPointEntity::Spawn();
}

void CVGuiScreen::Precache( void )
{
	if ( IsCamera() )
		return;
	if ( IsMovie() )
	{
		// the movie, so players download it (FastDL); no layout
		char movie[ VIDEO_MAX_PATH ];
		if ( VideoShared_MakePath( STRING( m_iszMovie ), true, movie, sizeof( movie ) ) )
			PRECACHE_GENERIC( (char *)STRING( ALLOC_STRING( movie ) ) );
		return;
	}

	// The layout: precached when the server has it, so players download a map's own layout like its other files
	// (the mod's layouts are on every client already)
	char path[ 128 ];
	snprintf( path, sizeof( path ), "ui/scripts/screens/%s.res", STRING( m_iszPanelName ) );
	int length = 0;
	byte *data = LOAD_FILE_FOR_ME( path, &length );
	if ( data )
	{
		ReadButtons( data, length );
		FREE_FILE( data );
		PRECACHE_GENERIC( (char *)STRING( ALLOC_STRING( path ) ) );
	}
	else
		ALERT( at_console, "vgui_screen \"%s\": the server has no %s (clients need it: the mod's or the map's), so "
			"the players' clicks on it are not shown to the others\n", STRING( pev->targetname ), path );

	// its animation script, if it has one (optional)
	snprintf( path, sizeof( path ), "ui/scripts/screens/%s_anims.txt", STRING( m_iszPanelName ) );
	data = LOAD_FILE_FOR_ME( path, &length );
	if ( data )
	{
		FREE_FILE( data );
		PRECACHE_GENERIC( (char *)STRING( ALLOC_STRING( path ) ) );
	}
}

// The names of the layout's controls with a "command": what a player can click on. The game names a control after its
// "fieldName", else after its section.
void CVGuiScreen::ReadButtons( const byte *layout, int length )
{
	m_iButtons = 0;

	// another screen has read this layout: its names
	CBaseEntity *pEntity = NULL;
	while ( ( pEntity = UTIL_FindEntityByClassname( pEntity, "vgui_screen" ) ) != NULL )
	{
		CVGuiScreen *pOther = (CVGuiScreen *)pEntity;
		if ( pOther == this || !pOther->m_iButtons || stricmp( STRING( pOther->m_iszPanelName ), STRING( m_iszPanelName ) ) )
			continue;
		m_iButtons = pOther->m_iButtons;
		memcpy( m_iszButtons, pOther->m_iszButtons, sizeof( m_iszButtons ) );
		memcpy( m_bButtonAnim, pOther->m_bButtonAnim, sizeof( m_bButtonAnim ) );
		return;
	}

	wslayout::Doc doc;
	if ( length <= 0 || !doc.SetText( std::string( (const char *)layout, length ) ) )
		return;
	for ( int i = 0; i < doc.Count(); i++ )
	{
		const std::string *command = doc.Get( i, "command" );
		if ( !command || command->empty() )
			continue;
		const std::string *field = doc.Get( i, "fieldName" );
		const char *name = field ? field->c_str() : doc.Sec( i ).name.c_str();
		if ( !WScreen_ValidName( name, WSCREEN_MAX_CONTROLNAME, 0 ) )
		{
			ALERT( at_console, "vgui_screen \"%s\": the button \"%s\" of %s has no plain name (letters, digits, '_', "
				"'-', at most %d): clicks on it are not shown to the other players\n", STRING( pev->targetname ), name,
				STRING( m_iszPanelName ), WSCREEN_MAX_CONTROLNAME - 1 );
			continue;
		}
		if ( FindButton( name ) >= 0 )
			continue;	// the game finds the first one of a name
		if ( m_iButtons >= VGUI_SCREEN_MAX_BUTTONS )
		{
			ALERT( at_console, "vgui_screen \"%s\": %s has more than %d buttons, clicks on the others are not shown to "
				"the other players\n", STRING( pev->targetname ), STRING( m_iszPanelName ), VGUI_SCREEN_MAX_BUTTONS );
			return;
		}
		m_iszButtons[ m_iButtons ] = ALLOC_STRING( name );
		m_bButtonAnim[ m_iButtons ] = WScreen_HasAnim( command->c_str() );
		m_iButtons++;
	}
}

int CVGuiScreen::FindButton( const char *name )
{
	for ( int i = 0; i < m_iButtons; i++ )
	{
		if ( !stricmp( STRING( m_iszButtons[i] ), name ) )
			return i;
	}
	return -1;
}

// PointCamera_Find gave the screen no camera: say so, unless the map has that camera (one too many: PointCamera_Find said it)
static void NoCameraNote( CBaseEntity *pScreen, const char *name )
{
	CBaseEntity *pEntity = NULL;
	while ( ( pEntity = UTIL_FindEntityByTargetname( pEntity, name ) ) != NULL )
	{
		if ( FClassnameIs( pEntity->pev, "point_camera" ) )
			return;
	}
	ALERT( at_console, "vgui_screen \"%s\": no point_camera named \"%s\", so the screen stays black\n",
		STRING( pScreen->pev->targetname ), name );
}

// Bound mode: find the carrier (every entity has spawned by now) and make its {screen faces invisible.
void CVGuiScreen::Activate( void )
{
	if ( IsCamera() )
	{
		m_iCamera = PointCamera_Find( STRING( m_iszCamera ) );
		if ( !m_iCamera )
			NoCameraNote( this, STRING( m_iszCamera ) );
		PointCamera_AddScreen( this );
	}

	if ( FStringNull( m_iszSurface ) || m_bBound )
		return;

	const char *name = STRING( m_iszSurface );
	CBaseEntity *pCarrier = UTIL_FindEntityByTargetname( NULL, name );
	const char *model = pCarrier ? STRING( pCarrier->pev->model ) : "";
	if ( !pCarrier || model[0] != '*' || atoi( model + 1 ) <= 0 )
	{
		ALERT( at_error, "vgui_screen \"%s\": \"surface\" \"%s\" is %s: shown on its rectangle (origin, angles, "
			"width, height) instead\n", STRING( pev->targetname ), name,
			pCarrier ? "not a brush entity (func_wall, func_door, ...)" : "no entity's name" );
		return;
	}
	if ( UTIL_FindEntityByTargetname( pCarrier, name ) )
		ALERT( at_console, "vgui_screen \"%s\": several entities are named \"%s\", the screen is on the first one "
			"(%s)\n", STRING( pev->targetname ), name, STRING( pCarrier->pev->classname ) );
	if ( pCarrier->pev->effects & EF_NODRAW )
		ALERT( at_console, "vgui_screen \"%s\": its carrier \"%s\" is not drawn (EF_NODRAW), so neither is the "
			"screen\n", STRING( pev->targetname ), name );

	// A {texture's palette index 255 is see-through only in render mode Solid (kRenderTransAlpha) with FX amount 255;
	// Solid looks like Normal on the carrier's other faces. Another mode the mapper chose is kept.
	if ( pCarrier->pev->rendermode == kRenderNormal )
	{
		pCarrier->pev->rendermode = kRenderTransAlpha;
		pCarrier->pev->renderamt = 255;
	}
	else if ( pCarrier->pev->rendermode != kRenderTransAlpha || pCarrier->pev->renderamt != 255 )
		ALERT( at_console, "vgui_screen \"%s\": its carrier \"%s\" has render mode %d, FX amount %.0f: its {screen "
			"faces are only invisible with Normal or Solid / 255\n", STRING( pev->targetname ), name,
			pCarrier->pev->rendermode, pCarrier->pev->renderamt );

	m_bBound = TRUE;
	m_hCarrier = pCarrier;
}

void CVGuiScreen::Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value )
{
	BOOL active = m_bActive;
	if ( useType == USE_ON )
		active = TRUE;
	else if ( useType == USE_OFF )
		active = FALSE;
	else if ( useType == USE_TOGGLE )
		active = !m_bActive;

	if ( active == m_bActive )
		return;
	m_bActive = active;
	if ( active )
		m_flMovieStart = gpGlobals->time;	// a movie starts over (the clients restart it with this STATE)
	SendState();
}

// "camera": it shows another one (trigger_changevalue)
void CVGuiScreen::RuntimeKeyValueChanged( const char *keyName )
{
	if ( !IsCamera() || stricmp( keyName, "camera" ) )
		return;
	m_iCamera = FStringNull( m_iszCamera ) ? 0 : PointCamera_Find( STRING( m_iszCamera ) );
	if ( !m_iCamera && !FStringNull( m_iszCamera ) )
		NoCameraNote( this, STRING( m_iszCamera ) );
	if ( CountPlayers() == 0 )
		return;	// the players who come get it with the DEFINE
	PointCamera_Send( m_iCamera, NULL );
	MESSAGE_BEGIN( MSG_ALL, gmsgWScreen );
		WRITE_BYTE( WSCREEN_OP_SHOW );
		WRITE_SHORT( entindex() );
		WRITE_BYTE( m_iCamera );
	MESSAGE_END();
}

int PointCamera_ScreenPlace( CBaseEntity *pScreen, Vector &mins, Vector &maxs, Vector &front, float &dist )
{
	return ( (CVGuiScreen *)pScreen )->CameraPlace( mins, maxs, front, dist );
}

int CVGuiScreen::CameraPlace( Vector &mins, Vector &maxs, Vector &front, float &dist )
{
	if ( !m_bActive )
		return 0;
	// the client's worldscreen_update_dist is 1024
	dist = m_iUpdateDist < 0 ? 0.0f : ( m_iUpdateDist > 0 ? (float)m_iUpdateDist : 1024.0f );
	if ( m_bBound )
	{
		CBaseEntity *pCarrier = Carrier();
		if ( !pCarrier )
			return 0;
		mins = pCarrier->pev->absmin;
		maxs = pCarrier->pev->absmax;
		front = g_vecZero;	// it may have faces on several sides
		return m_iCamera;
	}

	Vector right, up;
	g_engfuncs.pfnAngleVectors( pev->angles, front, right, up );
	// from its bottom left corner: to the viewer's right, and up
	const Vector corner = pev->origin - right * m_flWidth, high = up * m_flHeight;
	mins = maxs = pev->origin;
	for ( int i = 0; i < 3; i++ )
	{
		mins[i] = min( min( pev->origin[i], corner[i] ), min( pev->origin[i] + high[i], corner[i] + high[i] ) );
		maxs[i] = max( max( pev->origin[i], corner[i] ), max( pev->origin[i] + high[i], corner[i] + high[i] ) );
	}
	return m_iCamera;
}

// Removed (killtarget): the clients keep their copy of the screen until the next map, so it goes off for them; a movie
// stops with its sound
void CVGuiScreen::UpdateOnRemove( void )
{
	Use( NULL, NULL, USE_OFF, 0 );
	CPointEntity::UpdateOnRemove();
}

static int ScreenFlags( BOOL active, BOOL noCursor, BOOL bound, BOOL noInput )
{
	return ( active ? WSCREEN_FLAG_ACTIVE : 0 ) | ( noCursor ? WSCREEN_FLAG_NOCURSOR : 0 ) |
		( bound ? WSCREEN_FLAG_BOUND : 0 ) | ( noInput ? WSCREEN_FLAG_NOINPUT : 0 );
}

// a movie screen takes no input
static int MovieFlags( BOOL movie, BOOL looping, int spawnflags )
{
	if ( !movie )
		return 0;
	return WSCREEN_FLAG_MOVIE | WSCREEN_FLAG_NOINPUT | ( looping ? WSCREEN_FLAG_LOOP : 0 ) |
		( ( spawnflags & SF_VGUI_SCREEN_MOVIE_SOUND2D ) ? WSCREEN_FLAG_SOUND2D : 0 ) |
		( ( spawnflags & SF_VGUI_SCREEN_MOVIE_NOSOUND ) ? WSCREEN_FLAG_NOSOUND : 0 );
}

#define SCREEN_FLAGS	( ScreenFlags( m_bActive, m_bNoCursor, m_bBound, ( pev->spawnflags & SF_VGUI_SCREEN_INPUT_DISABLED ) != 0 ) \
						| MovieFlags( IsMovie(), m_bLooping, pev->spawnflags ) | ( IsCamera() ? WSCREEN_FLAG_NOINPUT : 0 ) )

// "health" as ambient_generic's volume, 0 - 10; empty (0): 10
int CVGuiScreen::MovieVolume( void )
{
	int v = (int)pev->health;
	if ( v <= 0 || v > 10 )
		v = 10;
	return v;
}

static void WriteAngle16( float a )
{
	WRITE_SHORT( (int)( a * ( 65536.0f / 360.0f ) ) & 0xFFFF );
}

BOOL CVGuiScreen::IsFar( void )
{
	return !m_bBound && WScreen_IsFar( pev->origin );
}

int CVGuiScreen::DefineSize( void )
{
	int iParent;
	Vector lo, la;
	const BOOL bParent = !m_bBound && MoveWith_ClientLink( this, &iParent, &lo, &la );
	return VGUI_SCREEN_MSG_OVERHEAD + 24 + 4 + 1 + (int)strlen( STRING( m_iszPanelName ) ) + 1 + ( m_bBound ? 4 : 0 ) +
		( IsMovie() ? (int)strlen( STRING( m_iszMovie ) ) + 1 + 4 + 1 + 2 : 0 ) +
		( bParent ? VGUI_SCREEN_MSG_OVERHEAD + 1 + 2 + 2 + 12 + 6 : 0 ) + ( IsFar() ? 12 : 0 ) +
		( IsCamera() ? 1 + PointCamera_MessageSize( m_iCamera ) : 0 );
}

void CVGuiScreen::SendDefine( CBasePlayer *pPlayer )
{
	if ( IsCamera() )
		PointCamera_Send( m_iCamera, pPlayer );

	MESSAGE_BEGIN( MSG_ONE, gmsgWScreen, NULL, pPlayer->pev );
		WRITE_BYTE( WSCREEN_OP_DEFINE );
		WRITE_SHORT( entindex() );
		WRITE_COORD( pev->origin.x );
		WRITE_COORD( pev->origin.y );
		WRITE_COORD( pev->origin.z );
		WriteAngle16( pev->angles.x );
		WriteAngle16( pev->angles.y );
		WriteAngle16( pev->angles.z );
		WRITE_COORD( m_flWidth );
		WRITE_COORD( m_flHeight );
		WRITE_SHORT( (int)m_flInputDistance );
		WRITE_BYTE( SCREEN_FLAGS );
		WRITE_STRING( STRING( m_iszPanelName ) );
		if ( m_bBound )
		{
			// the carrier's entity index and submodel ("*N"); 0 0 once it is removed: not shown
			CBaseEntity *pCarrier = Carrier();
			WRITE_SHORT( pCarrier ? pCarrier->entindex() : 0 );
			WRITE_SHORT( pCarrier ? atoi( STRING( pCarrier->pev->model ) + 1 ) : 0 );
		}
		if ( IsMovie() )
		{
			// the clock: milliseconds since it started, so a player who joins later sees the same frame
			float elapsed = gpGlobals->time - m_flMovieStart;
			if ( elapsed < 0 )
				elapsed = 0;
			WRITE_STRING( STRING( m_iszMovie ) );
			WRITE_LONG( (int)( elapsed * 1000.0f ) );
			WRITE_BYTE( MovieVolume() );
			WRITE_SHORT( (int)( m_flRadius > 32767 ? 32767 : m_flRadius ) );
		}
		WRITE_LONG( m_iUpdateDist );
		WRITE_BYTE( ( SharesClicks() ? WSCREEN_DEFINE_CLICKS : 0 ) | ( IsFar() ? WSCREEN_DEFINE_FAR : 0 ) );
		if ( IsFar() )
			WScreen_WriteExact( pev->origin );
		if ( IsCamera() )
			WRITE_BYTE( m_iCamera );
	MESSAGE_END();

	// SBO 2.1: a screen with a parent (movewith; not "surface", which follows its carrier already): the clients draw
	// it on the parent's drawn pose (docs/MOVEWITH.md)
	int iParent;
	Vector localOrigin, localAngles;
	if ( !m_bBound && MoveWith_ClientLink( this, &iParent, &localOrigin, &localAngles ) )
	{
		MESSAGE_BEGIN( MSG_ONE, gmsgWScreen, NULL, pPlayer->pev );
			WRITE_BYTE( WSCREEN_OP_PARENT );
			WRITE_SHORT( entindex() );
			WRITE_SHORT( iParent );
			WScreen_WriteExact( localOrigin );
			WriteAngle16( localAngles.x );
			WriteAngle16( localAngles.y );
			WriteAngle16( localAngles.z );
		MESSAGE_END();
	}
}

void CVGuiScreen::SendReset( CBasePlayer *pPlayer )
{
	const int index = ClickIndex( pPlayer );
	MESSAGE_BEGIN( MSG_ONE, gmsgWScreen, NULL, pPlayer->pev );
		WRITE_BYTE( WSCREEN_OP_RESET );
		WRITE_SHORT( entindex() );
		WRITE_BYTE( s_iLastClickUser[ index ] == GETPLAYERUSERID( pPlayer->edict() ) ? s_iLastClick[ index ] : 0 );
	MESSAGE_END();
}

void CVGuiScreen::SendState( void )
{
	if ( CountPlayers() == 0 )
		return;	// the players who come get it with the DEFINE
	MESSAGE_BEGIN( MSG_ALL, gmsgWScreen );
		WRITE_BYTE( WSCREEN_OP_STATE );
		WRITE_SHORT( entindex() );
		WRITE_BYTE( SCREEN_FLAGS );
	MESSAGE_END();
}

// pPlayer NULL: to everybody, just now; else a kept change, for a player who joined later: with its age
void CVGuiScreen::SendControl( CBasePlayer *pPlayer, string_t control, int op, const char *value, int age )
{
	if ( pPlayer )
		MESSAGE_BEGIN( MSG_ONE, gmsgWScreen, NULL, pPlayer->pev );
	else
	{
		// no broadcast before a client is in (the engine refuses user messages until a client has their list)
		if ( CountPlayers() == 0 )
			return;
		MESSAGE_BEGIN( MSG_ALL, gmsgWScreen );
	}
		WRITE_BYTE( WSCREEN_OP_CONTROL );
		WRITE_SHORT( entindex() );
		WRITE_BYTE( op );
		WRITE_STRING( FStringNull( control ) ? "" : STRING( control ) );
		WRITE_STRING( value );
		if ( pPlayer && op == WSCREEN_CONTROL_ANIMATION )
			WRITE_SHORT( age );
	MESSAGE_END();
}

void CVGuiScreen::SetControl( string_t control, int op, string_t value )
{
	SendControl( NULL, control, op, FStringNull( value ) ? "" : STRING( value ), 0 );

	// kept for players who join later: the latest state
	if ( op == WSCREEN_CONTROL_ANIMATION && ( FStringNull( control ) || !STRING( control )[0] ) )
	{
		// No state group: a one-shot animation, not kept. But on a screen the players have clicked on it has its place
		// between their clicks: it may have changed what they did (a keypad the map clears).
		int i;
		for ( i = 0; i < m_iKept; i++ )
		{
			if ( m_iKeptOp[i] == VGUI_KEPT_CLICK )
				break;
		}
		if ( i == m_iKept )
			return;
		control = 0;
	}
	Keep( op, control, value );
}

// The latest change of its kind, at the end of the list. A kind: a control's text, enabled or visible state, a state
// group's sequence (or, without a group, the sequence), a button's click.
void CVGuiScreen::Keep( int op, string_t name, string_t value )
{
	for ( int i = 0; i < m_iKept; i++ )
	{
		if ( m_iKeptOp[i] != op || !FStringNull( name ) != !FStringNull( m_iszKeptName[i] ) )
			continue;
		if ( FStringNull( name ) ? !stricmp( STRING( m_iszKeptValue[i] ), STRING( value ) )
								 : !stricmp( STRING( m_iszKeptName[i] ), STRING( name ) ) )
		{
			RemoveKept( i );
			break;
		}
	}
	if ( m_iKept >= VGUI_SCREEN_MAX_KEPT )
	{
		if ( !m_bKeptFull )
			ALERT( at_console, "vgui_screen \"%s\": more than %d changes, the oldest are not kept for players who join "
				"later\n", STRING( pev->targetname ), VGUI_SCREEN_MAX_KEPT );
		m_bKeptFull = TRUE;
		RemoveKept( 0 );
	}
	m_iKeptOp[ m_iKept ] = op;
	m_iszKeptName[ m_iKept ] = name;
	m_iszKeptValue[ m_iKept ] = value;
	m_flKeptTime[ m_iKept ] = gpGlobals->time;
	m_iKept++;
}

void CVGuiScreen::RemoveKept( int i )
{
	const int after = --m_iKept - i;
	memmove( &m_iKeptOp[i], &m_iKeptOp[ i + 1 ], after * sizeof( m_iKeptOp[0] ) );
	memmove( &m_iszKeptName[i], &m_iszKeptName[ i + 1 ], after * sizeof( m_iszKeptName[0] ) );
	memmove( &m_iszKeptValue[i], &m_iszKeptValue[ i + 1 ], after * sizeof( m_iszKeptValue[0] ) );
	memmove( &m_flKeptTime[i], &m_flKeptTime[ i + 1 ], after * sizeof( m_flKeptTime[0] ) );

	// the players who are being sent this screen's list and have got item 1 + i: their next one moved up too
	for ( int index = 1; index <= gpGlobals->maxClients; index++ )
	{
		CBasePlayer *pPlayer = (CBasePlayer *)UTIL_PlayerByIndex( index );
		if ( !pPlayer )
			continue;
		sendqueue_state_t *q = &pPlayer->m_SendQueue[ SENDQUEUE_WORLDSCREEN ];
		const int place = q->cursor & VGUI_SCREEN_QUEUE_PLACE;
		if ( q->sending && place / VGUI_SCREEN_QUEUE_STRIDE == entindex() && place % VGUI_SCREEN_QUEUE_STRIDE > 1 + i )
			q->cursor--;
	}
}

int CVGuiScreen::KeptAge( int i )
{
	const float age = ( gpGlobals->time - m_flKeptTime[i] ) * WSCREEN_AGE_PER_SECOND;
	return age <= 0 ? 0 : ( age >= WSCREEN_MAX_AGE ? WSCREEN_MAX_AGE : (int)age );
}

// Item 0: the DEFINE, with bReset a RESET after it; then the kept changes.
int CVGuiScreen::KeptSize( int item, BOOL bReset )
{
	if ( item == 0 )
		return DefineSize() + ( bReset ? VGUI_SCREEN_MSG_OVERHEAD + 4 : 0 );

	const int i = item - 1;
	const int name = FStringNull( m_iszKeptName[i] ) ? 0 : (int)strlen( STRING( m_iszKeptName[i] ) );
	if ( m_iKeptOp[i] == VGUI_KEPT_CLICK )
		return VGUI_SCREEN_MSG_OVERHEAD + 5 + name + 1 + 2;
	return VGUI_SCREEN_MSG_OVERHEAD + 4 + name + 1 +
		( FStringNull( m_iszKeptValue[i] ) ? 0 : (int)strlen( STRING( m_iszKeptValue[i] ) ) ) + 1 +
		( m_iKeptOp[i] == WSCREEN_CONTROL_ANIMATION ? 2 : 0 );
}

void CVGuiScreen::SendKept( CBasePlayer *pPlayer, int item, BOOL bReset )
{
	if ( item == 0 )
	{
		SendDefine( pPlayer );
		if ( bReset )
			SendReset( pPlayer );
		return;
	}

	const int i = item - 1;
	if ( m_iKeptOp[i] == VGUI_KEPT_CLICK )
	{
		MESSAGE_BEGIN( MSG_ONE, gmsgWScreen, NULL, pPlayer->pev );
			WRITE_BYTE( WSCREEN_OP_CLICK );
			WRITE_SHORT( entindex() );
			WRITE_BYTE( 0 );
			WRITE_BYTE( 0 );
			WRITE_STRING( STRING( m_iszKeptName[i] ) );
			WRITE_SHORT( KeptAge( i ) );
		MESSAGE_END();
		return;
	}
	SendControl( pPlayer, m_iszKeptName[i], m_iKeptOp[i], FStringNull( m_iszKeptValue[i] ) ? "" : STRING( m_iszKeptValue[i] ),
		KeptAge( i ) );
}

// The send queue (client_sendqueue.h, SENDQUEUE_WORLDSCREEN): the screens in entity order, each one's DEFINE and
// kept changes, from iCursor (entity index * VGUI_SCREEN_QUEUE_STRIDE + item, and the flag) on while they fit in
// iBudget. Read from the screens when sent, and a change made meanwhile is at the end of the list, so it is sent again
// after the older ones. TRUE: all sent; FALSE: go on from iCursor later.
int CVGuiScreen::SendQueued( CBasePlayer *pPlayer, int &iCursor, int &iBudget )
{
	const int iRestartBit = RestartBit( pPlayer );
	const int iFlag = iCursor & VGUI_SCREEN_QUEUE_RESTART;
	const int iPlace = iCursor & VGUI_SCREEN_QUEUE_PLACE;
	const int iFirst = iPlace / VGUI_SCREEN_QUEUE_STRIDE;
	BOOL bRestart = FALSE;	// a screen this pass has left behind is to be started again: one more pass
	for ( int index = gpGlobals->maxClients + 1; index < gpGlobals->maxEntities; index++ )
	{
		CVGuiScreen *pScreen = ScreenByIndex( index );
		if ( !pScreen )
			continue;
		const BOOL bReset = ( pScreen->m_iRestart & iRestartBit ) != 0;
		if ( index < iFirst )
		{
			bRestart |= bReset;
			continue;
		}
		if ( iFlag && !bReset )
			continue;

		for ( int item = ( index == iFirst ) ? iPlace % VGUI_SCREEN_QUEUE_STRIDE : 0; item < pScreen->KeptItems(); item++ )
		{
			const int iSize = pScreen->KeptSize( item, bReset );
			if ( iSize > iBudget && iBudget < VGUI_SCREEN_QUEUE_BYTES )
			{
				iCursor = ( index * VGUI_SCREEN_QUEUE_STRIDE + item ) | iFlag;
				return FALSE;
			}
			pScreen->SendKept( pPlayer, item, bReset );
			iBudget -= iSize;
		}
		pScreen->m_iRestart &= ~iRestartBit;
	}
	if ( !bRestart )
		return TRUE;
	iCursor = VGUI_SCREEN_QUEUE_RESTART;
	return FALSE;
}

// This screen again from the start for a player who has it: a RESET, then what is kept. Through the send queue, a round
// after now at the earliest, so that a client asking for it over and over gets no more than a joining one.
void CVGuiScreen::Restart( CBasePlayer *pPlayer )
{
	if ( pPlayer->pev->flags & FL_FAKECLIENT )
		return;

	m_iRestart |= RestartBit( pPlayer );
	sendqueue_state_t *q = &pPlayer->m_SendQueue[ SENDQUEUE_WORLDSCREEN ];
	if ( !q->sending )
	{
		q->sending = TRUE;
		q->cursor = VGUI_SCREEN_QUEUE_RESTART;
		q->nextSend = gpGlobals->time + VGUI_SCREEN_QUEUE_INTERVAL;
	}
	else if ( ( q->cursor & VGUI_SCREEN_QUEUE_PLACE ) / VGUI_SCREEN_QUEUE_STRIDE == entindex() )
		q->cursor = ( entindex() * VGUI_SCREEN_QUEUE_STRIDE ) | ( q->cursor & VGUI_SCREEN_QUEUE_RESTART );
	// else the queue comes to this screen yet, or once more
}

static SendQueue_Sender s_ScreenSender( SENDQUEUE_WORLDSCREEN, CVGuiScreen::SendQueued, 0, VGUI_SCREEN_QUEUE_DELAY,
	VGUI_SCREEN_QUEUE_INTERVAL, VGUI_SCREEN_QUEUE_BYTES );

// Standing in front of the screen: within inputdistance of its plane (front side) and of its rectangle. Source
// measured from the screen's corner, which is wrong for wide screens.
// Bound mode: within inputdistance of the carrier's box (the client checks the front side of the faces).
BOOL CVGuiScreen::InReach( CBasePlayer *pPlayer )
{
	if ( m_bBound )
	{
		CBaseEntity *pCarrier = Carrier();
		if ( !pCarrier )
			return FALSE;
		const Vector eye = pPlayer->pev->origin + pPlayer->pev->view_ofs;
		const float reach = m_flInputDistance + VGUI_SCREEN_REACH_SLACK;
		for ( int i = 0; i < 3; i++ )
		{
			if ( eye[i] < pCarrier->pev->absmin[i] - reach || eye[i] > pCarrier->pev->absmax[i] + reach )
				return FALSE;
		}
		return TRUE;
	}

	UTIL_MakeVectors( pev->angles );
	const Vector normal = gpGlobals->v_forward;
	const Vector right = -gpGlobals->v_right;	// the viewer's right: the screen's width
	const Vector up = gpGlobals->v_up;

	const Vector rel = pPlayer->pev->origin + pPlayer->pev->view_ofs - pev->origin;
	const float reach = m_flInputDistance + VGUI_SCREEN_REACH_SLACK;
	const float dist = DotProduct( rel, normal );
	if ( dist < -VGUI_SCREEN_REACH_SLACK || dist > reach )
		return FALSE;
	const float x = DotProduct( rel, right );
	const float y = DotProduct( rel, up );
	return x >= -reach && x <= m_flWidth + reach && y >= -reach && y <= m_flHeight + reach;
}

BOOL CVGuiScreen::CanUse( CBasePlayer *pPlayer )
{
	return !( pev->spawnflags & SF_VGUI_SCREEN_INPUT_DISABLED ) && !IsMovie() && m_bActive && pPlayer->IsAlive() &&
		!pPlayer->IsObserver() && !pPlayer->m_bSpectating && InReach( pPlayer );
}

void CVGuiScreen::PlayerCommand( CBasePlayer *pPlayer, const char *command )
{
	if ( !CanUse( pPlayer ) )
		return;

	if ( !WScreen_Allow( &s_CommandLimit[ ClickIndex( pPlayer ) ], gpGlobals->time, 1, VGUI_SCREEN_COMMAND_RATE,
			VGUI_SCREEN_COMMAND_BURST ) )
	{
		ALERT( at_aiconsole, "vgui_screen \"%s\": \"%s\" from %s refused (too many)\n", STRING( pev->targetname ), command,
			STRING( pPlayer->pev->netname ) );
		return;
	}

	ALERT( at_aiconsole, "vgui_screen \"%s\": \"%s\" from %s\n", STRING( pev->targetname ), command,
		STRING( pPlayer->pev->netname ) );

	if ( !FStringNull( pev->target ) )
		FireTargets( STRING( pev->target ), pPlayer, this, USE_TOGGLE, 0 );

	for ( int i = 0; i < m_iCommandTargets; i++ )
	{
		if ( !stricmp( STRING( m_iszCommands[i] ), command ) )
			FireTargets( STRING( m_iszCommandTargets[i] ), pPlayer, this, USE_TOGGLE, 0 );
	}
}

// A click on a button, shown on this player's screen already: to everybody, the player too (the number tells their
// client which click it is). A refused click is taken back there: their screen starts again from the kept state.
void CVGuiScreen::PlayerClick( CBasePlayer *pPlayer, const char *button, int number )
{
	const int index = ClickIndex( pPlayer );
	if ( !SharesClicks() || !index )
		return;	// a client that sends this has not got it from the screen's DEFINE

	s_iLastClick[ index ] = number;
	s_iLastClickUser[ index ] = GETPLAYERUSERID( pPlayer->edict() );
	const int b = FindButton( button );
	const int iSize = VGUI_SCREEN_MSG_OVERHEAD + 5 + (int)strlen( button ) + 1;
	if ( b < 0 || !CanUse( pPlayer ) ||
		 !WScreen_Allow( &s_ClickLimit[ index ], gpGlobals->time, 1, WSCREEN_CLICK_RATE, WSCREEN_CLICK_BURST_SERVER ) ||
		 !WScreen_Allow( &s_AllClicksLimit, gpGlobals->time, iSize, VGUI_SCREEN_CLICK_BYTES, VGUI_SCREEN_CLICK_BYTES_AT_ONCE ) )
	{
		ALERT( at_aiconsole, "vgui_screen \"%s\": click on \"%s\" from %s refused\n", STRING( pev->targetname ), button,
			STRING( pPlayer->pev->netname ) );
		if ( b < 0 || m_bButtonAnim[b] )
			Restart( pPlayer );
		return;
	}

	ALERT( at_aiconsole, "vgui_screen \"%s\": click on \"%s\" from %s\n", STRING( pev->targetname ), button,
		STRING( pPlayer->pev->netname ) );
	MESSAGE_BEGIN( MSG_ALL, gmsgWScreen );
		WRITE_BYTE( WSCREEN_OP_CLICK );
		WRITE_SHORT( entindex() );
		WRITE_BYTE( index );
		WRITE_BYTE( number );
		WRITE_STRING( STRING( m_iszButtons[b] ) );
	MESSAGE_END();
	if ( m_bButtonAnim[b] )
		Keep( VGUI_KEPT_CLICK, m_iszButtons[b], 0 );
}

// round_hooks.h, before the round's players spawn. What the players clicked goes (and the one-shot animations kept
// between their clicks); what the map set stays, as the map's logic does from one round to the next.
void CVGuiScreen::RoundReset( void )
{
	BOOL bClicks = FALSE;
	for ( int i = m_iKept - 1; i >= 0; i-- )
	{
		if ( m_iKeptOp[i] == VGUI_KEPT_CLICK || ( m_iKeptOp[i] == WSCREEN_CONTROL_ANIMATION && FStringNull( m_iszKeptName[i] ) ) )
		{
			RemoveKept( i );
			bClicks = TRUE;
		}
	}
	if ( !bClicks )
		return;
	for ( int index = 1; index <= gpGlobals->maxClients; index++ )
	{
		CBasePlayer *pPlayer = (CBasePlayer *)UTIL_PlayerByIndex( index );
		if ( pPlayer )
			Restart( pPlayer );
	}
}

void VGuiScreen_ClientCommand( CBasePlayer *pPlayer )
{
	if ( CMD_ARGC() != 3 )
		return;
	const char *command = CMD_ARGV( 2 );
	// a plain command: never run, only compared with the map's "~<command>" keys
	if ( !WScreen_ValidName( command, WSCREEN_MAX_COMMAND, 1 ) )
		return;
	CVGuiScreen *pScreen = ScreenByIndex( atoi( CMD_ARGV( 1 ) ) );
	if ( pScreen )
		pScreen->PlayerCommand( pPlayer, command );
}

void VGuiScreen_ClientClick( CBasePlayer *pPlayer )
{
	if ( CMD_ARGC() != 4 )
		return;
	const char *button = CMD_ARGV( 2 );
	const int number = atoi( CMD_ARGV( 3 ) );
	if ( number < 1 || number > 255 || !WScreen_ValidName( button, WSCREEN_MAX_CONTROLNAME, 0 ) )
		return;
	CVGuiScreen *pScreen = ScreenByIndex( atoi( CMD_ARGV( 1 ) ) );
	if ( pScreen )
		pScreen->PlayerClick( pPlayer, button, number );
}

//=========================================================
// vgui_control_proxy: when fired, changes one control of the screen(s) named "screen" for everybody: its text
// (or value: a ProgressBar, AnalogBar or Slider takes the text as a percentage), enabled or visible state ("mode"),
// or plays a sequence of the layout's animation script (mode 5: "text" = the sequence, "controlname" = the state
// group it is kept under for players who join later, empty: not kept). Replaces Source's SetControlText /
// SetControlEnabled / SetControlVisible inputs and the proxy's inputs (GoldSrc's Use carries no text). The text
// is read when fired, so trigger_changevalue / trigger_copyvalue can write it first.
//=========================================================

#define VGUI_PROXY_MODE_TEXT	0
#define VGUI_PROXY_MODE_ENABLE	1
#define VGUI_PROXY_MODE_DISABLE	2
#define VGUI_PROXY_MODE_SHOW	3
#define VGUI_PROXY_MODE_HIDE	4
#define VGUI_PROXY_MODE_ANIMATE	5

class CVGuiControlProxy : public CPointEntity
{
public:
	void	KeyValue( KeyValueData *pkvd );
	void	Spawn( void );
	void	Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value );

	virtual int		Save( CSave &save );
	virtual int		Restore( CRestore &restore );
	static	TYPEDESCRIPTION m_SaveData[];

private:
	string_t	m_iszScreen;		// "screen"
	string_t	m_iszControl;		// "controlname"
	string_t	m_iszText;			// "text"
	int			m_iMode;			// "mode"
};

LINK_ENTITY_TO_CLASS( vgui_control_proxy, CVGuiControlProxy );

TYPEDESCRIPTION	CVGuiControlProxy::m_SaveData[] =
{
	DEFINE_FIELD( CVGuiControlProxy, m_iszScreen, FIELD_STRING ),
	DEFINE_FIELD( CVGuiControlProxy, m_iszControl, FIELD_STRING ),
	DEFINE_FIELD( CVGuiControlProxy, m_iszText, FIELD_STRING ),
	DEFINE_FIELD( CVGuiControlProxy, m_iMode, FIELD_INTEGER ),
};

IMPLEMENT_SAVERESTORE( CVGuiControlProxy, CPointEntity );

void CVGuiControlProxy::KeyValue( KeyValueData *pkvd )
{
	if ( FStrEq( pkvd->szKeyName, "screen" ) )
	{
		m_iszScreen = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if ( FStrEq( pkvd->szKeyName, "controlname" ) )
	{
		m_iszControl = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if ( FStrEq( pkvd->szKeyName, "text" ) )
	{
		m_iszText = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if ( FStrEq( pkvd->szKeyName, "mode" ) )
	{
		m_iMode = atoi( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else
		CPointEntity::KeyValue( pkvd );
}

void CVGuiControlProxy::Spawn( void )
{
	if ( m_iMode == VGUI_PROXY_MODE_ANIMATE )
	{
		if ( FStringNull( m_iszText ) || !WScreen_ValidName( STRING( m_iszText ), WSCREEN_MAX_CONTROLNAME, 0 ) )
			ALERT( at_console, "vgui_control_proxy \"%s\": \"text\" (the sequence) missing or not a plain name\n",
				STRING( pev->targetname ) );
		if ( !FStringNull( m_iszControl ) && STRING( m_iszControl )[0] &&
			 !WScreen_ValidName( STRING( m_iszControl ), WSCREEN_MAX_CONTROLNAME, 0 ) )
			ALERT( at_console, "vgui_control_proxy \"%s\": \"controlname\" (the state group) not a plain name\n",
				STRING( pev->targetname ) );
	}
	else if ( FStringNull( m_iszControl ) || !WScreen_ValidName( STRING( m_iszControl ), WSCREEN_MAX_CONTROLNAME, 0 ) )
		ALERT( at_console, "vgui_control_proxy \"%s\": \"controlname\" missing or not a plain name: does nothing\n",
			STRING( pev->targetname ) );
	if ( !FStringNull( m_iszText ) && strlen( STRING( m_iszText ) ) >= WSCREEN_MAX_VALUE )
	{
		ALERT( at_console, "vgui_control_proxy \"%s\": \"text\" longer than %d characters, cut\n",
			STRING( pev->targetname ), WSCREEN_MAX_VALUE - 1 );
		char text[ WSCREEN_MAX_VALUE ];
		strncpy( text, STRING( m_iszText ), sizeof( text ) - 1 );
		text[ sizeof( text ) - 1 ] = 0;
		m_iszText = ALLOC_STRING( text );
	}
	CPointEntity::Spawn();
}

void CVGuiControlProxy::Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value )
{
	if ( FStringNull( m_iszScreen ) )
		return;
	const bool hasControl = !FStringNull( m_iszControl ) && STRING( m_iszControl )[0];
	if ( m_iMode == VGUI_PROXY_MODE_ANIMATE )
	{
		if ( FStringNull( m_iszText ) || !WScreen_ValidName( STRING( m_iszText ), WSCREEN_MAX_CONTROLNAME, 0 ) ||
			 ( hasControl && !WScreen_ValidName( STRING( m_iszControl ), WSCREEN_MAX_CONTROLNAME, 0 ) ) )
			return;
	}
	else if ( !hasControl || !WScreen_ValidName( STRING( m_iszControl ), WSCREEN_MAX_CONTROLNAME, 0 ) )
		return;

	// a text written by trigger_changevalue / trigger_copyvalue may be longer than the message allows
	if ( !FStringNull( m_iszText ) && strlen( STRING( m_iszText ) ) >= WSCREEN_MAX_VALUE )
	{
		char text[ WSCREEN_MAX_VALUE ];
		strncpy( text, STRING( m_iszText ), sizeof( text ) - 1 );
		text[ sizeof( text ) - 1 ] = 0;
		m_iszText = ALLOC_STRING( text );
	}

	int op;
	string_t val;
	switch ( m_iMode )
	{
	case VGUI_PROXY_MODE_ENABLE:	op = WSCREEN_CONTROL_ENABLED;	val = MAKE_STRING( "1" ); break;
	case VGUI_PROXY_MODE_DISABLE:	op = WSCREEN_CONTROL_ENABLED;	val = MAKE_STRING( "0" ); break;
	case VGUI_PROXY_MODE_SHOW:		op = WSCREEN_CONTROL_VISIBLE;	val = MAKE_STRING( "1" ); break;
	case VGUI_PROXY_MODE_HIDE:		op = WSCREEN_CONTROL_VISIBLE;	val = MAKE_STRING( "0" ); break;
	case VGUI_PROXY_MODE_ANIMATE:	op = WSCREEN_CONTROL_ANIMATION;	val = m_iszText; break;
	default:						op = WSCREEN_CONTROL_TEXT;		val = m_iszText; break;
	}

	CBaseEntity *pEntity = NULL;
	while ( ( pEntity = UTIL_FindEntityByTargetname( pEntity, STRING( m_iszScreen ) ) ) != NULL )
	{
		if ( FClassnameIs( pEntity->pev, "vgui_screen" ) )
			( (CVGuiScreen *)pEntity )->SetControl( m_iszControl, op, val );
	}
}
