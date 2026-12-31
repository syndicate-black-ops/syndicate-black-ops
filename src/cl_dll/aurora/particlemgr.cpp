// Aurora particle system manager (Spirit of Half-Life, "02/08/02 November235: Particle System", LRC).
//
// SBO 2.0 port of halflife-updated-spirit (LogicAndTrick, spirit-1.8-bug-fixes, 2482306) cl_dll/particlemgr.cpp and
// cl_dll/particlemsg.cpp (CHudParticle::MsgFunc_Particle). docs/AURORA.md.

#include <math.h>	// before cl_util.h (its fabs, min and max macros)
#include <string.h>
#include <stdlib.h>
#include <string>
#include <vector>
#include <algorithm>

#include "hud.h"
#include "cl_util.h"
#include "const.h"
#include "entity_state.h"
#include "cl_entity.h"
#include "triangleapi.h"
#include "parsemsg.h"
#include "particlemgr.h"
#include "particlesys.h"
#include "aurora_shared.h"
#include "aurora_editor.h"

extern vec3_t v_origin;							// view.cpp: the origin of the view being drawn
void HUD_GetEffectAngles( float *angles );		// tri.cpp: its angles

ParticleSystemManager g_ParticleSystems;

//=============================================================================
// Scripts and sprites, loaded once a map
//=============================================================================

struct AuroraScript
{
	std::string name;		// lower case
	std::string text;
	bool bFound;
	bool bBuilt;			// a system was built from it: its problems were printed
};

struct AuroraSprite
{
	std::string name;		// lower case
	HSPRITE hSprite;		// 0: not found
};

static std::vector<AuroraScript> s_Scripts;
static std::vector<AuroraSprite> s_Sprites;

static std::string Aurora_Lower( const char *sz )
{
	std::string s( sz );
	for ( size_t i = 0; i < s.size(); i++ )
	{
		if ( s[i] >= 'A' && s[i] <= 'Z' )
			s[i] = s[i] - 'A' + 'a';
		else if ( s[i] == '\\' )
			s[i] = '/';
	}
	return s;
}

static AuroraScript *Aurora_GetScript( const char *szName )
{
	const std::string name = Aurora_Lower( szName );
	for ( size_t i = 0; i < s_Scripts.size(); i++ )
	{
		if ( s_Scripts[i].name == name )
			return &s_Scripts[i];
	}

	AuroraScript script;
	script.name = name;
	script.bFound = false;
	script.bBuilt = false;

	int iLength = 0;
	byte *pFile = gEngfuncs.COM_LoadFile( (char *)name.c_str(), 5, &iLength );
	if ( pFile )
	{
		script.text.assign( (const char *)pFile, iLength );
		script.bFound = true;
		gEngfuncs.COM_FreeFile( pFile );
	}
	else
	{
		gEngfuncs.Con_DPrintf( "Aurora: particle script %s not found, the effect is not shown\n", name.c_str() );
	}

	s_Scripts.push_back( script );
	return &s_Scripts.back();
}

HSPRITE Aurora_LoadSprite( const char *szName )
{
	const std::string name = Aurora_Lower( szName );
	for ( size_t i = 0; i < s_Sprites.size(); i++ )
	{
		if ( s_Sprites[i].name == name )
			return s_Sprites[i].hSprite;
	}

	AuroraSprite sprite;
	sprite.name = name;
	sprite.hSprite = 0;

	// SPR_Load only for a file that is there
	int iLength = 0;
	byte *pFile = gEngfuncs.COM_LoadFile( (char *)name.c_str(), 5, &iLength );
	if ( pFile )
	{
		gEngfuncs.COM_FreeFile( pFile );
		if ( iLength > 0 )
			sprite.hSprite = SPR_Load( name.c_str() );
	}

	s_Sprites.push_back( sprite );
	return sprite.hSprite;
}

//=============================================================================
// ParticleSystemManager
//=============================================================================

