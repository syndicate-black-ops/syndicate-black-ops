//
// particules.cpp
//
// SBO: particle emitters (flames, smoke) drawn with the triangle API
// (1.38's rain/snow emitter CFallingPart was replaced by the CS 1.6 weather, environment.cpp)
//

#include "hud.h"
#include "cl_util.h"
#include "const.h"
#include "entity_state.h"
#include "cl_entity.h"
#include "triangleapi.h"
#include "usercmd.h"
#include "pm_defs.h"

#include <stdlib.h>

void HUD_GetEffectAngles( float *angles );	// tri.cpp

#include "mirror.h"	// SBO 2.0: env_mirror

// SBO 2.0: env_mirror: one particle's quad (the same corners as the Render loops) with every corner reflected in
// the mirror: drawn behind it, mirror-inverted (mirror.cpp "Effects the client draws itself")
static void DrawMirroredQuad( const Particule &p, const Vector &right, const Vector &up, const sbo_mirror_t *pMirror )
{
	static const float s_Corner[4][4] = { { 1, -1, 0, 0 }, { 1, 1, 0, 1 }, { -1, 1, 1, 1 }, { -1, -1, 1, 0 } };	// up, right, s, t
	Vector point, mirrored;

	gEngfuncs.pTriAPI->RenderMode( kRenderTransAdd );
	gEngfuncs.pTriAPI->Begin( TRI_QUADS );
	gEngfuncs.pTriAPI->Color4f( p.r, p.g, p.b, 1.0 );

	for ( int k = 0; k < 4; k++ )
	{
		gEngfuncs.pTriAPI->Brightness( p.alpha );
		gEngfuncs.pTriAPI->TexCoord2f( s_Corner[k][2], s_Corner[k][3] );
		VectorMA( p.origin, s_Corner[k][0] * p.size, up, point );
		VectorMA( point, s_Corner[k][1] * p.size, right, point );
		Mirror_ReflectPoint( pMirror, point, mirrored );
		gEngfuncs.pTriAPI->Vertex3fv( mirrored );
	}

	gEngfuncs.pTriAPI->End();
	gEngfuncs.pTriAPI->RenderMode( kRenderNormal );
}

//=============================================================================
// CParticulesEmetteur (flames)
//=============================================================================

bool CParticulesEmetteur::SetEmetteur( int iNumParticules, int iHeight, Vector vecOrigin, float flSpeed, int iLife, int iSpread, float r, float g, float b, float a, int bActive )
{
	// the count is the server's (FlammePos short, a map key value): a negative one threw bad_array_new_length, the
	// client terminated. A life of 0 (iHauteur 0 or not set) is a division by zero below: such an emitter, whose
	// particles would end as soon as they start, gets none
	if ( iNumParticules < 0 || iLife == 0 )
		iNumParticules = 0;

	m_iNumParticules = iNumParticules;
	m_iHeight = iHeight;
	m_vecOrigin = vecOrigin;
	m_flSpeed = flSpeed;
	m_iLife = iLife;
	m_iSpread = iSpread;
	m_flR = r;
	m_flG = g;
	m_flB = b;
	m_flA = a;
	VectorClear( m_vecVelocity );

	m_flR = m_flR / 255;
	m_flG = m_flG / 255;
	m_flB = m_flB / 255;
	m_flA = m_flA / 100;

	if ( bActive )
		m_bActive = true;
	else
		m_bActive = false;

	m_pParticules = new Particule[iNumParticules];

	for ( int i = 0; i < iNumParticules; i++ )
	{
		m_pParticules[i].active = true;
		m_pParticules[i].origin.x = gEngfuncs.pfnRandomFloat( -iSpread, iSpread ) + vecOrigin.x;
		m_pParticules[i].origin.y = gEngfuncs.pfnRandomFloat( -iSpread, iSpread ) + vecOrigin.y;
		m_pParticules[i].origin.z = m_iHeight / 2 + vecOrigin.z;
		m_pParticules[i].age = 0;
		m_pParticules[i].speed = gEngfuncs.pfnRandomFloat( -6, 8 ) + m_flSpeed;
		m_pParticules[i].r = m_flR;
		m_pParticules[i].g = m_flG;
		m_pParticules[i].b = m_flB;
		m_pParticules[i].size = iHeight;
		m_pParticules[i].alpha = m_flA;
		m_pParticules[i].active = true;
	}

	m_flStepTime = 0;
	m_hSprite = SPR_Load( "sprites/p_beam.spr" );
	m_pNext = NULL;

	return true;
}

