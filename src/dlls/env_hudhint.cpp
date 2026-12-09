//=========================================================
// env_hudhint: see env_hudhint.h.
//
// Use: ON / TOGGLE (and SET) shows the hint (to the activator, or every player in play with "All Players"); shown
// again, it stays for another hold time. OFF hides it for the same players.
//
// Only players in play get it (SboScoreboard_InPlay, as env_tutor): never spectators, dead or waiting players, bots
// or HLTV. A hint is sent once the player's HUD exists (InitHUD clears the client's hints): a hint for a player whose
// HUD is not ready yet (the spawn that puts him in play) waits for it in the entity's think.
//=========================================================

#include	"extdll.h"
#include	"util.h"
#include	"cbase.h"
#include	"player.h"
#include	"saverestore.h"
#include	"env_hudhint.h"

extern int gmsgHudHint;

#define HUDHINT_MAX_PLAYERS		32
#define HUDHINT_DEFAULT_HOLD	5.0f	// featureful HINT_DURATION
#define HUDHINT_THINK			0.1f

class CEnvHudHint : public CPointEntity
{
public:
	CEnvHudHint( void );

	void	Spawn( void );
	void	KeyValue( KeyValueData *pkvd );
	void	Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value );
	void	EXPORT PendingThink( void );

	virtual int		Save( CSave &save );
	virtual int		Restore( CRestore &restore );
	static	TYPEDESCRIPTION m_SaveData[];

	// The player spawned: shown if "Show on player spawn" (once his HUD is ready and he is in play)
	void	PlayerSpawned( CBasePlayer *pPlayer );

private:
	void	Apply( CBasePlayer *pPlayer, BOOL hide );
	void	Queue( CBasePlayer *pPlayer );
	BOOL	CanShowTo( CBasePlayer *pPlayer );
	void	Send( CBasePlayer *pPlayer );
	void	SendHide( CBasePlayer *pPlayer );

	string_t	m_iszCommand;
	string_t	m_iszMaster;
	float		m_flHoldTime;
	int			m_shownUserId[ HUDHINT_MAX_PLAYERS + 1 ];	// "Once per player": the userid of the slot's player who saw it
	unsigned int	m_pendingBits;							// players (1u << index - 1) waiting for their HUD
};

LINK_ENTITY_TO_CLASS( env_hudhint, CEnvHudHint );

TYPEDESCRIPTION	CEnvHudHint::m_SaveData[] =
{
	DEFINE_FIELD( CEnvHudHint, m_iszCommand, FIELD_STRING ),
	DEFINE_FIELD( CEnvHudHint, m_iszMaster, FIELD_STRING ),
	DEFINE_FIELD( CEnvHudHint, m_flHoldTime, FIELD_FLOAT ),
	DEFINE_ARRAY( CEnvHudHint, m_shownUserId, FIELD_INTEGER, HUDHINT_MAX_PLAYERS + 1 ),
};

IMPLEMENT_SAVERESTORE( CEnvHudHint, CPointEntity );

// Runs before the keyvalues: the defaults of a key the map doesn't set, the same as the FGD's
CEnvHudHint::CEnvHudHint( void )
{
	m_iszCommand = iStringNull;
	m_iszMaster = iStringNull;
	m_flHoldTime = HUDHINT_DEFAULT_HOLD;
	m_pendingBits = 0;
	memset( m_shownUserId, 0, sizeof( m_shownUserId ) );
}

