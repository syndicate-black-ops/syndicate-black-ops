//========= SBO VGUI2: env_hudhint key hints =========//
//
// Purpose: SBO side of the env_hudhint key hints (hud_hint.cpp): the state of the local player it asks for. Its own
//          file, so the hints don't touch the other bridge files.
//
// SBO world: compiled with SBO's client include paths (SDK 2.3) + sbo_compat.h. No Source SDK headers.
//=================================================================//

#include "hud.h"
#include "cl_util.h"


namespace sbo
{
// Alive and not observing (spectator modes, the dead player's chase camera): the server shows hints only to players
// in play
bool IsLocalPlayerInPlay()
{
	return !g_iUser1 && gHUD.m_Health.m_iHealth > 0;
}
} // namespace sbo