void CParticulesEmetteur::Render( double flTime )
{
	double time = flTime;
	Vector point, forward, right, up, angles;
	int i;

	HUD_GetEffectAngles( angles );	// SBO 2.0: the view being drawn (tri.cpp)
	AngleVectors( angles, forward, right, up );

	if ( !gEngfuncs.pTriAPI->SpriteTexture( (struct model_s *)gEngfuncs.GetSpritePointer( m_hSprite ), 1 ) )
		return;

	for ( i = 0; i < m_iNumParticules; i++ )
	{
		if ( m_pParticules[i].active )
		{
			gEngfuncs.pTriAPI->RenderMode( kRenderTransAdd );
			gEngfuncs.pTriAPI->CullFace( TRI_FRONT );
			gEngfuncs.pTriAPI->Begin( TRI_QUADS );
			gEngfuncs.pTriAPI->Color4f( m_pParticules[i].r, m_pParticules[i].g, m_pParticules[i].b, 1.0 );

			gEngfuncs.pTriAPI->Brightness( m_pParticules[i].alpha );
			gEngfuncs.pTriAPI->TexCoord2f( 0, 0 );
			VectorMA( m_pParticules[i].origin, m_pParticules[i].size, up, point );
			VectorMA( point, -m_pParticules[i].size, right, point );
			gEngfuncs.pTriAPI->Vertex3fv( point );

			gEngfuncs.pTriAPI->Brightness( m_pParticules[i].alpha );
			gEngfuncs.pTriAPI->TexCoord2f( 0, 1 );
			VectorMA( m_pParticules[i].origin, m_pParticules[i].size, up, point );
			VectorMA( point, m_pParticules[i].size, right, point );
			gEngfuncs.pTriAPI->Vertex3fv( point );

			gEngfuncs.pTriAPI->Brightness( m_pParticules[i].alpha );
			gEngfuncs.pTriAPI->TexCoord2f( 1, 1 );
			VectorMA( m_pParticules[i].origin, -m_pParticules[i].size, up, point );
			VectorMA( point, m_pParticules[i].size, right, point );
			gEngfuncs.pTriAPI->Vertex3fv( point );

			gEngfuncs.pTriAPI->Brightness( m_pParticules[i].alpha );
			gEngfuncs.pTriAPI->TexCoord2f( 1, 0 );
			VectorMA( m_pParticules[i].origin, -m_pParticules[i].size, up, point );
			VectorMA( point, -m_pParticules[i].size, right, point );
			gEngfuncs.pTriAPI->Vertex3fv( point );

			gEngfuncs.pTriAPI->End();
			gEngfuncs.pTriAPI->RenderMode( kRenderNormal );
		}
	}

	// SBO 2.0: env_mirror: the particles near a mirror once more, reflected
	int list[MIRROR_EFFECT_MAX];
	int nMirrors = Mirror_EffectMirrors( list );
	for ( int k = 0; k < nMirrors; k++ )
	{
		const sbo_mirror_t *pMirror = Mirror_Get( list[k] );
		Mirror_EffectBegin( pMirror );
		for ( i = 0; i < m_iNumParticules; i++ )
		{
			if ( m_pParticules[i].active && Mirror_Reflects( pMirror, m_pParticules[i].origin, Mirror_EffectViewOrigin() ) )
				DrawMirroredQuad( m_pParticules[i], right, up, pMirror );
		}
		Mirror_EffectEnd();
	}
	gEngfuncs.pTriAPI->CullFace( TRI_FRONT );
}

