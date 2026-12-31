//=========================================================
// SBO 2.4.2: who is typing in the chat. The clients show it under the chat's input line (cl_dll/vgui2/hud_chat.cpp).
//
// A client says "typing 1" when its input line has text that doesn't start with '/', again on a key press at least
// 4 seconds later, and "typing 0" when the line is emptied, sent or closed. Only that is sent, never the text.
// "Typing" (long: bit n - 1 = player n is typing) goes to everybody when the state changed, at most four times a second
// however many players type. The whole state and not one player's change: commands sent in a loop make no more
// messages, and each message puts right whatever a client has.
// A client says nothing until it got a first "Typing" on this server, so an older server never sees the command:
// ChatTyping_ClientInit sends the state to every client that enters the game, also when nobody types.
//=========================================================

#include	"extdll.h"
#include	"util.h"
#include	"cbase.h"
#include	"chat_typing.h"

#define TYPING_MAX_PLAYERS		32
#define TYPING_TIMEOUT			8.0f	// after the last "typing 1": a lost connection, or text left standing in the line
#define TYPING_SEND_INTERVAL	0.25f

extern int gmsgTyping;

static unsigned int s_iTyping = 0;		// now
static unsigned int s_iTypingSent = 0;	// what the clients have
static float s_flTypingEnd[ TYPING_MAX_PLAYERS + 1 ];
static float s_flNextSend = 0;

static unsigned int ChatTyping_Bit( edict_t *pEntity )
{
	const int i = ENTINDEX( pEntity );
	return i >= 1 && i <= TYPING_MAX_PLAYERS ? 1u << ( i - 1 ) : 0;
}

void ChatTyping_ClientCommand( edict_t *pEntity )
{
	const unsigned int iBit = ChatTyping_Bit( pEntity );

	if ( !iBit || !atoi( CMD_ARGV( 1 ) ) )
	{
		s_iTyping &= ~iBit;
		return;
	}

	s_iTyping |= iBit;
	s_flTypingEnd[ ENTINDEX( pEntity ) ] = gpGlobals->time + TYPING_TIMEOUT;
}

void ChatTyping_Clear( edict_t *pEntity )
{
	s_iTyping &= ~ChatTyping_Bit( pEntity );
}

// what the others have, not the newest state: a change that is taken back before the next message is never sent
void ChatTyping_ClientInit( edict_t *pEntity )
{
	MESSAGE_BEGIN( MSG_ONE, gmsgTyping, NULL, pEntity );
		WRITE_LONG( (int)s_iTypingSent );
	MESSAGE_END();
}

void ChatTyping_StartFrame( void )
{
	if ( s_iTyping )
	{
		for ( int i = 1; i <= TYPING_MAX_PLAYERS; i++ )
		{
			if ( gpGlobals->time >= s_flTypingEnd[ i ] )
				s_iTyping &= ~( 1u << ( i - 1 ) );
		}
	}

	if ( s_iTyping == s_iTypingSent || gpGlobals->time < s_flNextSend )
		return;

	s_iTypingSent = s_iTyping;
	s_flNextSend = gpGlobals->time + TYPING_SEND_INTERVAL;

	MESSAGE_BEGIN( MSG_ALL, gmsgTyping );
		WRITE_LONG( (int)s_iTypingSent );
	MESSAGE_END();
}

// the next map starts with nobody typing and its own clock
void ChatTyping_ServerDeactivate( void )
{
	s_iTyping = s_iTypingSent = 0;
	s_flNextSend = 0;
}
