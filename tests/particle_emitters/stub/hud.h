// Stub engine for tests/particle_emitters (the real hud.h is not used): only what cl_dll/particules.cpp calls.
#ifndef PE_STUB_HUD_H
#define PE_STUB_HUD_H
#include <string.h>
#include "util_vector.h"
typedef vec_t vec4_t[4];
typedef int qboolean;
typedef int HSPRITE;
#include "const.h"
#include "triangleapi.h"
#include "particules.h"

struct pe_stub_enginefuncs_t
{
	triangleapi_t *pTriAPI;
	float ( *pfnRandomFloat )( float flLow, float flHigh );
	const struct model_s *( *GetSpritePointer )( HSPRITE hSprite );
};
extern pe_stub_enginefuncs_t gEngfuncs;

struct pe_stub_hud_t
{
	float m_flTime;
};
extern pe_stub_hud_t gHUD;

HSPRITE SPR_Load( const char *name );
int SPR_Frames( HSPRITE hPic );
#endif