void CParticulesEmetteur::InitializeParts( int iParticule )
{
	m_pParticules[iParticule].origin.x = gEngfuncs.pfnRandomFloat( -m_iSpread, m_iSpread ) + m_vecOrigin.x;
	m_pParticules[iParticule].origin.y = gEngfuncs.pfnRandomFloat( -m_iSpread, m_iSpread ) + m_vecOrigin.y;
	m_pParticules[iParticule].origin.z = m_iHeight / 2 + m_vecOrigin.z;
	m_pParticules[iParticule].speed = m_flSpeed;
	m_pParticules[iParticule].age = 0;
	m_pParticules[iParticule].r = m_flR;
	m_pParticules[iParticule].g = m_flG;
	m_pParticules[iParticule].b = m_flB;
	m_pParticules[iParticule].size = m_iHeight;
	m_pParticules[iParticule].alpha = m_flA;

	if ( !m_bActive )
		m_pParticules[iParticule].active = false;
}

void CParticulesEmetteur::ChangeState( void )
{
	if ( m_bActive )
		m_bActive = false;
	else
		m_bActive = true;
}

/*
=================
CParticulesEmetteur::EvolueParticules

SBO 2.3: as CSmokeEmit::UpdateMouvementPhysics: 1.38 aged the flames once per drawn frame (StepParticules: the int
age grew by the truncated frame time * 90 plus a random -40..75 per frame), so they burned out faster the higher
the frame rate. The update runs in fixed 1/72 s steps of that code (GoldSrc's old fps_max default): the 72 fps look
at every frame rate.
=================
*/
#define FLAME_STEP_TIME		( 1.0 / 72.0 )
#define FLAME_MAX_CATCHUP	0.25	// at most this much frame time stepped at once (a hitch, the overview)

void CParticulesEmetteur::EvolueParticules( double flTime )
{
	if ( flTime > 0 )
		m_flStepTime += flTime;
	if ( m_flStepTime > FLAME_MAX_CATCHUP )
		m_flStepTime = FLAME_MAX_CATCHUP;

	while ( m_flStepTime >= FLAME_STEP_TIME )
	{
		m_flStepTime -= FLAME_STEP_TIME;
		StepParticules( FLAME_STEP_TIME );
	}
}

void CParticulesEmetteur::StepParticules( double flTime )
{
	int i;

	for ( i = 0; i < m_iNumParticules; i++ )
	{
		if ( m_pParticules[i].active )
		{
			m_pParticules[i].origin.z += m_pParticules[i].speed * flTime;
			m_pParticules[i].age += flTime * 90 + (int)gEngfuncs.pfnRandomFloat( -40, 75 );

			m_pParticules[i].size = m_iHeight - ( m_iHeight * m_pParticules[i].age ) / m_iLife;
			if ( m_pParticules[i].size <= m_iHeight / 2 )
				m_pParticules[i].size = m_iHeight / 2;
			if ( m_pParticules[i].size >= m_iHeight )
				m_pParticules[i].size = m_iHeight;

			m_pParticules[i].alpha = m_flA - ( m_pParticules[i].age * m_flA ) / m_iLife;
			if ( m_pParticules[i].alpha <= 0 )
				m_pParticules[i].alpha = 0;
			if ( m_pParticules[i].alpha >= m_flA )
				m_pParticules[i].alpha = m_flA;
		}
		else if ( m_bActive )
		{
			m_pParticules[i].active = true;
		}

		if ( m_pParticules[i].age >= m_iLife )
			InitializeParts( i );
	}
}

CParticulesEmetteur::~CParticulesEmetteur()
{
	if ( m_pParticules )
		delete[] m_pParticules;	// allocated with new[]
	if ( m_pNext )
		delete m_pNext;
}

//=============================================================================
// CSmokeEmit (smoke)
//=============================================================================