ParticleSystemManager::ParticleSystemManager( void )
{
	m_pFirstSystem = NULL;
	m_bHasSkyPass = false;
	m_flMapTime = -1;
}

ParticleSystemManager::~ParticleSystemManager( void )
{
	ClearSystems();
}

void ParticleSystemManager::AddSystem( ParticleSystem *pNewSystem )
{
	pNewSystem->m_pNextSystem = m_pFirstSystem;
	m_pFirstSystem = pNewSystem;
}

ParticleSystem *ParticleSystemManager::FindSystem( int iId )
{
	if ( !iId )
		return NULL;	// one-shot copies have no id

	for ( ParticleSystem *pSys = m_pFirstSystem; pSys; pSys = pSys->m_pNextSystem )
	{
		if ( pSys->m_iId == iId )
			return pSys;
	}
	return NULL;
}

void ParticleSystemManager::RemoveSystem( ParticleSystem *pSystem )
{
	ParticleSystem *pLast = NULL;
	for ( ParticleSystem *pSys = m_pFirstSystem; pSys; pLast = pSys, pSys = pSys->m_pNextSystem )
	{
		if ( pSys != pSystem )
			continue;

		if ( pLast )
			pLast->m_pNextSystem = pSys->m_pNextSystem;
		else
			m_pFirstSystem = pSys->m_pNextSystem;
		delete pSys;
		return;
	}
}

int ParticleSystemManager::CountOneShots( void )
{
	int iCount = 0;
	for ( ParticleSystem *pSys = m_pFirstSystem; pSys; pSys = pSys->m_pNextSystem )
	{
		if ( pSys->m_bOneShot )
			iCount++;
	}
	return iCount;
}

ParticleSystem *ParticleSystemManager::OldestOneShot( void )
{
	ParticleSystem *pOldest = NULL;
	for ( ParticleSystem *pSys = m_pFirstSystem; pSys; pSys = pSys->m_pNextSystem )
	{
		if ( pSys->m_bOneShot && ( !pOldest || pSys->m_flStopTime < pOldest->m_flStopTime ) )
			pOldest = pSys;
	}
	return pOldest;
}

static bool Aurora_FartherFirst( const ParticleSystem *a, const ParticleSystem *b )
{
	return a->m_fViewerDist > b->m_fViewerDist;
}

// blended particles don't use the z-buffer, so the systems are drawn farthest first (Spirit had this commented
// out). The particles of one system are drawn in the order they were made.
void ParticleSystemManager::SortSystems( const Vector &vecView )
{
	static std::vector<ParticleSystem *> s_List;
	s_List.clear();

	for ( ParticleSystem *pSys = m_pFirstSystem; pSys; pSys = pSys->m_pNextSystem )
	{
		pSys->CalculateDistance( vecView );
		s_List.push_back( pSys );
	}

	if ( s_List.size() < 2 )
		return;

	std::stable_sort( s_List.begin(), s_List.end(), Aurora_FartherFirst );

	for ( size_t i = 0; i + 1 < s_List.size(); i++ )
		s_List[i]->m_pNextSystem = s_List[i + 1];
	s_List.back()->m_pNextSystem = NULL;
	m_pFirstSystem = s_List[0];
}

