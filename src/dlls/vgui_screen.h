//=========================================================
// vgui_screen: a VGUI2 panel shown on a rectangle in the world, which players can aim at and click (SBO Source's
// vgui_screen, reimplemented for GoldSrc; docs/WORLD_SCREENS.md). vgui_control_proxy changes a control on one.
//
// The server knows where the screens are and what they show (a layout name); each client builds and draws the panel
// itself (src/cl_dll/worldscreen/). Clients get every screen in the WScreen message after their HUD was
// (re)initialised, through the shared per-client send queue (client_sendqueue.h), and the changes as they happen. A
// button's command comes back as the client command "vgui_screen_command <entindex> <command>", which fires the
// screen's targets; the click itself as "vgui_screen_click <entindex> <button> <number>", which every player gets, so
// that all of them see the same screen.
//=========================================================

#ifndef VGUI_SCREEN_H
#define VGUI_SCREEN_H

#include "point_camera.h"

class CBasePlayer;

// spawnflags
#define SF_VGUI_SCREEN_START_INACTIVE	1
#define SF_VGUI_SCREEN_INPUT_DISABLED	2	// display only: no aim, cursor or clicks; its commands are refused
#define SF_VGUI_SCREEN_MOVIE_SOUND2D	4	// movie: its sound at the same volume everywhere (no falloff, no direction)
#define SF_VGUI_SCREEN_MOVIE_NOSOUND	8	// movie: no sound

#define VGUI_SCREEN_DEFAULT_MOVIE_RADIUS	1250	// "radius" (Source's ambient_generic "Max Audible Distance")

#define VGUI_SCREEN_MAX_COMMAND_TARGETS	16	// "~<command>" keys per screen
#define VGUI_SCREEN_MAX_BUTTONS			512	// buttons of a layout whose clicks are shared
#define VGUI_SCREEN_MAX_KEPT			512	// changes a screen keeps, for players who join later

// m_iKeptOp: a WSCREEN_CONTROL_* (a change by the map), or a player's click on a button
#define VGUI_KEPT_CLICK		-1

class CVGuiScreen : public CPointEntity
{
public:
	void	Spawn( void );
	void	Precache( void );
	void	Activate( void );
	void	KeyValue( KeyValueData *pkvd );
	void	Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value );
	void	UpdateOnRemove( void );
	void	RuntimeKeyValueChanged( const char *keyName );

	virtual int		Save( CSave &save );
	virtual int		Restore( CRestore &restore );
	static	TYPEDESCRIPTION m_SaveData[];

	BOOL	IsActive( void ) { return m_bActive; }
	int		CameraPlace( Vector &mins, Vector &maxs, Vector &front, float &dist );	// PointCamera_ScreenPlace

	// The send queue's sender (SENDQUEUE_WORLDSCREEN): after a player's HUD was (re)initialised (entering the game,
	// "fullupdate"), every screen's DEFINE and kept state, from iCursor on while they fit in iBudget
	static int	SendQueued( CBasePlayer *pPlayer, int &iCursor, int &iBudget );
	// A vgui_control_proxy's change: sent to everybody; its latest state per control and property (and the latest
	// sequence per animation state group) is kept for players who join later
	void	SetControl( string_t control, int op, string_t value );
	// vgui_screen_command from a player: checked, then the targets are fired
	void	PlayerCommand( CBasePlayer *pPlayer, const char *command );
	// vgui_screen_click from a player: checked, then sent to everybody and kept; number is the player's own count
	void	PlayerClick( CBasePlayer *pPlayer, const char *button, int number );
	// A round starts: what the players clicked is gone, what the map changed stays
	void	RoundReset( void );