bool CSmokeEmit::SetEmetteur( int iNumParticules, int iHeight, Vector vecOrigin, float flSpeed, int iLife, int iParam8, int iParam9, int iParam10, int iParam11, int iParam12, int iParam13, int iParam14, int iParam15, int iParam16, int iParam17, int bActive )
{
	if ( iNumParticules < 0 || iLife == 0 )	// as CParticulesEmetteur::SetEmetteur (FumeePos shorts)
		iNumParticules = 0;

	m_iNumParticules = iNumParticules;
	m_iHeight = iHeight;
	m_vecOrigin = vecOrigin;
	m_flSpeed = flSpeed;
	m_iLife = iLife;
	m_iParam8 = iParam8;
	VectorClear( m_vecVelocity );
	m_iR = iParam9;
	m_iG = iParam10;
	m_iB = iParam11;
	m_iParam12 = iParam12;
	m_iParam13 = iParam13;
	m_iParam14 = iParam14;
	m_flWindX = iParam15;
	m_flWindX = m_flWindX / 10;
	m_flWindY = iParam16;
	m_flWindY = m_flWindY / 10;
	m_flAlpha = iParam17;
	m_flAlpha = m_flAlpha / 100;

	if ( bActive )
		m_bActive = true;
	else
		m_bActive = false;

	m_pParticules = new Particule[iNumParticules];

	if ( iParam14 )
		m_iSpread = 1;
	else
		m_iSpread = 0;

	iParam9 = iParam9 / 255;
	iParam10 = iParam10 / 255;
	iParam11 = iParam11 / 255;

	for ( int i = 0; i < iNumParticules; i++ )
	{
		m_pParticules[i].active = false;
		m_pParticules[i].origin.x = gEngfuncs.pfnRandomFloat( -m_iSpread, m_iSpread ) + vecOrigin.x;
		m_pParticules[i].origin.y = gEngfuncs.pfnRandomFloat( -m_iSpread, m_iSpread ) + vecOrigin.y;
		m_pParticules[i].origin.z = m_iHeight / 2 + vecOrigin.z;
		m_pParticules[i].age = 0;
		m_pParticules[i].speed = gEngfuncs.pfnRandomFloat( -8, 8 ) + m_flSpeed;
		m_pParticules[i].r = iParam9;
		m_pParticules[i].g = iParam10;
		m_pParticules[i].b = iParam11;
		m_pParticules[i].size = iHeight;
		m_pParticules[i].alpha = m_flAlpha;
		m_pParticules[i].wind = 1;
	}

	m_flLastEmit = gHUD.m_flTime;
	m_flSimTime = gHUD.m_flTime;
	m_flStepTime = 0;
	m_hSprite = SPR_Load( "sprites/ballsmoke.spr" );
	m_pNext = NULL;

	return true;
}

