//=========================================================
// SBO 2.0: per-client queued senders (client_sendqueue.h)
//=========================================================

#include	"extdll.h"
#include	"util.h"
#include	"cbase.h"
#include	"player.h"
#include	"client_sendqueue.h"

extern DLL_GLOBAL ULONG		g_ulFrameCount;

struct sendqueue_sender_t
{
	SENDQUEUE_FN	pfn;	// NULL: no sender with this id
	int				start;
	float			delay;
	float			interval;
	int				bytes;
};

// zero before any static constructor runs, so the registration order doesn't matter
static sendqueue_sender_t s_Senders[ SENDQUEUE_MAX ];

SendQueue_Sender::SendQueue_Sender( int id, SENDQUEUE_FN pfn, int iStart, float flDelay, float flInterval, int iBytes )
{
	if ( id < 0 || id >= SENDQUEUE_MAX )
		return;

	s_Senders[id].pfn = pfn;
	s_Senders[id].start = iStart;
	s_Senders[id].delay = flDelay;
	s_Senders[id].interval = flInterval;
	s_Senders[id].bytes = iBytes;
}

void SendQueue_Start( CBasePlayer *pPlayer, int id )
{
	if ( id < 0 || id >= SENDQUEUE_MAX || !s_Senders[id].pfn )
		return;

	sendqueue_state_t *q = &pPlayer->m_SendQueue[id];
	q->sending = TRUE;
	q->cursor = s_Senders[id].start;
	q->nextSend = gpGlobals->time + s_Senders[id].delay;
}

void SendQueue_StartAll( CBasePlayer *pPlayer )
{
	for ( int id = 0; id < SENDQUEUE_MAX; id++ )
		SendQueue_Start( pPlayer, id );
}

void SendQueue_Run( CBasePlayer *pPlayer )
{
	for ( int id = 0; id < SENDQUEUE_MAX; id++ )
	{
		sendqueue_state_t *q = &pPlayer->m_SendQueue[id];
		if ( !q->sending || gpGlobals->time < q->nextSend )
			continue;
		// One round a server frame: this runs with each of a player's moves, and gpGlobals->time is then the player's.
		// After a pause (lag, a slow frame) several moves come in one frame, and their time goes on faster than the
		// client's channel is emptied.
		if ( q->frame == g_ulFrameCount )
			continue;
		q->frame = g_ulFrameCount;

		if ( !s_Senders[id].pfn || ( pPlayer->pev->flags & FL_FAKECLIENT ) )
		{
			q->sending = FALSE;
			continue;
		}

		int iBudget = s_Senders[id].bytes;
		q->nextSend = gpGlobals->time + s_Senders[id].interval;	// before the call: a sender may set its own (env_static)
		if ( s_Senders[id].pfn( pPlayer, q->cursor, iBudget ) )
			q->sending = FALSE;
	}
}