// SBO 2.4 env_sky: a system whose emitter (a func_particlevolume: its brush) stands in a sky room runs and shows in that room's sky pass only, every other
// one in the views of the map only. The emitter goes by the rule of the other sky entities (dlls/client.cpp
// AddToFullPack; the server doesn't send an env_particle as an entity): it is in the PVS of the sky camera, and not in
// that of the player's own view (he flies through the sky room: the system is around him). The emitter, not its
// particles: smoke that drifts out of the sky room stays in the sky. A system once seen in a sky room is the sky's until
// a view of the map sees its emitter: the other sky rooms' systems stand still, and so does this one with the sky off.
bool ParticleSystemManager::UpdateSystems( float frametime, bool bSkyPass, bool bSkyEyeInRoom )
{
	const float flNow = gEngfuncs.GetClientTime();
	bool bAnyVisible = false;

	ParticleSystem *pSystem = m_pFirstSystem;
	ParticleSystem *pLast = NULL;

	while ( pSystem )
	{
		bool bRun = true, bShown = true;
		if ( bSkyPass )
		{
			if ( bSkyEyeInRoom )
				pSystem->m_bInSkyPass = ( pSystem->m_flMapTime < 0 || pSystem->m_flMapTime != m_flMapTime )
					&& pSystem->EmitterInPVS();
			bRun = pSystem->m_bInSkyPass;
			if ( bRun )
			{
				pSystem->m_bSky = true;
				pSystem->m_flSkyTime = flNow;
			}
		}
		else if ( m_bHasSkyPass )
		{
			if ( pSystem->EmitterInPVS() )
			{
				pSystem->m_flMapTime = flNow;
				pSystem->m_bSky = false;
			}
			bShown = !pSystem->m_bSky;
			bRun = bShown || pSystem->m_flSkyTime != flNow;	// it ran in this frame's sky pass
		}

		if ( !bRun )
			pSystem->m_bVisible = false;

		if ( !bRun || pSystem->UpdateSystem( frametime, bShown ) )
		{
			bAnyVisible = bAnyVisible || pSystem->m_bVisible;
			pLast = pSystem;
			pSystem = pSystem->m_pNextSystem;
		}
		else // delete this system (a one-shot copy that is done)
		{
			ParticleSystem *pNext = pSystem->m_pNextSystem;
			if ( pLast )
				pLast->m_pNextSystem = pNext;
			else
				m_pFirstSystem = pNext;
			delete pSystem;
			pSystem = pNext;
		}
	}

	if ( !bSkyPass )
		m_flMapTime = flNow;
	return bAnyVisible;
}

void ParticleSystemManager::DrawSystems( const Vector &vecView, const Vector &forward, const Vector &right, const Vector &up )
{
	gEngfuncs.pTriAPI->CullFace( TRI_NONE );

	for ( ParticleSystem *pSystem = m_pFirstSystem; pSystem; pSystem = pSystem->m_pNextSystem )
		pSystem->DrawSystem( vecView, forward, right, up );

	gEngfuncs.pTriAPI->RenderMode( kRenderNormal );
	gEngfuncs.pTriAPI->CullFace( TRI_FRONT );
}

void ParticleSystemManager::ClearSystems( void )
{
	ParticleSystem *pSystem = m_pFirstSystem;

	while ( pSystem )
	{
		ParticleSystem *pTemp = pSystem->m_pNextSystem;
		delete pSystem;
		pSystem = pTemp;
	}

	m_pFirstSystem = NULL;
}

//=============================================================================
// The "Aurora" message (aurora_shared.h)
//=============================================================================

// a script path the client will open: relative, inside the game directory
static bool Aurora_ValidScript( const char *sz )
{
	if ( !sz[0] || strlen( sz ) >= AURORA_MAX_SCRIPT )
		return false;
	if ( sz[0] == '/' || sz[0] == '\\' || strchr( sz, ':' ) || strstr( sz, ".." ) )
		return false;
	return true;
}

static ParticleSystem *Aurora_Build( int iId, const char *szScript )
{
	AuroraScript *pScript = Aurora_GetScript( szScript );

	g_bAuroraQuiet = pScript->bBuilt;
	ParticleSystem *pSystem = new ParticleSystem( iId, szScript, pScript->bFound ? pScript->text.c_str() : NULL );
	g_bAuroraQuiet = false;
	pScript->bBuilt = true;

	return pSystem;
}