void CSmokeEmit::Render( double flTime )
{
	double time = flTime;
	Vector point, forward, right, up, angles;
	int i;

	HUD_GetEffectAngles( angles );	// SBO 2.0: the view being drawn (tri.cpp)
	AngleVectors( angles, forward, right, up );

	for ( i = 0; i < m_iNumParticules; i++ )
	{
		m_iFrame = ( SPR_Frames( m_hSprite ) * m_pParticules[i].age ) / m_iLife;
		if ( m_iFrame > SPR_Frames( m_hSprite ) )
			m_iFrame = SPR_Frames( m_hSprite ) - 5;

		if ( !gEngfuncs.pTriAPI->SpriteTexture( (struct model_s *)gEngfuncs.GetSpritePointer( m_hSprite ), m_iFrame ) )
			return;

		if ( m_pParticules[i].active )
		{
			gEngfuncs.pTriAPI->RenderMode( kRenderTransAdd );
			gEngfuncs.pTriAPI->CullFace( TRI_FRONT );
			gEngfuncs.pTriAPI->Begin( TRI_QUADS );
			gEngfuncs.pTriAPI->Color4f( m_pParticules[i].r, m_pParticules[i].g, m_pParticules[i].b, 1.0 );

			gEngfuncs.pTriAPI->Brightness( m_pParticules[i].alpha );
			gEngfuncs.pTriAPI->TexCoord2f( 0, 0 );
			VectorMA( m_pParticules[i].origin, m_pParticules[i].size, up, point );
			VectorMA( point, -m_pParticules[i].size, right, point );
			gEngfuncs.pTriAPI->Vertex3fv( point );

			gEngfuncs.pTriAPI->Brightness( m_pParticules[i].alpha );
			gEngfuncs.pTriAPI->TexCoord2f( 0, 1 );
			VectorMA( m_pParticules[i].origin, m_pParticules[i].size, up, point );
			VectorMA( point, m_pParticules[i].size, right, point );
			gEngfuncs.pTriAPI->Vertex3fv( point );

			gEngfuncs.pTriAPI->Brightness( m_pParticules[i].alpha );
			gEngfuncs.pTriAPI->TexCoord2f( 1, 1 );
			VectorMA( m_pParticules[i].origin, -m_pParticules[i].size, up, point );
			VectorMA( point, m_pParticules[i].size, right, point );
			gEngfuncs.pTriAPI->Vertex3fv( point );

			gEngfuncs.pTriAPI->Brightness( m_pParticules[i].alpha );
			gEngfuncs.pTriAPI->TexCoord2f( 1, 0 );
			VectorMA( m_pParticules[i].origin, -m_pParticules[i].size, up, point );
			VectorMA( point, -m_pParticules[i].size, right, point );
			gEngfuncs.pTriAPI->Vertex3fv( point );

			gEngfuncs.pTriAPI->End();
			gEngfuncs.pTriAPI->RenderMode( kRenderNormal );
		}
	}

	// SBO 2.0: env_mirror: the particles near a mirror once more, reflected
	int list[MIRROR_EFFECT_MAX];
	int nMirrors = Mirror_EffectMirrors( list );
	for ( int k = 0; k < nMirrors; k++ )
	{
		const sbo_mirror_t *pMirror = Mirror_Get( list[k] );
		Mirror_EffectBegin( pMirror );
		for ( i = 0; i < m_iNumParticules; i++ )
		{
			if ( !m_pParticules[i].active || !Mirror_Reflects( pMirror, m_pParticules[i].origin, Mirror_EffectViewOrigin() ) )
				continue;

			int iFrame = ( SPR_Frames( m_hSprite ) * m_pParticules[i].age ) / m_iLife;
			if ( iFrame > SPR_Frames( m_hSprite ) )
				iFrame = SPR_Frames( m_hSprite ) - 5;
			if ( !gEngfuncs.pTriAPI->SpriteTexture( (struct model_s *)gEngfuncs.GetSpritePointer( m_hSprite ), iFrame ) )
				break;

			DrawMirroredQuad( m_pParticules[i], right, up, pMirror );
		}
		Mirror_EffectEnd();
	}
	gEngfuncs.pTriAPI->CullFace( TRI_FRONT );
}

void CSmokeEmit::Reset( int iParticule )
{
	m_pParticules[iParticule].origin.x = gEngfuncs.pfnRandomFloat( -m_iSpread, m_iSpread ) + m_vecOrigin.x;
	m_pParticules[iParticule].origin.y = gEngfuncs.pfnRandomFloat( -m_iSpread, m_iSpread ) + m_vecOrigin.y;
	m_pParticules[iParticule].origin.z = m_iHeight / 2 + m_vecOrigin.z;
	m_pParticules[iParticule].speed = gEngfuncs.pfnRandomFloat( -8, 8 ) + m_flSpeed;
	m_pParticules[iParticule].age = 0;
	m_pParticules[iParticule].r = m_iR;
	m_pParticules[iParticule].g = m_iG;
	m_pParticules[iParticule].b = m_iB;
	m_pParticules[iParticule].size = m_iHeight;
	m_pParticules[iParticule].alpha = m_flAlpha;
	m_pParticules[iParticule].active = false;
}

bool CSmokeEmit::ProduceSmokePuffNew( void )
{
	for ( int i = 0; i < m_iNumParticules; i++ )
	{
		if ( !m_pParticules[i].active )
		{
			m_pParticules[i].active = true;
			return true;
		}
	}

	return false;
}

/*
=================
CSmokeEmit::UpdateMouvementPhysics

SBO 2.3: 1.38 moved the smoke once per drawn frame with integer steps (StepPhysics): a particle's age (an int) grew
by the truncated frame time * 90, and the fall (bRalentissement) and the side drift (Mouvement, iFrontWind /
iSideWind) were fixed amounts per frame. So the look depended on the frame rate: at the 72 fps of GoldSrc's old
fps_max default the age grew 1 per frame (a puff lived iHauteur / 72 s, grew to iMaxSize and faded); above 90 fps the
age never grew, so the puffs never faded or ended and kept sinking (under the map) or drifting (across the map) as
long as the map ran. The update runs in fixed 1/72 s steps of that code, whatever the frame rate: the 72 fps look.
=================
*/
#define SMOKE_STEP_TIME		( 1.0 / 72.0 )
#define SMOKE_MAX_CATCHUP	0.25	// at most this much frame time stepped at once (a hitch, the overview)

