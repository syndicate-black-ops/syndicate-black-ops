//=========================================================
// SBO: max_round - sets the number of rounds of a map
//=========================================================

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "gamerules.h"

int g_iMapRoundLimit;
int RoundLimit;

class CMaxround : public CBaseEntity
{
public:
	void Spawn( void );
	void KeyValue( KeyValueData *pkvd );

private:
	void SetLimit( void );

	int m_iRounds;	// nbmaxround; 0: left out
};

LINK_ENTITY_TO_CLASS( max_round, CMaxround );

// SBO 2.0: 1 and 2 are used as written (1.38: <= 2 gave 5)
void CMaxround::SetLimit( void )
{
	g_iMapRoundLimit = ( m_iRounds > 0 ) ? m_iRounds : 5;
}

void CMaxround::Spawn( void )
{
	pev->solid = SOLID_NOT;
	RoundLimit = 1;
	SetLimit();	// SBO 2.0: 5 without the key too (1.38: the last map's limit, or 0 on the server's first map)
}

void CMaxround::KeyValue( KeyValueData *pkvd )
{
	if ( FStrEq( pkvd->szKeyName, "nbmaxround" ) )
	{
		m_iRounds = atoi( pkvd->szValue );
		SetLimit();
		pkvd->fHandled = TRUE;
	}
}
