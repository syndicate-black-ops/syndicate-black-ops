//=========================================================
// SBO 2.4.2: who is typing in the chat (chat_typing.cpp)
//=========================================================

#ifndef CHAT_TYPING_H
#define CHAT_TYPING_H

void ChatTyping_ClientCommand( edict_t *pEntity );	// "typing 1" / "typing 0"
void ChatTyping_Clear( edict_t *pEntity );			// the player sent his line or left
void ChatTyping_ClientInit( edict_t *pEntity );		// the state for a client that enters the game
void ChatTyping_StartFrame( void );
void ChatTyping_ServerDeactivate( void );

#endif // CHAT_TYPING_H