void CEnvHudHint::KeyValue( KeyValueData *pkvd )
{
	if ( FStrEq( pkvd->szKeyName, "command" ) )
	{
		m_iszCommand = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if ( FStrEq( pkvd->szKeyName, "holdtime" ) )
	{
		m_flHoldTime = atof( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if ( FStrEq( pkvd->szKeyName, "master" ) )
	{
		m_iszMaster = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else
		CPointEntity::KeyValue( pkvd );
}

void CEnvHudHint::Spawn( void )
{
	if ( m_flHoldTime < 0 )
		m_flHoldTime = 0;

	if ( FStringNull( m_iszCommand ) && FStringNull( pev->message ) )
		ALERT( at_console, "env_hudhint \"%s\" has neither a command nor a message: it shows nothing\n",
			STRING( pev->targetname ) );

	CPointEntity::Spawn();
}

// A human player's client (no bots, no HLTV: no HUD to show it)
static BOOL IsHintClient( CBasePlayer *pPlayer )
{
	if ( !pPlayer || FNullEnt( pPlayer->edict() ) || FStringNull( pPlayer->pev->netname ) )
		return FALSE;

	if ( !( pPlayer->pev->flags & FL_CLIENT ) || ( pPlayer->pev->flags & ( FL_FAKECLIENT | FL_PROXY ) ) )
		return FALSE;

	int playerIndex = pPlayer->entindex();
	return playerIndex >= 1 && playerIndex <= HUDHINT_MAX_PLAYERS;
}

// The client has run InitHUD (it clears its hints on a new map / connection): only then hints are sent
static BOOL ClientReady( CBasePlayer *pPlayer )
{
	return pPlayer->m_fGameHUDInitialized && !pPlayer->m_fInitHUD;
}

void CEnvHudHint::Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value )
{
	if ( !FStringNull( m_iszMaster ) && !UTIL_IsMasterTriggered( m_iszMaster, pActivator ) )
		return;

	if ( FStringNull( m_iszCommand ) && FStringNull( pev->message ) )
		return;

	const BOOL hide = ( useType == USE_OFF );

	if ( !( pev->spawnflags & SF_HUDHINT_ALLPLAYERS ) )
	{
		if ( pActivator && pActivator->IsPlayer() )
			Apply( (CBasePlayer *)pActivator, hide );
		return;
	}

	for ( int i = 1; i <= gpGlobals->maxClients; i++ )
		Apply( (CBasePlayer *)UTIL_PlayerByIndex( i ), hide );
}

void CEnvHudHint::Apply( CBasePlayer *pPlayer, BOOL hide )
{
	if ( !IsHintClient( pPlayer ) )
		return;

	if ( hide )
	{
		m_pendingBits &= ~( 1u << ( pPlayer->entindex() - 1 ) );
		if ( ClientReady( pPlayer ) )
			SendHide( pPlayer );
		return;
	}

	if ( !CanShowTo( pPlayer ) )
		return;

	if ( ClientReady( pPlayer ) )
		Send( pPlayer );
	else
		Queue( pPlayer );
}

void CEnvHudHint::Queue( CBasePlayer *pPlayer )
{
	m_pendingBits |= 1u << ( pPlayer->entindex() - 1 );
	SetThink( &CEnvHudHint::PendingThink );
	pev->nextthink = gpGlobals->time + HUDHINT_THINK;
}

BOOL CEnvHudHint::CanShowTo( CBasePlayer *pPlayer )
{
	// players in play only: not the dead, players waiting for the next round or still in the join / loadout menus,
	// observers of any kind (as env_tutor)
	if ( !SboScoreboard_InPlay( pPlayer ) )
		return FALSE;

	if ( pev->spawnflags & SF_HUDHINT_ONCE )
	{
		const int playerIndex = pPlayer->entindex();
		if ( m_shownUserId[ playerIndex ] && m_shownUserId[ playerIndex ] == GETPLAYERUSERID( pPlayer->edict() ) )
			return FALSE;
	}

	return TRUE;
}

void CEnvHudHint::Send( CBasePlayer *pPlayer )
{
	const int playerIndex = pPlayer->entindex();
	m_pendingBits &= ~( 1u << ( playerIndex - 1 ) );
	m_shownUserId[ playerIndex ] = GETPLAYERUSERID( pPlayer->edict() );

	char command[ HUDHINT_MAX_COMMAND + 1 ];
	char message[ HUDHINT_MAX_MESSAGE + 1 ];
	strncpy( command, FStringNull( m_iszCommand ) ? "" : STRING( m_iszCommand ), sizeof( command ) - 1 );
	command[ sizeof( command ) - 1 ] = '\0';
	strncpy( message, FStringNull( pev->message ) ? "" : STRING( pev->message ), sizeof( message ) - 1 );
	message[ sizeof( message ) - 1 ] = '\0';

	float hold = m_flHoldTime * 10.0f + 0.5f;
	if ( hold > 32000.0f )
		hold = 32000.0f;

	MESSAGE_BEGIN( MSG_ONE, gmsgHudHint, NULL, pPlayer->pev );
		WRITE_BYTE( 1 );
		WRITE_SHORT( entindex() );
		WRITE_SHORT( (int)hold );
		WRITE_STRING( command );
		WRITE_STRING( message );
	MESSAGE_END();
}

void CEnvHudHint::SendHide( CBasePlayer *pPlayer )
{
	MESSAGE_BEGIN( MSG_ONE, gmsgHudHint, NULL, pPlayer->pev );
		WRITE_BYTE( 0 );
		WRITE_SHORT( entindex() );
	MESSAGE_END();
}

void CEnvHudHint::PendingThink( void )
{
	for ( int i = 1; i <= HUDHINT_MAX_PLAYERS && m_pendingBits; i++ )
	{
		const unsigned int bit = 1u << ( i - 1 );
		if ( !( m_pendingBits & bit ) )
			continue;

		CBasePlayer *pPlayer = ( i <= gpGlobals->maxClients ) ? (CBasePlayer *)UTIL_PlayerByIndex( i ) : NULL;
		if ( !IsHintClient( pPlayer ) || !CanShowTo( pPlayer ) )
		{
			// gone, or out of play (the connect-time spawn in the join menus: the spawn into play queues it again)
			m_pendingBits &= ~bit;
			continue;
		}

		if ( ClientReady( pPlayer ) )
			Send( pPlayer );
	}

	if ( m_pendingBits )
		pev->nextthink = gpGlobals->time + HUDHINT_THINK;
	else
		SetThink( NULL );
}

void CEnvHudHint::PlayerSpawned( CBasePlayer *pPlayer )
{
	// checked in the think: the player's state (in play, HUD) is complete once the spawn is over
	if ( IsHintClient( pPlayer ) )
		Queue( pPlayer );
}

void HudHint_PlayerSpawned( CBasePlayer *pPlayer )
{
	CBaseEntity *pEntity = NULL;
	while ( ( pEntity = UTIL_FindEntityByClassname( pEntity, "env_hudhint" ) ) != NULL )
	{
		if ( pEntity->pev->spawnflags & SF_HUDHINT_ON_SPAWN )
			( (CEnvHudHint *)pEntity )->PlayerSpawned( pPlayer );
	}
}