static int __MsgFunc_Aurora( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );

	const int iFlags = READ_BYTE();
	const int iId = READ_SHORT();

	if ( iFlags & AURORA_MSG_REMOVE )
	{
		ParticleSystem *pSystem = g_ParticleSystems.FindSystem( iId );
		if ( pSystem )
			g_ParticleSystems.RemoveSystem( pSystem );
		return 1;
	}

	AuroraPlacement placement;
	placement.origin.x = READ_FLOAT();
	placement.origin.y = READ_FLOAT();
	placement.origin.z = READ_FLOAT();
	placement.angles.x = READ_COORD();
	placement.angles.y = READ_COORD();
	placement.angles.z = READ_COORD();
	placement.iTarget = 0;
	placement.iAttachment = -1;

	if ( iFlags & AURORA_MSG_FOLLOW )
	{
		placement.iTarget = READ_SHORT();
		placement.iAttachment = READ_CHAR();
		if ( placement.iTarget < 0 )
			placement.iTarget = 0;
	}

	int iVolumeModel = 0;
	float flDensity = 1;
	if ( iFlags & AURORA_MSG_VOLUME )
	{
		iVolumeModel = READ_SHORT();
		flDensity = READ_SHORT() / AURORA_DENSITY_UNIT;
		if ( iVolumeModel <= 0 )
			return 1;
		flDensity = flDensity < AURORA_DENSITY_MIN ? AURORA_DENSITY_MIN : ( flDensity > AURORA_DENSITY_MAX ? AURORA_DENSITY_MAX : flDensity );
	}

	const char *szScript = READ_STRING();
	if ( !Aurora_ValidScript( szScript ) )
		return 1;

	const bool bOn = ( iFlags & AURORA_MSG_ON ) != 0;

	if ( iFlags & AURORA_MSG_ONESHOT )
	{
		if ( g_ParticleSystems.CountOneShots() >= AURORA_MAX_ONESHOTS )
			g_ParticleSystems.RemoveSystem( g_ParticleSystems.OldestOneShot() );

		ParticleSystem *pSystem = Aurora_Build( 0, szScript );
		pSystem->SetPlacement( placement );
		pSystem->StartOneShot( gEngfuncs.GetClientTime() );
		g_ParticleSystems.AddSystem( pSystem );
		return 1;
	}

	if ( !iId )
		return 1;

	// a system the client has already (the server sends them again on a demo start or "fullupdate", and on every
	// switch): the same script, in the same brush, keeps its particles
	ParticleSystem *pSystem = g_ParticleSystems.FindSystem( iId );
	if ( pSystem && ( stricmp( pSystem->m_szFile, szScript ) || pSystem->VolumeModel() != iVolumeModel ) )
	{
		g_ParticleSystems.RemoveSystem( pSystem );
		pSystem = NULL;
	}

	if ( !pSystem )
	{
		pSystem = Aurora_Build( iId, szScript );
		g_ParticleSystems.AddSystem( pSystem );
	}

	if ( iVolumeModel )
		pSystem->SetVolume( iVolumeModel, flDensity );
	pSystem->SetPlacement( placement );
	pSystem->SetOn( bOn );

	return 1;
}

//=============================================================================
// Hooks
//=============================================================================

void Aurora_Init( void )
{
	gEngfuncs.pfnHookUserMsg( "Aurora", __MsgFunc_Aurora );
}

void Aurora_VidInit( void )
{
	g_ParticleSystems.ClearSystems();
	g_ParticleSystems.m_bHasSkyPass = false;
	s_Scripts.clear();
	s_Sprites.clear();
}

void Aurora_Reset( void )
{
	g_ParticleSystems.ClearSystems();
}

// the time since the last call with this clock
static float Aurora_FrameTime( float &flLastTime )
{
	const float flTime = gEngfuncs.GetClientTime();
	const float flFrameTime = flTime - flLastTime;
	flLastTime = flTime;

	// the clock went back (new map, demo) or stood (paused, a second view in one frame): no step; a long frame is one
	// tenth of a second
	if ( flFrameTime < 0 )
		return 0;
	return flFrameTime > 0.1f ? 0.1f : flFrameTime;
}