void CSmokeEmit::UpdateMouvementPhysics( double flTime )
{
	if ( flTime > 0 )
		m_flStepTime += flTime;
	if ( m_flStepTime > SMOKE_MAX_CATCHUP )
		m_flStepTime = SMOKE_MAX_CATCHUP;

	while ( m_flStepTime >= SMOKE_STEP_TIME )
	{
		m_flStepTime -= SMOKE_STEP_TIME;
		m_flSimTime += SMOKE_STEP_TIME;
		StepPhysics( SMOKE_STEP_TIME );
	}
}

void CSmokeEmit::StepPhysics( double flTime )
{
	for ( int i = 0; i < m_iNumParticules; i++ )
	{
		if ( m_pParticules[i].active )
		{
			if ( m_iParam13 )
				m_pParticules[i].origin.z += m_pParticules[i].speed * flTime - m_pParticules[i].wind;
			else
				m_pParticules[i].origin.z += m_pParticules[i].speed * flTime;

			m_pParticules[i].age += flTime * 90;

			if ( m_iParam14 )
			{
				if ( m_flWindX == 0 )
					m_pParticules[i].origin.x += gEngfuncs.pfnRandomFloat( -m_iSpread, m_iSpread );
				if ( m_flWindX < 0 )
					m_pParticules[i].origin.x += gEngfuncs.pfnRandomFloat( -m_iSpread, m_iSpread ) + gEngfuncs.pfnRandomFloat( m_flWindX, 0 );
				if ( m_flWindX > 0 )
					m_pParticules[i].origin.x += gEngfuncs.pfnRandomFloat( -m_iSpread, m_iSpread ) + gEngfuncs.pfnRandomFloat( 0, m_flWindX );

				if ( m_flWindY == 0 )
					m_pParticules[i].origin.y += gEngfuncs.pfnRandomFloat( -m_iSpread, m_iSpread );
				if ( m_flWindY < 0 )
					m_pParticules[i].origin.y += gEngfuncs.pfnRandomFloat( -m_iSpread, m_iSpread ) + gEngfuncs.pfnRandomFloat( m_flWindX, 0 );
				if ( m_flWindY > 0 )
					m_pParticules[i].origin.y += gEngfuncs.pfnRandomFloat( -m_iSpread, m_iSpread ) + gEngfuncs.pfnRandomFloat( 0, m_flWindX );
			}
			else
			{
				if ( m_flWindX == 0 )
					m_pParticules[i].origin.x += 0;
				if ( m_flWindX < 0 )
					m_pParticules[i].origin.x += gEngfuncs.pfnRandomFloat( m_flWindX, 0 );
				if ( m_flWindX > 0 )
					m_pParticules[i].origin.x += gEngfuncs.pfnRandomFloat( 0, m_flWindX );

				if ( m_flWindY == 0 )
					m_pParticules[i].origin.y += 0;
				if ( m_flWindY < 0 )
					m_pParticules[i].origin.y += gEngfuncs.pfnRandomFloat( m_flWindX, 0 );
				if ( m_flWindY > 0 )
					m_pParticules[i].origin.y += gEngfuncs.pfnRandomFloat( 0, m_flWindX );
			}

			m_pParticules[i].size += ( m_iParam12 * m_pParticules[i].age ) / ( m_iLife * m_pParticules[i].speed );
			if ( m_pParticules[i].size >= m_iParam12 )
				m_pParticules[i].size = m_iParam12;

			m_pParticules[i].alpha = m_flAlpha - ( m_flAlpha * m_pParticules[i].age ) / m_iLife;
			if ( m_pParticules[i].alpha <= 0 )
				m_pParticules[i].alpha = 0;
			if ( m_pParticules[i].alpha >= m_flAlpha )
				m_pParticules[i].alpha = m_flAlpha;

			m_pParticules[i].wind += 0.2;

			if ( m_pParticules[i].age >= m_iLife )
				Reset( i );
		}
	}

	if ( m_flSimTime - m_flLastEmit >= 0.05 && m_bActive )
	{
		m_flLastEmit = m_flSimTime;
		ProduceSmokePuffNew();
	}
}