private:
	BOOL	CanUse( CBasePlayer *pPlayer );			// an active screen that takes input, a living player in reach
	BOOL	InReach( CBasePlayer *pPlayer );
	void	ReadButtons( const byte *layout, int length );	// the names of the layout's controls with a "command"
	int		FindButton( const char *name );			// its index, -1 if the layout has none
	BOOL	SharesClicks( void ) { return m_iButtons > 0 && !IsMovie() && !IsCamera() && !( pev->spawnflags & SF_VGUI_SCREEN_INPUT_DISABLED ); }
	void	Keep( int op, string_t name, string_t value );	// the latest change, moved to the end of the list
	void	RemoveKept( int i );
	void	Restart( CBasePlayer *pPlayer );		// this screen again from its layout, for one player
	// Bound mode: the carrier brush entity, or NULL (removed since)
	CBaseEntity	*Carrier( void ) { return m_bBound ? (CBaseEntity *)m_hCarrier : NULL; }
	void	SendState( void );
	int		DefineSize( void );						// the DEFINE message's size in bytes
	void	SendDefine( CBasePlayer *pPlayer );
	void	SendReset( CBasePlayer *pPlayer );
	void	SendControl( CBasePlayer *pPlayer, string_t control, int op, const char *value, int age );
	int		KeptItems( void ) { return 1 + m_iKept; }	// the DEFINE, then the kept changes in the order they were made
	int		KeptSize( int item, BOOL bReset );			// the size in bytes of an item's message
	void	SendKept( CBasePlayer *pPlayer, int item, BOOL bReset );
	int		KeptAge( int i );							// WSCREEN_AGE_PER_SECOND

	string_t	m_iszPanelName;		// "panelname": ui/scripts/screens/<panelname>.res on the client
	// Movie screen (docs/WORLD_SCREENS.md, "Movie screens"; key names of Source's vgui_movie_display and
	// ambient_generic): "moviefilename" an Ogg Theora video in video/, "looping", "health" volume 0-10, "radius"
	string_t	m_iszMovie;
	BOOL		m_bLooping;
	float		m_flRadius;
	float		m_flMovieStart;		// gpGlobals->time it started (became active)
	BOOL		IsMovie( void ) { return !FStringNull( m_iszMovie ); }
	int			MovieVolume( void );
	// Camera screen (point_camera.h): "camera" the name of the point_camera it shows, instead of a panel
	string_t	m_iszCamera;
	BOOL		m_bCamera;
	BOOL		IsCamera( void ) { return m_bCamera; }
	BOOL		IsFar( void );	// its place is sent as floats too
	int			m_iCamera;			// its number (PointCamera_Find; not saved), 0: none
	float		m_flWidth;			// "width", world units
	float		m_flHeight;			// "height"
	float		m_flInputDistance;	// "inputdistance"
	int			m_iUpdateDist;		// "updatedist": repainted within this many units; 0 the client's worldscreen_update_dist, -1 no limit
	BOOL		m_bNoCursor;		// "showcursor" 0: no cursor while aimed at it (default -1 and 1: the cursor)
	BOOL		m_bActive;
	string_t	m_iszSurface;		// "surface": targetname of the carrier brush entity (bound mode; docs/WORLD_SCREENS.md)
	BOOL		m_bBound;			// "surface" named a brush entity (found in Activate): shown on its faces
	EHANDLE		m_hCarrier;			// that entity (NULL once it is removed: the screen is then not shown)

	// "~<command>" keys: the target fired for a button with that command
	int			m_iCommandTargets;
	string_t	m_iszCommands[ VGUI_SCREEN_MAX_COMMAND_TARGETS ];
	string_t	m_iszCommandTargets[ VGUI_SCREEN_MAX_COMMAND_TARGETS ];

	// the layout's buttons, read with it in Precache (not saved)
	int			m_iButtons;
	string_t	m_iszButtons[ VGUI_SCREEN_MAX_BUTTONS ];
	byte		m_bButtonAnim[ VGUI_SCREEN_MAX_BUTTONS ];	// a click changes the screen: it is kept

	// What changed since the map start, oldest first, each kind of change once (its latest): per control its text,
	// enabled and visible state, per animation state group its sequence, per button its last click. A sequence sets
	// fixed values, so the later one of two that touch the same control decides, and in this order a player who joins
	// later ends with what the others see.
	int			m_iKept;
	int			m_iKeptOp[ VGUI_SCREEN_MAX_KEPT ];		// WSCREEN_CONTROL_* or VGUI_KEPT_CLICK
	string_t	m_iszKeptName[ VGUI_SCREEN_MAX_KEPT ];	// control, state group or button
	string_t	m_iszKeptValue[ VGUI_SCREEN_MAX_KEPT ];
	float		m_flKeptTime[ VGUI_SCREEN_MAX_KEPT ];
	BOOL		m_bKeptFull;							// the note about a full list was printed
	int			m_iRestart;								// bit (player index - 1): to be started again for them (not saved)
};

// ClientCommand "vgui_screen_command <entindex> <command>" and "vgui_screen_click <entindex> <button> <number>"
void VGuiScreen_ClientCommand( CBasePlayer *pPlayer );
void VGuiScreen_ClientClick( CBasePlayer *pPlayer );

#endif // VGUI_SCREEN_H