void Aurora_DrawSkyFrame( const float *eye, bool bEyeInRoom )
{
	static float s_flLastTime = 0;
	const float flFrameTime = Aurora_FrameTime( s_flLastTime );

	g_ParticleSystems.m_bHasSkyPass = true;

	if ( !g_ParticleSystems.m_pFirstSystem || !gEngfuncs.pTriAPI->BoxInPVS )
		return;

	if ( !g_ParticleSystems.UpdateSystems( flFrameTime, true, bEyeInRoom ) )
		return;

	// the sky pass is drawn with its view's angles
	Vector vecAngles, forward, right, up;
	HUD_GetEffectAngles( vecAngles );
	AngleVectors( vecAngles, forward, right, up );
	const Vector vecView( eye[0], eye[1], eye[2] );

	g_ParticleSystems.SortSystems( vecView );
	g_ParticleSystems.DrawSystems( vecView, forward, right, up );
}

// A camera's view comes before the player's, which moves the systems: they are drawn where they are. One that he did not
// see at the last frame stood still there and moves on here.
void Aurora_DrawCameraView( void )
{
	if ( !g_ParticleSystems.m_pFirstSystem || !HUD_IsHardware() )
		return;

	Vector vecAngles, forward, right, up;
	HUD_GetEffectAngles( vecAngles );
	AngleVectors( vecAngles, forward, right, up );
	const Vector vecView = v_origin;
	const float flNow = gEngfuncs.GetClientTime();

	static std::vector<ParticleSystem *> s_List;	// the systems' own order is that of the player's view
	s_List.clear();
	for ( ParticleSystem *pSys = g_ParticleSystems.m_pFirstSystem; pSys; pSys = pSys->m_pNextSystem )
	{
		if ( pSys->m_bSky )
			continue;	// in a sky room
		const bool bVisible = pSys->m_bVisible;
		if ( bVisible || pSys->m_bOneShot )
		{
			pSys->m_bVisible = pSys->IsInPVS();
		}
		else
		{
			const float flStep = flNow - pSys->m_flCameraTime;
			pSys->UpdateSystem( flStep < 0 || flStep > 0.1f ? 0.1f : flStep, true );
			pSys->m_flCameraTime = flNow;
		}
		if ( pSys->m_bVisible )
		{
			pSys->CalculateDistance( vecView );
			s_List.push_back( pSys );
		}
		pSys->m_bVisible = bVisible;
	}
	std::stable_sort( s_List.begin(), s_List.end(), Aurora_FartherFirst );

	gEngfuncs.pTriAPI->CullFace( TRI_NONE );
	for ( ParticleSystem *pSys : s_List )
	{
		const bool bVisible = pSys->m_bVisible;
		pSys->m_bVisible = true;
		pSys->DrawSystem( vecView, forward, right, up );
		pSys->m_bVisible = bVisible;
	}
	gEngfuncs.pTriAPI->RenderMode( kRenderNormal );
	gEngfuncs.pTriAPI->CullFace( TRI_FRONT );
}

void Aurora_DrawFrame( void )
{
	static float s_flLastTime = 0;
	const float flFrameTime = Aurora_FrameTime( s_flLastTime );

	AuroraEditor_Frame();	// the particle editor's preview (built and placed here: the view is known)

	if ( !g_ParticleSystems.m_pFirstSystem )
		return;

	// the software renderer: not drawn (as the weather); the systems wait
	if ( !HUD_IsHardware() )
		return;

	Vector vecAngles, forward, right, up;
	HUD_GetEffectAngles( vecAngles );
	AngleVectors( vecAngles, forward, right, up );
	const Vector vecView = v_origin;

	g_ParticleSystems.UpdateSystems( flFrameTime );
	g_ParticleSystems.SortSystems( vecView );
	g_ParticleSystems.DrawSystems( vecView, forward, right, up );
}