void CSmokeEmit::ChangeState( void )
{
	if ( m_bActive )
		m_bActive = false;
	else
		m_bActive = true;
}

CSmokeEmit::~CSmokeEmit()
{
	if ( m_pParticules )
		delete[] m_pParticules;	// allocated with new[]
	if ( m_pNext )
		delete m_pNext;
}

//=============================================================================
// Emitter lists
//=============================================================================

CListeEmetteur::CListeEmetteur()
{
	m_pFirst = NULL;
	m_pLast = NULL;
}

void CListeEmetteur::Ajouter( CParticulesEmetteur *pEmetteur )
{
	if ( !m_pFirst )
	{
		m_pFirst = pEmetteur;
		m_pLast = pEmetteur;
		m_pLast->m_pNext = NULL;
	}
	else
	{
		m_pLast->m_pNext = pEmetteur;
		m_pLast = m_pLast->m_pNext;
		m_pLast->m_pNext = NULL;
	}
}

void CListeEmetteur::Afficher( float flTime )
{
	CParticulesEmetteur *pEmetteur = NULL;

	pEmetteur = m_pFirst;
	while ( pEmetteur )
	{
		pEmetteur->Render( flTime );
		pEmetteur->EvolueParticules( flTime );
		pEmetteur = pEmetteur->m_pNext;
	}
}

void CListeEmetteur::DrawOnly( void )
{
	for ( CParticulesEmetteur *pEmetteur = m_pFirst; pEmetteur; pEmetteur = pEmetteur->m_pNext )
		pEmetteur->Render( 0 );
}

void CListeEmetteur::Clear( void )
{
	if ( m_pFirst )
		delete m_pFirst;
	m_pFirst = NULL;
	m_pLast = NULL;
}

void CListeEmetteur::ChangeState( int iId )
{
	CParticulesEmetteur *pEmetteur = NULL;

	pEmetteur = m_pFirst;
	while ( pEmetteur )
	{
		if ( pEmetteur->m_iId == iId )
		{
			pEmetteur->ChangeState();
			break;
		}
		pEmetteur = pEmetteur->m_pNext;
	}
}

CListeEmetteur::~CListeEmetteur()
{
	if ( m_pFirst )
		delete m_pFirst;
}

CListeFumee::CListeFumee()
{
	m_pFirst = NULL;
	m_pLast = NULL;
}

void CListeFumee::Ajouter( CSmokeEmit *pEmit )
{
	if ( !m_pFirst )
	{
		m_pFirst = pEmit;
		m_pLast = pEmit;
		m_pLast->m_pNext = NULL;
	}
	else
	{
		m_pLast->m_pNext = pEmit;
		m_pLast = m_pLast->m_pNext;
		m_pLast->m_pNext = NULL;
	}
}

void CListeFumee::Afficher( float flTime )
{
	CSmokeEmit *pEmit = NULL;

	pEmit = m_pFirst;
	while ( pEmit )
	{
		pEmit->Render( flTime );
		pEmit->UpdateMouvementPhysics( flTime );
		pEmit = pEmit->m_pNext;
	}
}

void CListeFumee::DrawOnly( void )
{
	for ( CSmokeEmit *pEmit = m_pFirst; pEmit; pEmit = pEmit->m_pNext )
		pEmit->Render( 0 );
}

void CListeFumee::ChangeState( int iId )
{
	CSmokeEmit *pEmit = NULL;

	pEmit = m_pFirst;
	while ( pEmit )
	{
		if ( pEmit->m_iId == iId )
		{
			pEmit->ChangeState();
			break;
		}
		pEmit = pEmit->m_pNext;
	}
}

void CListeFumee::Clear( void )
{
	if ( m_pFirst )
		delete m_pFirst;
	m_pFirst = NULL;
	m_pLast = NULL;
}

CListeFumee::~CListeFumee()
{
	if ( m_pFirst )
		delete m_pFirst;
}
