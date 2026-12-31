//========= Copyright © 1996-2002, Valve LLC, All rights reserved. ============
//
// Purpose: 
//
// $NoKeywords: $
//=============================================================================

// studio_model.cpp
// routines for setting up to draw 3DStudio models

#include <vector>	// SBO 2.0: server menus' model preview (before the SDK headers' macros)
#include "hud.h"
#include "cl_util.h"
#include "const.h"
#include "com_model.h"
#include "studio.h"
#include "entity_state.h"
#include "cl_entity.h"
#include "dlight.h"
#include "light_origin.h"	// SBO 2.0: info_light_origin
#include "triangleapi.h"

#include <stdio.h>
#include <string.h>
#include <memory.h>
#include <math.h>

#include "studio_util.h"
#include "r_studioint.h"

#include "StudioModelRenderer.h"
#include "GameStudioModelRenderer.h"
#include "studio_fullbright_gl.h"	// SBO 2.0: fullbright model textures
#include "mirror.h"	// SBO 2.0: env_mirror
#include "mirror_gl.h"	// SBO 2.0: env_mirror: clip plane
#include "entity_glow.h"	// SBO 2.1: env_entity_glow: the targets as drawn
#include "weapon_hand.h"	// SBO 2.0: weapon hand (cl_righthand)
#include "studio_attachments.h"	// SBO 2.0: attachments of transparent models for their followers
#include "head_scale.h"	// SBO 2.0: players' head scales
#include "head_scale_shared.h"
#include "studio_interp.h"	// SBO 2.0: step interpolation fraction
#define SBO_SERVER_MENU_PREVIEW_ENGINE
#include "server_menu_preview.h"	// SBO 2.0: server menus' model preview
#include "server_menu_preview_gl.h"	// SBO 2.0: server menus' model preview: backer and frame cut
#include "movewith_client.h"	// SBO 2.0 movewith

// Global engine <-> studio model rendering code interface
engine_studio_api_t IEngineStudio;

// SBO 2.0 info_light_origin (light_origin.cpp, Trinity renderer): the engine lights the model from the lightmap under
// the point it is given (the entity's origin and the rotation matrix's origin); a model whose map entity names a
// marker gets the marker's position for this call only, then its own again (dynamic and entity lights after it
// measure from where the model really is).
void StudioDynamicLight_LightOrigin( cl_entity_t *ent, alight_t *lighting, float (*rotation)[3][4] )
{
	vec3_t lightOrigin;
	if ( !LightOrigin_Get( ent, lightOrigin ) )
	{
		IEngineStudio.StudioDynamicLight( ent, lighting );
		return;
	}
	vec3_t saveOrigin, saveRotation;
	VectorCopy( ent->origin, saveOrigin );
	for ( int i = 0; i < 3; i++ )
	{
		saveRotation[i] = (*rotation)[i][3];
		(*rotation)[i][3] = lightOrigin[i];
	}
	VectorCopy( lightOrigin, ent->origin );
	IEngineStudio.StudioDynamicLight( ent, lighting );
	VectorCopy( saveOrigin, ent->origin );
	for ( int i = 0; i < 3; i++ )
		(*rotation)[i][3] = saveRotation[i];
}

/////////////////////
// Implementation of CStudioModelRenderer.h

static cvar_t *s_shadows;

/*
====================
Init

====================
*/
void CStudioModelRenderer::Init( void )
{
	// Set up some variables shared with engine
	s_shadows = IEngineStudio.GetCvar( "r_shadows" );
	m_pCvarHiModels			= IEngineStudio.GetCvar( "cl_himodels" );
	m_pCvarDeveloper		= IEngineStudio.GetCvar( "developer" );
	m_pCvarDrawEntities		= IEngineStudio.GetCvar( "r_drawentities" );

	m_pChromeSprite			= IEngineStudio.GetChromeSprite();

	IEngineStudio.GetModelCounters( &m_pStudioModelCount, &m_pModelsDrawn );

	// Get pointers to engine data structures
	m_pbonetransform		= (float (*)[MAXSTUDIOBONES][3][4])IEngineStudio.StudioGetBoneTransform();
	m_plighttransform		= (float (*)[MAXSTUDIOBONES][3][4])IEngineStudio.StudioGetLightTransform();
	m_paliastransform		= (float (*)[3][4])IEngineStudio.StudioGetAliasTransform();
	m_protationmatrix		= (float (*)[3][4])IEngineStudio.StudioGetRotationMatrix();
}

/*
====================
CStudioModelRenderer

====================
*/
CStudioModelRenderer::CStudioModelRenderer( void )
{
	m_fDoInterp			= 1;
	m_fGaitEstimation	= 1;
	m_pCurrentEntity	= NULL;
	m_pCvarHiModels		= NULL;
	m_pCvarDeveloper	= NULL;
	m_pCvarDrawEntities	= NULL;
	m_pChromeSprite		= NULL;
	m_pStudioModelCount	= NULL;
	m_pModelsDrawn		= NULL;
	m_protationmatrix	= NULL;
	m_paliastransform	= NULL;
	m_pbonetransform	= NULL;
	m_plighttransform	= NULL;
	m_pStudioHeader		= NULL;
	m_pBodyPart			= NULL;
	m_pSubModel			= NULL;
	m_pPlayerInfo		= NULL;
	m_pRenderModel		= NULL;
	memset( &m_lighting, 0, sizeof( m_lighting ) );
	m_vLightVec[0] = m_vLightVec[1] = m_vLightVec[2] = 0;
	m_lighting.plightvec = m_vLightVec;
	m_iHiddenTexture	= 0;
	m_fMirrorOnly		= 0;
	m_fMirrorPass		= 0;
}

/*
====================
~CStudioModelRenderer

====================
*/
CStudioModelRenderer::~CStudioModelRenderer( void )
{
}

/*
====================
StudioCalcBoneAdj

====================
*/
void CStudioModelRenderer::StudioCalcBoneAdj( float dadt, float *adj, const byte *pcontroller1, const byte *pcontroller2, byte mouthopen )
{
	int					i, j;
	float				value;
	mstudiobonecontroller_t *pbonecontroller;
	
	pbonecontroller = (mstudiobonecontroller_t *)((byte *)m_pStudioHeader + m_pStudioHeader->bonecontrollerindex);

	for (j = 0; j < m_pStudioHeader->numbonecontrollers; j++)
	{
		i = pbonecontroller[j].index;
		if (i <= 3)
		{
			// check for 360% wrapping
			if (pbonecontroller[j].type & STUDIO_RLOOP)
			{
				if (abs(pcontroller1[i] - pcontroller2[i]) > 128)
				{
					int a, b;
					a = (pcontroller1[j] + 128) % 256;
					b = (pcontroller2[j] + 128) % 256;
					value = ((a * dadt) + (b * (1 - dadt)) - 128) * (360.0/256.0) + pbonecontroller[j].start;
				}
				else 
				{
					value = ((pcontroller1[i] * dadt + (pcontroller2[i]) * (1.0 - dadt))) * (360.0/256.0) + pbonecontroller[j].start;
				}
			}
			else 
			{
				value = (pcontroller1[i] * dadt + pcontroller2[i] * (1.0 - dadt)) / 255.0;
				if (value < 0) value = 0;
				if (value > 1.0) value = 1.0;
				value = (1.0 - value) * pbonecontroller[j].start + value * pbonecontroller[j].end;
			}
			// Con_DPrintf( "%d %d %f : %f\n", m_pCurrentEntity->curstate.controller[j], m_pCurrentEntity->latched.prevcontroller[j], value, dadt );
		}
		else
		{
			value = mouthopen / 64.0;
			if (value > 1.0) value = 1.0;				
			value = (1.0 - value) * pbonecontroller[j].start + value * pbonecontroller[j].end;
			// Con_DPrintf("%d %f\n", mouthopen, value );
		}
		switch(pbonecontroller[j].type & STUDIO_TYPES)
		{
		case STUDIO_XR:
		case STUDIO_YR:
		case STUDIO_ZR:
			adj[j] = value * (M_PI / 180.0);
			break;
		case STUDIO_X:
		case STUDIO_Y:
		case STUDIO_Z:
			adj[j] = value;
			break;
		}
	}
}


/*
====================
StudioCalcBoneQuaterion

====================
*/
void CStudioModelRenderer::StudioCalcBoneQuaterion( int frame, float s, mstudiobone_t *pbone, mstudioanim_t *panim, float *adj, float *q )
{
	int					j, k;
	vec4_t				q1, q2;
	vec3_t				angle1, angle2;
	mstudioanimvalue_t	*panimvalue;

	for (j = 0; j < 3; j++)
	{
		if (panim->offset[j+3] == 0)
		{
			angle2[j] = angle1[j] = pbone->value[j+3]; // default;
		}
		else
		{
			panimvalue = (mstudioanimvalue_t *)((byte *)panim + panim->offset[j+3]);
			k = frame;
			// DEBUG
			if (panimvalue->num.total < panimvalue->num.valid)
				k = 0;
			while (panimvalue->num.total <= k)
			{
				k -= panimvalue->num.total;
				panimvalue += panimvalue->num.valid + 1;
				// DEBUG
				if (panimvalue->num.total < panimvalue->num.valid)
					k = 0;
			}
			// Bah, missing blend!
			if (panimvalue->num.valid > k)
			{
				angle1[j] = panimvalue[k+1].value;

				if (panimvalue->num.valid > k + 1)
				{
					angle2[j] = panimvalue[k+2].value;
				}
				else
				{
					if (panimvalue->num.total > k + 1)
						angle2[j] = angle1[j];
					else
						angle2[j] = panimvalue[panimvalue->num.valid+2].value;
				}
			}
			else
			{
				angle1[j] = panimvalue[panimvalue->num.valid].value;
				if (panimvalue->num.total > k + 1)
				{
					angle2[j] = angle1[j];
				}
				else
				{
					angle2[j] = panimvalue[panimvalue->num.valid + 2].value;
				}
			}
			angle1[j] = pbone->value[j+3] + angle1[j] * pbone->scale[j+3];
			angle2[j] = pbone->value[j+3] + angle2[j] * pbone->scale[j+3];
		}

		if (pbone->bonecontroller[j+3] != -1)
		{
			angle1[j] += adj[pbone->bonecontroller[j+3]];
			angle2[j] += adj[pbone->bonecontroller[j+3]];
		}
	}

	if (!VectorCompare( angle1, angle2 ))
	{
		AngleQuaternion( angle1, q1 );
		AngleQuaternion( angle2, q2 );
		QuaternionSlerp( q1, q2, s, q );
	}
	else
	{
		AngleQuaternion( angle1, q );
	}
}

/*
====================
StudioCalcBonePosition

====================
*/
void CStudioModelRenderer::StudioCalcBonePosition( int frame, float s, mstudiobone_t *pbone, mstudioanim_t *panim, float *adj, float *pos )
{
	int					j, k;
	mstudioanimvalue_t	*panimvalue;

	for (j = 0; j < 3; j++)
	{
		pos[j] = pbone->value[j]; // default;
		if (panim->offset[j] != 0)
		{
			panimvalue = (mstudioanimvalue_t *)((byte *)panim + panim->offset[j]);
			/*
			if (i == 0 && j == 0)
				Con_DPrintf("%d  %d:%d  %f\n", frame, panimvalue->num.valid, panimvalue->num.total, s );
			*/
			
			k = frame;
			// DEBUG
			if (panimvalue->num.total < panimvalue->num.valid)
				k = 0;
			// find span of values that includes the frame we want
			while (panimvalue->num.total <= k)
			{
				k -= panimvalue->num.total;
				panimvalue += panimvalue->num.valid + 1;
  				// DEBUG
				if (panimvalue->num.total < panimvalue->num.valid)
					k = 0;
			}
			// if we're inside the span
			if (panimvalue->num.valid > k)
			{
				// and there's more data in the span
				if (panimvalue->num.valid > k + 1)
				{
					pos[j] += (panimvalue[k+1].value * (1.0 - s) + s * panimvalue[k+2].value) * pbone->scale[j];
				}
				else
				{
					pos[j] += panimvalue[k+1].value * pbone->scale[j];
				}
			}
			else
			{
				// are we at the end of the repeating values section and there's another section with data?
				if (panimvalue->num.total <= k + 1)
				{
					pos[j] += (panimvalue[panimvalue->num.valid].value * (1.0 - s) + s * panimvalue[panimvalue->num.valid + 2].value) * pbone->scale[j];
				}
				else
				{
					pos[j] += panimvalue[panimvalue->num.valid].value * pbone->scale[j];
				}
			}
		}
		if ( pbone->bonecontroller[j] != -1 && adj )
		{
			pos[j] += adj[pbone->bonecontroller[j]];
		}
	}
}

/*
====================
StudioSlerpBones

====================
*/
void CStudioModelRenderer::StudioSlerpBones( vec4_t q1[], float pos1[][3], vec4_t q2[], float pos2[][3], float s )
{
	int			i;
	vec4_t		q3;
	float		s1;

	if (s < 0) s = 0;
	else if (s > 1.0) s = 1.0;

	s1 = 1.0 - s;

	for (i = 0; i < m_pStudioHeader->numbones; i++)
	{
		QuaternionSlerp( q1[i], q2[i], s, q3 );
		q1[i][0] = q3[0];
		q1[i][1] = q3[1];
		q1[i][2] = q3[2];
		q1[i][3] = q3[3];
		pos1[i][0] = pos1[i][0] * s1 + pos2[i][0] * s;
		pos1[i][1] = pos1[i][1] * s1 + pos2[i][1] * s;
		pos1[i][2] = pos1[i][2] * s1 + pos2[i][2] * s;
	}
}

/*
====================
StudioGetAnim

====================
*/
mstudioanim_t *CStudioModelRenderer::StudioGetAnim( model_t *m_pSubModel, mstudioseqdesc_t *pseqdesc )
{
	mstudioseqgroup_t	*pseqgroup;
	cache_user_t *paSequences;

	pseqgroup = (mstudioseqgroup_t *)((byte *)m_pStudioHeader + m_pStudioHeader->seqgroupindex) + pseqdesc->seqgroup;

	if (pseqdesc->seqgroup == 0)
	{
		return (mstudioanim_t *)((byte *)m_pStudioHeader + pseqgroup->data + pseqdesc->animindex);
	}

	paSequences = (cache_user_t *)m_pSubModel->submodels;

	if (paSequences == NULL)
	{
		paSequences = (cache_user_t *)IEngineStudio.Mem_Calloc( 16, sizeof( cache_user_t ) ); // UNDONE: leak!
		m_pSubModel->submodels = (dmodel_t *)paSequences;
	}

	if (!IEngineStudio.Cache_Check( (struct cache_user_s *)&(paSequences[pseqdesc->seqgroup])))
	{
		gEngfuncs.Con_DPrintf("loading %s\n", pseqgroup->name );
		IEngineStudio.LoadCacheFile( pseqgroup->name, (struct cache_user_s *)&paSequences[pseqdesc->seqgroup] );
	}
	return (mstudioanim_t *)((byte *)paSequences[pseqdesc->seqgroup].data + pseqdesc->animindex);
}

/*
====================
StudioPlayerBlend

====================
*/
void CStudioModelRenderer::StudioPlayerBlend( mstudioseqdesc_t *pseqdesc, int *pBlend, float *pPitch )
{
	// calc up/down pointing
	*pBlend = (*pPitch * 3);
	if (*pBlend < pseqdesc->blendstart[0])
	{
		*pPitch -= pseqdesc->blendstart[0] / 3.0;
		*pBlend = 0;
	}
	else if (*pBlend > pseqdesc->blendend[0])
	{
		*pPitch -= pseqdesc->blendend[0] / 3.0;
		*pBlend = 255;
	}
	else
	{
		if (pseqdesc->blendend[0] - pseqdesc->blendstart[0] < 0.1) // catch qc error
			*pBlend = 127;
		else
			*pBlend = 255 * (*pBlend - pseqdesc->blendstart[0]) / (pseqdesc->blendend[0] - pseqdesc->blendstart[0]);
		*pPitch = 0;
	}
}

/*
====================
StudioSetUpTransform

====================
*/
void CStudioModelRenderer::StudioSetUpTransform (int trivial_accept)
{
	int				i;
	vec3_t			angles;
	vec3_t			modelpos;

// tweek model origin	
	//for (i = 0; i < 3; i++)
	//	modelpos[i] = m_pCurrentEntity->origin[i];

	VectorCopy( m_pCurrentEntity->origin, modelpos );

// TODO: should really be stored with the entity instead of being reconstructed
// TODO: should use a look-up table
// TODO: could cache lazily, stored in the entity
	angles[ROLL] = m_pCurrentEntity->curstate.angles[ROLL];
	angles[PITCH] = m_pCurrentEntity->curstate.angles[PITCH];
	angles[YAW] = m_pCurrentEntity->curstate.angles[YAW];

	//Con_DPrintf("Angles %4.2f prev %4.2f for %i\n", angles[PITCH], m_pCurrentEntity->index);
	//Con_DPrintf("movetype %d %d\n", m_pCurrentEntity->movetype, m_pCurrentEntity->aiment );
	if ( MoveWith_IsPlaced( m_pCurrentEntity ) )
	{
		// SBO 2.0 movewith: a child placed on its parent (movewith_client.cpp) is drawn where it was placed. Its
		// entity state holds its local pose: neither the state's angles nor the step interpolation from the last
		// states (MOVETYPE_STEP, which the engine sets for EFLAG_SLERP) apply to it
		VectorCopy( m_pCurrentEntity->angles, angles );
	}
	else if (m_pCurrentEntity->curstate.movetype == MOVETYPE_STEP) 
	{
		float			f = 0;
		float			d;

		// don't do it if the goalstarttime hasn't updated in a while.

		// NOTE:  Because we need to interpolate multiplayer characters, the interpolation time limit
		//  was increased to 1.0 s., which is 2x the max lag we are accounting for.

		// SBO 2.0: an animation-time interval under the network's resolution is no new update (studio_interp.h)
		f = StudioStepFraction( m_clTime, m_pCurrentEntity->curstate.animtime, m_pCurrentEntity->latched.prevanimtime );

		if (m_fDoInterp)
		{
			// ugly hack to interpolate angle, position. current is reached 0.1 seconds after being set
			f = f - 1.0;
		}
		else
		{
			f = 0;
		}

		// halflife-updated (halflife #3228): only extrapolate the origin for sequences with linear movement or entities the
		// server marks for interpolation (EFLAG_SLERP); otherwise this doubled the engine's interpolation (stutter)
		int iSeqInterp = ( m_pCurrentEntity->curstate.sequence < m_pStudioHeader->numseq ) ? m_pCurrentEntity->curstate.sequence : 0;
		mstudioseqdesc_t *pseqdescInterp = (mstudioseqdesc_t *)((byte *)m_pStudioHeader + m_pStudioHeader->seqindex) + iSeqInterp;

		if ( ( pseqdescInterp->motiontype & STUDIO_LX ) || ( m_pCurrentEntity->curstate.eflags & EFLAG_SLERP ) )
		{
			for (i = 0; i < 3; i++)
			{
				modelpos[i] += (m_pCurrentEntity->origin[i] - m_pCurrentEntity->latched.prevorigin[i]) * f;
			}
		}

		// NOTE:  Because multiplayer lag can be relatively large, we don't want to cap
		//  f at 1.5 anymore.
		//if (f > -1.0 && f < 1.5) {}

//			Con_DPrintf("%.0f %.0f\n",m_pCurrentEntity->msg_angles[0][YAW], m_pCurrentEntity->msg_angles[1][YAW] );
		for (i = 0; i < 3; i++)
		{
			float ang1, ang2;

			ang1 = m_pCurrentEntity->angles[i];
			ang2 = m_pCurrentEntity->latched.prevangles[i];

			d = ang1 - ang2;
			if (d > 180)
			{
				d -= 360;
			}
			else if (d < -180)
			{	
				d += 360;
			}

			angles[i] += d * f;
		}
		//Con_DPrintf("%.3f \n", f );
	}
	else if ( m_pCurrentEntity->curstate.movetype != MOVETYPE_NONE ) 
	{
		VectorCopy( m_pCurrentEntity->angles, angles );
	}

	//Con_DPrintf("%.0f %0.f %0.f\n", modelpos[0], modelpos[1], modelpos[2] );
	//Con_DPrintf("%.0f %0.f %0.f\n", angles[0], angles[1], angles[2] );

	angles[PITCH] = -angles[PITCH];
	AngleMatrix (angles, (*m_protationmatrix));

	// SBO 2.0: model scale (Spirit of Half-Life 1.2 "LRC - apply scale to models!", also in halflife-featureful and
	// Go-Mod Reborn): the entity's scale (pev->scale, the "scale" key; sent in entity_state_t.scale) scales the model
	// around its origin. Here before the software renderer's alias transform is made from this matrix. Unset (0) and
	// 1: as before
	float flScale = StudioModelScale( );
	if ( flScale != 1.0f )
	{
		int j;
		for ( i = 0; i < 3; i++ )
		{
			for ( j = 0; j < 3; j++ )
				(*m_protationmatrix)[i][j] *= flScale;
		}
	}

	if ( !IEngineStudio.IsHardware() )
	{
		static float viewmatrix[3][4];

		VectorCopy (m_vRight, viewmatrix[0]);
		VectorCopy (m_vUp, viewmatrix[1]);
		VectorInverse (viewmatrix[1]);
		VectorCopy (m_vNormal, viewmatrix[2]);

		(*m_protationmatrix)[0][3] = modelpos[0] - m_vRenderOrigin[0];
		(*m_protationmatrix)[1][3] = modelpos[1] - m_vRenderOrigin[1];
		(*m_protationmatrix)[2][3] = modelpos[2] - m_vRenderOrigin[2];

		ConcatTransforms (viewmatrix, (*m_protationmatrix), (*m_paliastransform));

		// do the scaling up of x and y to screen coordinates as part of the transform
		// for the unclipped case (it would mess up clipping in the clipped case).
		// Also scale down z, so 1/z is scaled 31 bits for free, and scale down x and y
		// correspondingly so the projected x and y come out right
		// FIXME: make this work for clipped case too?
		if (trivial_accept)
		{
			for (i=0 ; i<4 ; i++)
			{
				(*m_paliastransform)[0][i] *= m_fSoftwareXScale *
						(1.0 / (ZISCALE * 0x10000));
				(*m_paliastransform)[1][i] *= m_fSoftwareYScale *
						(1.0 / (ZISCALE * 0x10000));
				(*m_paliastransform)[2][i] *= 1.0 / (ZISCALE * 0x10000);

			}
		}
	}

	(*m_protationmatrix)[0][3] = modelpos[0];
	(*m_protationmatrix)[1][3] = modelpos[1];
	(*m_protationmatrix)[2][3] = modelpos[2];
}

/*
====================
StudioModelScale

SBO 2.0: the current entity's model scale: its curstate.scale (pev->scale on the server), 1 when unset (0)
====================
*/
float CStudioModelRenderer::StudioModelScale( void )
{
	float flScale = m_pCurrentEntity->curstate.scale;

	if ( flScale <= 0.0f )
		return 1.0f;

	return flScale;
}

/*
====================
StudioScaleHead

SBO 2.0 head scale ("headscale" on a player, head_scale.cpp): his head bone and the bones below it scaled around the
head bone's origin, as the server scales his head hitbox (game_shared/head_scale_shared.h). The light transforms get
the moved positions with their unit axes (lit as at scale 1, StudioUnscaleLightTransforms). Before StudioSaveBones,
so his weapon model and his reflections use the same bones
====================
*/
void CStudioModelRenderer::StudioScaleHead( int iPlayer )
{
	static int s_iHeadBoneCache = -1;

	float flHead = HeadScale_Get( iPlayer );
	if ( flHead == 1.0f )
		return;

	int iHead = HeadScale_FindBone( m_pStudioHeader, &s_iHeadBoneCache );
	if ( iHead < 0 )
		return;

	HeadScale_ScaleBones( *m_pbonetransform, m_pStudioHeader, iHead, flHead, flHead, NULL );
	HeadScale_ScaleBones( *m_plighttransform, m_pStudioHeader, iHead, flHead, 1.0f, NULL );
}

/*
====================
StudioUnscaleLightTransforms

SBO 2.0: model scale. The light transforms keep the scaled bone positions but get unit axes back: the engine lights
the model (and places its chrome and the dynamic lights) through them, and with the scale in their axes a model
would be lit scale times brighter (scale 2) or darker (scale 0.5). Each bone is set from its own axis length, so the
bones StudioMergeBones copies from an already unscaled cache stay as they are
====================
*/
void CStudioModelRenderer::StudioUnscaleLightTransforms( void )
{
	int i, r, c;

	if ( StudioModelScale( ) == 1.0f )
		return;

	for ( i = 0; i < m_pStudioHeader->numbones; i++ )
	{
		float (*m)[4] = (*m_plighttransform)[i];
		float len = sqrt( m[0][0] * m[0][0] + m[1][0] * m[1][0] + m[2][0] * m[2][0] );

		if ( len < 0.0001f || fabs( len - 1.0f ) < 0.0001f )
			continue;

		float inv = 1.0f / len;
		for ( r = 0; r < 3; r++ )
		{
			for ( c = 0; c < 3; c++ )
				m[r][c] *= inv;
		}
	}
}

/*
====================
StudioCheckBBoxScaled

SBO 2.0: model scale. The engine culls a studio model by the box of its sequence at scale 1 around its origin; a
model scaled up reaches out of that box and would vanish at the screen edges while part of it is still in view, so
it is not culled (hardware renderer). Unscaled and scaled-down models (inside the box) are culled as before
====================
*/
int CStudioModelRenderer::StudioCheckBBoxScaled( void )
{
	if ( StudioModelScale( ) > 1.0f && IEngineStudio.IsHardware( ) )
		return 1;

	return IEngineStudio.StudioCheckBBox( );
}


/*
====================
StudioEstimateInterpolant

====================
*/
float CStudioModelRenderer::StudioEstimateInterpolant( void )
{
	float dadt = 1.0;

	if ( m_fDoInterp && ( m_pCurrentEntity->curstate.animtime >= m_pCurrentEntity->latched.prevanimtime + 0.01 ) )
	{
		dadt = (m_clTime - m_pCurrentEntity->curstate.animtime) / 0.1;
		if (dadt > 2.0)
		{
			dadt = 2.0;
		}
	}
	return dadt;
}

/*
====================
StudioCalcRotations

====================
*/
void CStudioModelRenderer::StudioCalcRotations ( float pos[][3], vec4_t *q, mstudioseqdesc_t *pseqdesc, mstudioanim_t *panim, float f )
{
	int					i;
	int					frame;
	mstudiobone_t		*pbone;

	float				s;
	float				adj[MAXSTUDIOCONTROLLERS];
	float				dadt;

	if (f > pseqdesc->numframes - 1)
	{
		f = 0;	// bah, fix this bug with changing sequences too fast
	}
	// BUG ( somewhere else ) but this code should validate this data.
	// This could cause a crash if the frame # is negative, so we'll go ahead
	//  and clamp it here
	else if ( f < -0.01 )
	{
		f = -0.01;
	}

	frame = (int)f;

	// Con_DPrintf("%d %.4f %.4f %.4f %.4f %d\n", m_pCurrentEntity->curstate.sequence, m_clTime, m_pCurrentEntity->animtime, m_pCurrentEntity->frame, f, frame );

	// Con_DPrintf( "%f %f %f\n", m_pCurrentEntity->angles[ROLL], m_pCurrentEntity->angles[PITCH], m_pCurrentEntity->angles[YAW] );

	// Con_DPrintf("frame %d %d\n", frame1, frame2 );


	dadt = StudioEstimateInterpolant( );
	s = (f - frame);

	// add in programtic controllers
	pbone		= (mstudiobone_t *)((byte *)m_pStudioHeader + m_pStudioHeader->boneindex);

	StudioCalcBoneAdj( dadt, adj, m_pCurrentEntity->curstate.controller, m_pCurrentEntity->latched.prevcontroller, m_pCurrentEntity->mouth.mouthopen );

	for (i = 0; i < m_pStudioHeader->numbones; i++, pbone++, panim++) 
	{
		StudioCalcBoneQuaterion( frame, s, pbone, panim, adj, q[i] );

		StudioCalcBonePosition( frame, s, pbone, panim, adj, pos[i] );
		// if (0 && i == 0)
		//	Con_DPrintf("%d %d %d %d\n", m_pCurrentEntity->curstate.sequence, frame, j, k );
	}

	if (pseqdesc->motiontype & STUDIO_X)
	{
		pos[pseqdesc->motionbone][0] = 0.0;
	}
	if (pseqdesc->motiontype & STUDIO_Y)
	{
		pos[pseqdesc->motionbone][1] = 0.0;
	}
	if (pseqdesc->motiontype & STUDIO_Z)
	{
		pos[pseqdesc->motionbone][2] = 0.0;
	}

	s = 0 * ((1.0 - (f - (int)(f))) / (pseqdesc->numframes)) * m_pCurrentEntity->curstate.framerate;

	if (pseqdesc->motiontype & STUDIO_LX)
	{
		pos[pseqdesc->motionbone][0] += s * pseqdesc->linearmovement[0];
	}
	if (pseqdesc->motiontype & STUDIO_LY)
	{
		pos[pseqdesc->motionbone][1] += s * pseqdesc->linearmovement[1];
	}
	if (pseqdesc->motiontype & STUDIO_LZ)
	{
		pos[pseqdesc->motionbone][2] += s * pseqdesc->linearmovement[2];
	}
}

/*
====================
Studio_FxTransform

====================
*/
void CStudioModelRenderer::StudioFxTransform( cl_entity_t *ent, float transform[3][4] )
{
	switch( ent->curstate.renderfx )
	{
	case kRenderFxDistort:
	case kRenderFxHologram:
		if ( gEngfuncs.pfnRandomLong(0,49) == 0 )
		{
			int axis = gEngfuncs.pfnRandomLong(0,1);
			if ( axis == 1 ) // Choose between x & z
				axis = 2;
			VectorScale( transform[axis], gEngfuncs.pfnRandomFloat(1,1.484), transform[axis] );
		}
		else if ( gEngfuncs.pfnRandomLong(0,49) == 0 )
		{
			float offset;
			int axis = gEngfuncs.pfnRandomLong(0,1);
			if ( axis == 1 ) // Choose between x & z
				axis = 2;
			offset = gEngfuncs.pfnRandomFloat(-10,10);
			transform[gEngfuncs.pfnRandomLong(0,2)][3] += offset;
		}
	break;
	case kRenderFxExplode:
		{
			float scale;

			scale = 1.0 + ( m_clTime - ent->curstate.animtime) * 10.0;
			if ( scale > 2 )	// Don't blow up more than 200%
				scale = 2;
			transform[0][1] *= scale;
			transform[1][1] *= scale;
			transform[2][1] *= scale;
		}
	break;

	}
}

/*
====================
StudioEstimateFrame

====================
*/
float CStudioModelRenderer::StudioEstimateFrame( mstudioseqdesc_t *pseqdesc )
{
	double				dfdt, f;

	if ( m_fDoInterp )
	{
		if ( m_clTime < m_pCurrentEntity->curstate.animtime )
		{
			dfdt = 0;
		}
		else
		{
			dfdt = (m_clTime - m_pCurrentEntity->curstate.animtime) * m_pCurrentEntity->curstate.framerate * pseqdesc->fps;

		}
	}
	else
	{
		dfdt = 0;
	}

	if (pseqdesc->numframes <= 1)
	{
		f = 0;
	}
	else
	{
		f = (m_pCurrentEntity->curstate.frame * (pseqdesc->numframes - 1)) / 256.0;
	}
 	
	f += dfdt;

	if (pseqdesc->flags & STUDIO_LOOPING) 
	{
		if (pseqdesc->numframes > 1)
		{
			f -= (int)(f / (pseqdesc->numframes - 1)) *  (pseqdesc->numframes - 1);
		}
		if (f < 0) 
		{
			f += (pseqdesc->numframes - 1);
		}
	}
	else 
	{
		if (f >= pseqdesc->numframes - 1.001) 
		{
			f = pseqdesc->numframes - 1.001;
		}
		if (f < 0.0) 
		{
			f = 0.0;
		}
	}
	return f;
}

/*
====================
StudioSetupBones

====================
*/
void CStudioModelRenderer::StudioSetupBones ( void )
{
	int					i;
	double				f;

	mstudiobone_t		*pbones;
	mstudioseqdesc_t	*pseqdesc;
	mstudioanim_t		*panim;

	static float		pos[MAXSTUDIOBONES][3];
	static vec4_t		q[MAXSTUDIOBONES];
	float				bonematrix[3][4];

	static float		pos2[MAXSTUDIOBONES][3];
	static vec4_t		q2[MAXSTUDIOBONES];
	static float		pos3[MAXSTUDIOBONES][3];
	static vec4_t		q3[MAXSTUDIOBONES];
	static float		pos4[MAXSTUDIOBONES][3];
	static vec4_t		q4[MAXSTUDIOBONES];

	if (m_pCurrentEntity->curstate.sequence >=  m_pStudioHeader->numseq) 
	{
		m_pCurrentEntity->curstate.sequence = 0;
	}

	pseqdesc = (mstudioseqdesc_t *)((byte *)m_pStudioHeader + m_pStudioHeader->seqindex) + m_pCurrentEntity->curstate.sequence;

	f = StudioEstimateFrame( pseqdesc );

	if (m_pCurrentEntity->latched.prevframe > f)
	{
		//Con_DPrintf("%f %f\n", m_pCurrentEntity->prevframe, f );
	}

	panim = StudioGetAnim( m_pRenderModel, pseqdesc );
	StudioCalcRotations( pos, q, pseqdesc, panim, f );

	if (pseqdesc->numblends > 1)
	{
		float				s;
		float				dadt;

		panim += m_pStudioHeader->numbones;
		StudioCalcRotations( pos2, q2, pseqdesc, panim, f );

		dadt = StudioEstimateInterpolant();
		s = (m_pCurrentEntity->curstate.blending[0] * dadt + m_pCurrentEntity->latched.prevblending[0] * (1.0 - dadt)) / 255.0;

		StudioSlerpBones( q, pos, q2, pos2, s );

		if (pseqdesc->numblends == 4)
		{
			panim += m_pStudioHeader->numbones;
			StudioCalcRotations( pos3, q3, pseqdesc, panim, f );

			panim += m_pStudioHeader->numbones;
			StudioCalcRotations( pos4, q4, pseqdesc, panim, f );

			s = (m_pCurrentEntity->curstate.blending[0] * dadt + m_pCurrentEntity->latched.prevblending[0] * (1.0 - dadt)) / 255.0;
			StudioSlerpBones( q3, pos3, q4, pos4, s );

			s = (m_pCurrentEntity->curstate.blending[1] * dadt + m_pCurrentEntity->latched.prevblending[1] * (1.0 - dadt)) / 255.0;
			StudioSlerpBones( q, pos, q3, pos3, s );
		}
	}
	
	if (m_fDoInterp &&
		m_pCurrentEntity->latched.sequencetime &&
		( m_pCurrentEntity->latched.sequencetime + 0.2 > m_clTime ) && 
		( m_pCurrentEntity->latched.prevsequence < m_pStudioHeader->numseq ))
	{
		// blend from last sequence
		static float		pos1b[MAXSTUDIOBONES][3];
		static vec4_t		q1b[MAXSTUDIOBONES];
		float				s;

		pseqdesc = (mstudioseqdesc_t *)((byte *)m_pStudioHeader + m_pStudioHeader->seqindex) + m_pCurrentEntity->latched.prevsequence;
		panim = StudioGetAnim( m_pRenderModel, pseqdesc );
		// clip prevframe
		StudioCalcRotations( pos1b, q1b, pseqdesc, panim, m_pCurrentEntity->latched.prevframe );

		if (pseqdesc->numblends > 1)
		{
			panim += m_pStudioHeader->numbones;
			StudioCalcRotations( pos2, q2, pseqdesc, panim, m_pCurrentEntity->latched.prevframe );

			s = (m_pCurrentEntity->latched.prevseqblending[0]) / 255.0;
			StudioSlerpBones( q1b, pos1b, q2, pos2, s );

			if (pseqdesc->numblends == 4)
			{
				panim += m_pStudioHeader->numbones;
				StudioCalcRotations( pos3, q3, pseqdesc, panim, m_pCurrentEntity->latched.prevframe );

				panim += m_pStudioHeader->numbones;
				StudioCalcRotations( pos4, q4, pseqdesc, panim, m_pCurrentEntity->latched.prevframe );

				s = (m_pCurrentEntity->latched.prevseqblending[0]) / 255.0;
				StudioSlerpBones( q3, pos3, q4, pos4, s );

				s = (m_pCurrentEntity->latched.prevseqblending[1]) / 255.0;
				StudioSlerpBones( q1b, pos1b, q3, pos3, s );
			}
		}

		s = 1.0 - (m_clTime - m_pCurrentEntity->latched.sequencetime) / 0.2;
		StudioSlerpBones( q, pos, q1b, pos1b, s );
	}
	else
	{
		//Con_DPrintf("prevframe = %4.2f\n", f);
		m_pCurrentEntity->latched.prevframe = f;
	}

	pbones = (mstudiobone_t *)((byte *)m_pStudioHeader + m_pStudioHeader->boneindex);

	// calc gait animation
	if (m_pPlayerInfo && m_pPlayerInfo->gaitsequence != 0)
	{
		if (m_pPlayerInfo->gaitsequence >= m_pStudioHeader->numseq) 
		{
			m_pPlayerInfo->gaitsequence = 0;
		}

		pseqdesc = (mstudioseqdesc_t *)((byte *)m_pStudioHeader + m_pStudioHeader->seqindex) + m_pPlayerInfo->gaitsequence;

		panim = StudioGetAnim( m_pRenderModel, pseqdesc );
		StudioCalcRotations( pos2, q2, pseqdesc, panim, m_pPlayerInfo->gaitframe );

		// Half-Life SDK (2013) / halflife-updated: the legs follow the gait sequence even when their bones come after
		// "Bip01 Spine" (children of "Bip01 Pelvis"); was: stop copying at the spine
		int copy = 1;

		for (i = 0; i < m_pStudioHeader->numbones; i++)
		{
			if (strcmp( pbones[i].name, "Bip01 Spine") == 0)
			{
				copy = 0;
			}
			else if ( pbones[i].parent >= 0 && pbones[i].parent < m_pStudioHeader->numbones &&
				strcmp( pbones[ pbones[i].parent ].name, "Bip01 Pelvis" ) == 0 )
			{
				copy = 1;
			}

			if ( copy )
			{
				memcpy( pos[i], pos2[i], sizeof( pos[i] ));
				memcpy( q[i], q2[i], sizeof( q[i] ));
			}
		}
	}

	// SBO 2.0: weapon hand: the view model in the left hand (below)
	const bool fMirrorView = ( m_pCurrentEntity == gEngfuncs.GetViewModel() ) && WeaponHand_ViewLeft();

	for (i = 0; i < m_pStudioHeader->numbones; i++) 
	{
		QuaternionMatrix( q[i], bonematrix );

		bonematrix[0][3] = pos[i][0];
		bonematrix[1][3] = pos[i][1];
		bonematrix[2][3] = pos[i][2];

		if (pbones[i].parent == -1) 
		{
			// SBO 2.0: weapon hand (OpenAG 8df40ea): cl_righthand mirrors the view model left to right; the root
			// bones' left-right row (translation included) is negated, the child bones, the attachments and the
			// lighting follow from them. Hardware renderer only (WeaponHand_ViewLeft).
			if ( fMirrorView )
			{
				for ( int k = 0; k < 4; k++ )
					bonematrix[1][k] = -bonematrix[1][k];
			}

			if ( IEngineStudio.IsHardware() )
			{
				ConcatTransforms ((*m_protationmatrix), bonematrix, (*m_pbonetransform)[i]);

				// MatrixCopy should be faster...
				//ConcatTransforms ((*m_protationmatrix), bonematrix, (*m_plighttransform)[i]);
				MatrixCopy( (*m_pbonetransform)[i], (*m_plighttransform)[i] );
			}
			else
			{
				ConcatTransforms ((*m_paliastransform), bonematrix, (*m_pbonetransform)[i]);
				ConcatTransforms ((*m_protationmatrix), bonematrix, (*m_plighttransform)[i]);
			}

			// Apply client-side effects to the transformation matrix
			StudioFxTransform( m_pCurrentEntity, (*m_pbonetransform)[i] );
		} 
		else if ( pbones[i].parent >= 0 && pbones[i].parent < m_pStudioHeader->numbones )	// halflife-updated (halflife #3360): bad parent index
		{
			ConcatTransforms ((*m_pbonetransform)[pbones[i].parent], bonematrix, (*m_pbonetransform)[i]);
			ConcatTransforms ((*m_plighttransform)[pbones[i].parent], bonematrix, (*m_plighttransform)[i]);
		}
	}

	StudioUnscaleLightTransforms( );	// SBO 2.0: model scale
}


/*
====================
StudioSaveBones

====================
*/
void CStudioModelRenderer::StudioSaveBones( void )
{
	int		i;

	mstudiobone_t		*pbones;
	pbones = (mstudiobone_t *)((byte *)m_pStudioHeader + m_pStudioHeader->boneindex);

	m_nCachedBones = m_pStudioHeader->numbones;

	for (i = 0; i < m_pStudioHeader->numbones; i++) 
	{
		strcpy( m_nCachedBoneNames[i], pbones[i].name );
		MatrixCopy( (*m_pbonetransform)[i], m_rgCachedBoneTransform[i] );
		MatrixCopy( (*m_plighttransform)[i], m_rgCachedLightTransform[i] );
	}
}


/*
====================
StudioMergeBones

====================
*/
void CStudioModelRenderer::StudioMergeBones ( model_t *m_pSubModel )
{
	int					i, j;
	double				f;
	int					do_hunt = true;

	mstudiobone_t		*pbones;
	mstudioseqdesc_t	*pseqdesc;
	mstudioanim_t		*panim;

	static float		pos[MAXSTUDIOBONES][3];
	float				bonematrix[3][4];
	static vec4_t		q[MAXSTUDIOBONES];

	if (m_pCurrentEntity->curstate.sequence >=  m_pStudioHeader->numseq) 
	{
		m_pCurrentEntity->curstate.sequence = 0;
	}

	pseqdesc = (mstudioseqdesc_t *)((byte *)m_pStudioHeader + m_pStudioHeader->seqindex) + m_pCurrentEntity->curstate.sequence;

	f = StudioEstimateFrame( pseqdesc );

	if (m_pCurrentEntity->latched.prevframe > f)
	{
		//Con_DPrintf("%f %f\n", m_pCurrentEntity->prevframe, f );
	}

	panim = StudioGetAnim( m_pSubModel, pseqdesc );
	StudioCalcRotations( pos, q, pseqdesc, panim, f );

	pbones = (mstudiobone_t *)((byte *)m_pStudioHeader + m_pStudioHeader->boneindex);


	for (i = 0; i < m_pStudioHeader->numbones; i++) 
	{
		for (j = 0; j < m_nCachedBones; j++)
		{
			if (stricmp(pbones[i].name, m_nCachedBoneNames[j]) == 0)
			{
				MatrixCopy( m_rgCachedBoneTransform[j], (*m_pbonetransform)[i] );
				MatrixCopy( m_rgCachedLightTransform[j], (*m_plighttransform)[i] );
				break;
			}
		}
		if (j >= m_nCachedBones)
		{
			QuaternionMatrix( q[i], bonematrix );

			bonematrix[0][3] = pos[i][0];
			bonematrix[1][3] = pos[i][1];
			bonematrix[2][3] = pos[i][2];

			if (pbones[i].parent == -1) 
			{
				if ( IEngineStudio.IsHardware() )
				{
					ConcatTransforms ((*m_protationmatrix), bonematrix, (*m_pbonetransform)[i]);

					// MatrixCopy should be faster...
					//ConcatTransforms ((*m_protationmatrix), bonematrix, (*m_plighttransform)[i]);
					MatrixCopy( (*m_pbonetransform)[i], (*m_plighttransform)[i] );
				}
				else
				{
					ConcatTransforms ((*m_paliastransform), bonematrix, (*m_pbonetransform)[i]);
					ConcatTransforms ((*m_protationmatrix), bonematrix, (*m_plighttransform)[i]);
				}

				// Apply client-side effects to the transformation matrix
				StudioFxTransform( m_pCurrentEntity, (*m_pbonetransform)[i] );
			} 
			else 
			{
				ConcatTransforms ((*m_pbonetransform)[pbones[i].parent], bonematrix, (*m_pbonetransform)[i]);
				ConcatTransforms ((*m_plighttransform)[pbones[i].parent], bonematrix, (*m_plighttransform)[i]);
			}
		}
	}

	StudioUnscaleLightTransforms( );	// SBO 2.0: model scale
}

/*
====================
StudioDrawModel

====================
*/
int CStudioModelRenderer::StudioDrawModel( int flags )
{
	alight_t lighting;
	vec3_t dir;

	m_pCurrentEntity = IEngineStudio.GetCurrentEntity();
	IEngineStudio.GetTimes( &m_nFrameCount, &m_clTime, &m_clOldTime );
	IEngineStudio.GetViewInfo( m_vRenderOrigin, m_vUp, m_vRight, m_vNormal );
	IEngineStudio.GetAliasScale( &m_fSoftwareXScale, &m_fSoftwareYScale );

	// SBO 2.0: env_mirror: the copy of the view player's entity that mirror.cpp adds in first person (the engine
	// draws no model for the player whose eyes the view is): his reflections only, as Spirit's player_marker
	int iMirrorPlayer = Mirror_PlayerCopyIndex( m_pCurrentEntity );
	if ( iMirrorPlayer )
	{
		entity_state_t mirrorplayer;
		int result;

		if ( !gHUD.m_bFeedDrawPass && !Mirror_PlayerCopyReflected() )
			return 0;

		mirrorplayer = *(IEngineStudio.GetPlayerState( iMirrorPlayer - 1 ));
		mirrorplayer.number = iMirrorPlayer;

		// the local player: where the view is this frame (predicted), not the last server update, so that his
		// reflection moves with him (the gait estimate follows the predicted origin too)
		vec3_t predorigin, predangles;
		if ( Mirror_PlayerCopyPredicted( predorigin, predangles ) )
		{
			VectorCopy( predorigin, m_pCurrentEntity->origin );
			VectorCopy( predorigin, m_pCurrentEntity->curstate.origin );
			VectorCopy( predangles, m_pCurrentEntity->angles );
			VectorCopy( predangles, m_pCurrentEntity->curstate.angles );
			VectorCopy( predorigin, mirrorplayer.origin );
			VectorCopy( predangles, mirrorplayer.angles );
		}

		// without STUDIO_RENDER: only his bones, for something that follows him (below)
		m_fMirrorOnly = !gHUD.m_bFeedDrawPass;	// a camera's picture (camera_feed.cpp) shows himself
		result = StudioDrawPlayer( flags & STUDIO_RENDER, &mirrorplayer );
		m_fMirrorOnly = 0;
		return result;
	}

	if (m_pCurrentEntity->curstate.renderfx == kRenderFxDeadPlayer)
	{
		entity_state_t deadplayer;

		int result;
		int save_interp;

		if (m_pCurrentEntity->curstate.renderamt <= 0 || m_pCurrentEntity->curstate.renderamt > gEngfuncs.GetMaxClients() )
			return 0;

		// get copy of player
		deadplayer = *(IEngineStudio.GetPlayerState( m_pCurrentEntity->curstate.renderamt - 1 )); //cl.frames[cl.parsecount & CL_UPDATE_MASK].playerstate[m_pCurrentEntity->curstate.renderamt-1];

		// clear weapon, movement state
		deadplayer.number = m_pCurrentEntity->curstate.renderamt;
		deadplayer.weaponmodel = 0;
		deadplayer.gaitsequence = 0;

		deadplayer.movetype = MOVETYPE_NONE;
		VectorCopy( m_pCurrentEntity->curstate.angles, deadplayer.angles );
		VectorCopy( m_pCurrentEntity->curstate.origin, deadplayer.origin );

		save_interp = m_fDoInterp;
		m_fDoInterp = 0;
		
		// draw as though it were a player
		result = StudioDrawPlayer( flags, &deadplayer );
		
		m_fDoInterp = save_interp;
		return result;
	}

	// what follows that copy is shown where the copy is: in his reflections, and in a camera's picture as on any player
	const bool bOnCopy = Mirror_FollowsPlayerCopy( m_pCurrentEntity );
	const bool bMirrorOnly = bOnCopy && !gHUD.m_bFeedDrawPass;
	if ( bMirrorOnly && !Mirror_PlayerCopyReflected() )
		return 0;

	m_pRenderModel = m_pCurrentEntity->model;
	m_pStudioHeader = (studiohdr_t *)IEngineStudio.Mod_Extradata (m_pRenderModel);
	IEngineStudio.StudioSetHeader( m_pStudioHeader );
	IEngineStudio.SetRenderModel( m_pRenderModel );

	StudioSetUpTransform( 0 );
#ifdef SBO_TEST_COMMANDS
	MoveWith_TraceDraw( m_pCurrentEntity, (*m_protationmatrix) );	// SBO 2.0 movewith: test_cl_mw_trace's last index as drawn
#endif

	// SBO 2.0: env_mirror: the mirrors this model is seen in; a model out of view can still be seen in one
	int nMirrors = ( flags & STUDIO_RENDER ) ? StudioFindMirrors( bOnCopy ) : 0;
	int fDrawModel = !bMirrorOnly;

	if ( bMirrorOnly && !nMirrors )
		return 0;

	if (flags & STUDIO_RENDER)
	{
		// see if the bounding box lets us trivially reject, also sets
		if ( fDrawModel && !StudioCheckBBoxScaled () )	// SBO 2.0: model scale
		{
			if ( !nMirrors )
				return 0;
			fDrawModel = 0;	// its reflections only
		}

		(*m_pModelsDrawn)++;
		(*m_pStudioModelCount)++; // render data cache cookie

		if (m_pStudioHeader->numbodyparts == 0)
			return 1;
	}

	if (m_pCurrentEntity->curstate.movetype == MOVETYPE_FOLLOW)
	{
		StudioMergeBones( m_pRenderModel );
	}
	else
	{
		StudioSetupBones( );
	}
	StudioSaveBones( );

	if ( ( flags & STUDIO_EVENTS ) && fDrawModel )
	{
		StudioCalcAttachments( );
		if ( !gHUD.m_bFeedDrawPass )	// a camera's view (camera_feed.cpp): the player's view starts them
			IEngineStudio.StudioClientEvents( );
		// copy attachments into global entity array
		if ( m_pCurrentEntity->index > 0 )
		{
			cl_entity_t *ent = gEngfuncs.GetEntityByIndex( m_pCurrentEntity->index );

			memcpy( ent->attachment, m_pCurrentEntity->attachment, sizeof( vec3_t ) * 4 );
		}
	}

	if (flags & STUDIO_RENDER)
	{
		lighting.plightvec = dir;
		StudioDynamicLight_LightOrigin( m_pCurrentEntity, &lighting, m_protationmatrix );	// SBO 2.0: info_light_origin
		ServerMenuPreview_LightFloor( m_pCurrentEntity, &lighting );	// SBO 2.0: a preview reads in a dark spot

		IEngineStudio.StudioEntityLight( &lighting );

		// model and frame independant
		StudioSetupLighting (&lighting);

		// get remap colors
		m_nTopColor = m_pCurrentEntity->curstate.colormap & 0xFF;
		m_nBottomColor = (m_pCurrentEntity->curstate.colormap & 0xFF00) >> 8;

		IEngineStudio.StudioSetRemapColors( m_nTopColor, m_nBottomColor );

		if ( fDrawModel )
		{
			// SBO 2.0: weapon hand: a mirrored view model is drawn with its "_lh" skin family (lettering mirrored
			// back) when it has one. The engine reverses the view model's culling while the local cl_righthand
			// is > 0; when the view's hand is not the local one (first-person spectating a player with the other
			// hand) the winding is turned around for it, as env_mirror's reflected copies.
			const int fView = ( m_pCurrentEntity == gEngfuncs.GetViewModel() ) ? 1 : 0;
			const bool fViewLeft = fView && WeaponHand_ViewLeft();
			const int iSavedSkin = m_pCurrentEntity->curstate.skin;
			int fHandWinding = 0;

			if ( fView && HUD_IsHardware() && fViewLeft != WeaponHand_LocalLeft() )
				fHandWinding = MirrorGL_BeginWinding( ) ? 1 : 0;
			if ( fViewLeft )
				m_pCurrentEntity->curstate.skin = WeaponHand_MirroredSkin( m_pStudioHeader, iSavedSkin );

			StudioRenderModel( );

			m_pCurrentEntity->curstate.skin = iSavedSkin;
			if ( fHandWinding )
				MirrorGL_EndWinding( );
		}

		if ( nMirrors )
			StudioDrawMirrorCopies( nMirrors, &lighting, NULL );
	}

	return 1;
}

/*
====================
StudioEstimateGait

====================
*/
void CStudioModelRenderer::StudioEstimateGait( entity_state_t *pplayer )
{
	float dt;
	vec3_t est_velocity;

	dt = (m_clTime - m_clOldTime);
	if (dt < 0)
		dt = 0;
	else if (dt > 1.0)
		dt = 1;

	if (dt == 0 || m_pPlayerInfo->renderframe == m_nFrameCount)
	{
		m_flGaitMovement = 0;
		return;
	}

	// VectorAdd( pplayer->velocity, pplayer->prediction_error, est_velocity );
	if ( m_fGaitEstimation )
	{
		VectorSubtract( m_pCurrentEntity->origin, m_pPlayerInfo->prevgaitorigin, est_velocity );
		VectorCopy( m_pCurrentEntity->origin, m_pPlayerInfo->prevgaitorigin );
		m_flGaitMovement = Length( est_velocity );
		if (dt <= 0 || m_flGaitMovement / dt < 5)
		{
			m_flGaitMovement = 0;
			est_velocity[0] = 0;
			est_velocity[1] = 0;
		}
	}
	else
	{
		VectorCopy( pplayer->velocity, est_velocity );
		m_flGaitMovement = Length( est_velocity ) * dt;
	}

	if (est_velocity[1] == 0 && est_velocity[0] == 0)
	{
		float flYawDiff = m_pCurrentEntity->angles[YAW] - m_pPlayerInfo->gaityaw;
		flYawDiff = flYawDiff - (int)(flYawDiff / 360) * 360;
		if (flYawDiff > 180)
			flYawDiff -= 360;
		if (flYawDiff < -180)
			flYawDiff += 360;

		if (dt < 0.25)
			flYawDiff *= dt * 4;
		else
			flYawDiff *= dt;

		m_pPlayerInfo->gaityaw += flYawDiff;
		m_pPlayerInfo->gaityaw = m_pPlayerInfo->gaityaw - (int)(m_pPlayerInfo->gaityaw / 360) * 360;

		m_flGaitMovement = 0;
	}
	else
	{
		m_pPlayerInfo->gaityaw = (atan2(est_velocity[1], est_velocity[0]) * 180 / M_PI);
		if (m_pPlayerInfo->gaityaw > 180)
			m_pPlayerInfo->gaityaw = 180;
		if (m_pPlayerInfo->gaityaw < -180)
			m_pPlayerInfo->gaityaw = -180;
	}

}

/*
====================
StudioProcessGait

====================
*/
void CStudioModelRenderer::StudioProcessGait( entity_state_t *pplayer )
{
	mstudioseqdesc_t	*pseqdesc;
	float dt;
	int iBlend;
	float flYaw;	 // view direction relative to movement

	if (m_pCurrentEntity->curstate.sequence >=  m_pStudioHeader->numseq) 
	{
		m_pCurrentEntity->curstate.sequence = 0;
	}

	pseqdesc = (mstudioseqdesc_t *)((byte *)m_pStudioHeader + m_pStudioHeader->seqindex) + m_pCurrentEntity->curstate.sequence;

	StudioPlayerBlend( pseqdesc, &iBlend, &m_pCurrentEntity->angles[PITCH] );

	m_pCurrentEntity->latched.prevangles[PITCH] = m_pCurrentEntity->angles[PITCH];
	m_pCurrentEntity->curstate.blending[0] = iBlend;
	m_pCurrentEntity->latched.prevblending[0] = m_pCurrentEntity->curstate.blending[0];
	m_pCurrentEntity->latched.prevseqblending[0] = m_pCurrentEntity->curstate.blending[0];

	// Con_DPrintf("%f %d\n", m_pCurrentEntity->angles[PITCH], m_pCurrentEntity->blending[0] );

	dt = (m_clTime - m_clOldTime);
	if (dt < 0)
		dt = 0;
	else if (dt > 1.0)
		dt = 1;

	StudioEstimateGait( pplayer );

	// Con_DPrintf("%f %f\n", m_pCurrentEntity->angles[YAW], m_pPlayerInfo->gaityaw );

	// calc side to side turning
	flYaw = m_pCurrentEntity->angles[YAW] - m_pPlayerInfo->gaityaw;
	flYaw = flYaw - (int)(flYaw / 360) * 360;
	if (flYaw < -180)
		flYaw = flYaw + 360;
	if (flYaw > 180)
		flYaw = flYaw - 360;

	if (flYaw > 120)
	{
		m_pPlayerInfo->gaityaw = m_pPlayerInfo->gaityaw - 180;
		m_flGaitMovement = -m_flGaitMovement;
		flYaw = flYaw - 180;
	}
	else if (flYaw < -120)
	{
		m_pPlayerInfo->gaityaw = m_pPlayerInfo->gaityaw + 180;
		m_flGaitMovement = -m_flGaitMovement;
		flYaw = flYaw + 180;
	}

	// adjust torso
	m_pCurrentEntity->curstate.controller[0] = ((flYaw / 4.0) + 30) / (60.0 / 255.0);
	m_pCurrentEntity->curstate.controller[1] = ((flYaw / 4.0) + 30) / (60.0 / 255.0);
	m_pCurrentEntity->curstate.controller[2] = ((flYaw / 4.0) + 30) / (60.0 / 255.0);
	m_pCurrentEntity->curstate.controller[3] = ((flYaw / 4.0) + 30) / (60.0 / 255.0);
	m_pCurrentEntity->latched.prevcontroller[0] = m_pCurrentEntity->curstate.controller[0];
	m_pCurrentEntity->latched.prevcontroller[1] = m_pCurrentEntity->curstate.controller[1];
	m_pCurrentEntity->latched.prevcontroller[2] = m_pCurrentEntity->curstate.controller[2];
	m_pCurrentEntity->latched.prevcontroller[3] = m_pCurrentEntity->curstate.controller[3];

	m_pCurrentEntity->angles[YAW] = m_pPlayerInfo->gaityaw;
	if (m_pCurrentEntity->angles[YAW] < -0)
		m_pCurrentEntity->angles[YAW] += 360;
	m_pCurrentEntity->latched.prevangles[YAW] = m_pCurrentEntity->angles[YAW];

	if (pplayer->gaitsequence >= m_pStudioHeader->numseq) 
	{
		pplayer->gaitsequence = 0;
	}

	pseqdesc = (mstudioseqdesc_t *)((byte *)m_pStudioHeader + m_pStudioHeader->seqindex) + pplayer->gaitsequence;

	// calc gait frame
	if (pseqdesc->linearmovement[0] > 0)
	{
		m_pPlayerInfo->gaitframe += (m_flGaitMovement / pseqdesc->linearmovement[0]) * pseqdesc->numframes;
	}
	else
	{
		m_pPlayerInfo->gaitframe += pseqdesc->fps * dt;
	}

	// do modulo
	m_pPlayerInfo->gaitframe = m_pPlayerInfo->gaitframe - (int)(m_pPlayerInfo->gaitframe / pseqdesc->numframes) * pseqdesc->numframes;
	if (m_pPlayerInfo->gaitframe < 0)
		m_pPlayerInfo->gaitframe += pseqdesc->numframes;
}

/*
====================
StudioDrawPlayer

====================
*/
int CStudioModelRenderer::StudioDrawPlayer( int flags, entity_state_t *pplayer )
{
	alight_t lighting;
	vec3_t dir;

	m_pCurrentEntity = IEngineStudio.GetCurrentEntity();
	IEngineStudio.GetTimes( &m_nFrameCount, &m_clTime, &m_clOldTime );
	IEngineStudio.GetViewInfo( m_vRenderOrigin, m_vUp, m_vRight, m_vNormal );
	IEngineStudio.GetAliasScale( &m_fSoftwareXScale, &m_fSoftwareYScale );

	// Con_DPrintf("DrawPlayer %d\n", m_pCurrentEntity->blending[0] );

	// Con_DPrintf("DrawPlayer %d %d (%d)\n", m_nFrameCount, pplayer->player_index, m_pCurrentEntity->curstate.sequence );

	// Con_DPrintf("Player %.2f %.2f %.2f\n", pplayer->velocity[0], pplayer->velocity[1], pplayer->velocity[2] );

	m_nPlayerIndex = pplayer->number - 1;

	if (m_nPlayerIndex < 0 || m_nPlayerIndex >= gEngfuncs.GetMaxClients())
		return 0;

	m_pRenderModel = IEngineStudio.SetupPlayerModel( m_nPlayerIndex );
	if (m_pRenderModel == NULL)
		return 0;

	// SBO 2.0: in a one-player session (maxclients 1, e.g. "+map" on the command line) the engine does not look
	// at the player's "model" key and hands back the entity's own models/player.mdl, which is Half-Life's HEV
	// suit. Use the model the game gave the player (agent / agentf / hunted) there too.
	if ( gEngfuncs.GetMaxClients() == 1 && m_pRenderModel == m_pCurrentEntity->model )
	{
		player_info_t *pInfo = IEngineStudio.PlayerInfo( m_nPlayerIndex );
		if ( pInfo && pInfo->model[0] )
		{
			char szPath[ 128 ];
			snprintf( szPath, sizeof( szPath ), "models/player/%s/%s.mdl", pInfo->model, pInfo->model );
			model_t *pModel = IEngineStudio.Mod_ForName( szPath, 0 );
			if ( pModel )
				m_pRenderModel = pModel;
		}
	}

	m_pStudioHeader = (studiohdr_t *)IEngineStudio.Mod_Extradata (m_pRenderModel);
	IEngineStudio.StudioSetHeader( m_pStudioHeader );
	IEngineStudio.SetRenderModel( m_pRenderModel );

	if (pplayer->gaitsequence)
	{
		vec3_t orig_angles;
		m_pPlayerInfo = IEngineStudio.PlayerInfo( m_nPlayerIndex );

		VectorCopy( m_pCurrentEntity->angles, orig_angles );
	
		StudioProcessGait( pplayer );

		m_pPlayerInfo->gaitsequence = pplayer->gaitsequence;
		m_pPlayerInfo = NULL;

		StudioSetUpTransform( 0 );
		VectorCopy( orig_angles, m_pCurrentEntity->angles );
	}
	else
	{
		m_pCurrentEntity->curstate.controller[0] = 127;
		m_pCurrentEntity->curstate.controller[1] = 127;
		m_pCurrentEntity->curstate.controller[2] = 127;
		m_pCurrentEntity->curstate.controller[3] = 127;
		m_pCurrentEntity->latched.prevcontroller[0] = m_pCurrentEntity->curstate.controller[0];
		m_pCurrentEntity->latched.prevcontroller[1] = m_pCurrentEntity->curstate.controller[1];
		m_pCurrentEntity->latched.prevcontroller[2] = m_pCurrentEntity->curstate.controller[2];
		m_pCurrentEntity->latched.prevcontroller[3] = m_pCurrentEntity->curstate.controller[3];
		
		m_pPlayerInfo = IEngineStudio.PlayerInfo( m_nPlayerIndex );
		m_pPlayerInfo->gaitsequence = 0;

		StudioSetUpTransform( 0 );
	}

	// SBO 2.0: env_mirror: the mirrors that reflect players and see this one; m_fMirrorOnly: the first-person copy
	// of the view player, only his reflections are drawn
	int nMirrors = ( flags & STUDIO_RENDER ) ? StudioFindMirrors( 1 ) : 0;
	int fDrawModel = !m_fMirrorOnly;

	if ( m_fMirrorOnly && !nMirrors && ( flags & STUDIO_RENDER ) )
		return 0;

	if (flags & STUDIO_RENDER)
	{
		// see if the bounding box lets us trivially reject, also sets
		if ( fDrawModel && !StudioCheckBBoxScaled () )
		{
			if ( !nMirrors )
				return 0;
			fDrawModel = 0;	// his reflections only
		}

		(*m_pModelsDrawn)++;
		(*m_pStudioModelCount)++; // render data cache cookie

		if (m_pStudioHeader->numbodyparts == 0)
			return 1;
	}

	m_pPlayerInfo = IEngineStudio.PlayerInfo( m_nPlayerIndex );
	StudioSetupBones( );
	StudioScaleHead( pplayer->number );	// SBO 2.0: head scale
	StudioSaveBones( );
	m_pPlayerInfo->renderframe = m_nFrameCount;

	m_pPlayerInfo = NULL;

	if ( ( flags & STUDIO_EVENTS ) && fDrawModel )
	{
		StudioCalcAttachments( );
		if ( !gHUD.m_bFeedDrawPass )	// a camera's view (camera_feed.cpp): the player's view starts them
			IEngineStudio.StudioClientEvents( );
		// copy attachments into global entity array
		if ( m_pCurrentEntity->index > 0 )
		{
			cl_entity_t *ent = gEngfuncs.GetEntityByIndex( m_pCurrentEntity->index );

			memcpy( ent->attachment, m_pCurrentEntity->attachment, sizeof( vec3_t ) * 4 );
		}
	}

	if (flags & STUDIO_RENDER)
	{
		if (m_pCvarHiModels->value && m_pRenderModel != m_pCurrentEntity->model  )
		{
			// show highest resolution multiplayer model
			m_pCurrentEntity->curstate.body = 255;
		}

		// SBO: also in a one-player session (the SDK skipped this when maxclients is 1 and developer is 0)
		if ( m_pRenderModel == m_pCurrentEntity->model )
		{
			m_pCurrentEntity->curstate.body = 1; // force helmet
		}

		lighting.plightvec = dir;
		IEngineStudio.StudioDynamicLight(m_pCurrentEntity, &lighting );
		ServerMenuPreview_LightFloor( m_pCurrentEntity, &lighting );	// SBO 2.0: a preview reads in a dark spot

		IEngineStudio.StudioEntityLight( &lighting );

		// model and frame independant
		StudioSetupLighting (&lighting);

		m_pPlayerInfo = IEngineStudio.PlayerInfo( m_nPlayerIndex );

		// get remap colors
		m_nTopColor = m_pPlayerInfo->topcolor;
		m_nBottomColor = m_pPlayerInfo->bottomcolor;
		if (m_nTopColor < 0)
			m_nTopColor = 0;
		if (m_nTopColor > 360)
			m_nTopColor = 360;
		if (m_nBottomColor < 0)
			m_nBottomColor = 0;
		if (m_nBottomColor > 360)
			m_nBottomColor = 360;

		IEngineStudio.StudioSetRemapColors( m_nTopColor, m_nBottomColor );

		if ( fDrawModel )
			StudioRenderModel( );
		m_pPlayerInfo = NULL;

		model_t *pweaponmodel = pplayer->weaponmodel ? IEngineStudio.GetModelByIndex( pplayer->weaponmodel ) : NULL;

		if ( fDrawModel && pweaponmodel )
		{
			cl_entity_t saveent = *m_pCurrentEntity;

			m_pStudioHeader = (studiohdr_t *)IEngineStudio.Mod_Extradata (pweaponmodel);
			IEngineStudio.StudioSetHeader( m_pStudioHeader );

			StudioMergeBones( pweaponmodel);

			StudioSetupLighting (&lighting);

			StudioRenderModel( );

			StudioCalcAttachments( );

			*m_pCurrentEntity = saveent;
		}

		// the reflections, with the weapon model as the other players see it
		if ( nMirrors )
			StudioDrawMirrorCopies( nMirrors, &lighting, pweaponmodel );
	}

	return 1;
}

/*
====================
StudioFindMirrors

SBO 2.0: env_mirror (Spirit of Half-Life 1.8, G-Cont; docs/ENV_MIRROR.md). The active mirrors that show the
current entity to this view (cl_dll/mirror.cpp Mirror_Reflects: radius, sides); player: only the mirrors with
"Draw Player". Never the view model; the software renderer has no reflections (its bone transforms are in view
space).
====================
*/
#define MIRROR_CULL_RADIUS	256	// a reflection whose origin is this far behind the view is not drawn

int CStudioModelRenderer::StudioFindMirrors( int player )
{
	int i, n = 0;
	int count = Mirror_Count();

	if ( !count || !IEngineStudio.IsHardware() )
		return 0;

	if ( m_pCurrentEntity == gEngfuncs.GetViewModel() )
		return 0;

	for ( i = 0; i < count && n < (int)( sizeof( m_iMirrorList ) / sizeof( m_iMirrorList[0] ) ); i++ )
	{
		const sbo_mirror_t *pMirror = Mirror_Get( i );

		if ( player && !pMirror->drawPlayers )
			continue;

		if ( !Mirror_Reflects( pMirror, m_pCurrentEntity->origin, m_vRenderOrigin ) )
			continue;

		// the bounding box test can't be used for a reflection (it is the entity's own); skip only one that is
		// wholly behind the view
		vec3_t reflected, delta;
		VectorCopy( m_pCurrentEntity->origin, reflected );
		reflected[pMirror->axis] = 2 * pMirror->plane - reflected[pMirror->axis];
		VectorSubtract( reflected, m_vRenderOrigin, delta );
		if ( DotProduct( delta, m_vNormal ) < -MIRROR_CULL_RADIUS )
			continue;

		m_iMirrorList[n++] = i;
	}

	return n;
}

/*
====================
StudioMirrorBones

SBO 2.0: env_mirror. Reflect the bone transforms (model to world) across the mirror's plane: the axis' row of each
matrix changes sign and its translation becomes 2 * plane - translation. The light transforms stay as they are:
each vertex of the reflection is lit as the one it reflects, as in a real mirror.
====================
*/
void CStudioModelRenderer::StudioMirrorBones( const sbo_mirror_t *pMirror )
{
	int i;
	int axis = pMirror->axis;
	float plane2 = 2 * pMirror->plane;

	for ( i = 0; i < m_pStudioHeader->numbones; i++ )
	{
		float *row = (*m_pbonetransform)[i][axis];

		row[0] = -row[0];
		row[1] = -row[1];
		row[2] = -row[2];
		row[3] = plane2 - row[3];
	}
}

/*
====================
StudioDrawMirrorCopies

SBO 2.0: env_mirror. Draw the current entity once more for each mirror StudioFindMirrors found: its bones as
StudioSaveBones kept them, reflected; a player's weapon model merged onto them and reflected the same way. No
events, no attachments, no shadow, no bone cache change: those stay the entity's own. A reflection turns the
triangles' winding around, so the front face is the other winding while they are drawn and face culling stays on
(with culling off, as Spirit drew them, a model's back faces showed through its front: a head seen from behind).
Without GL access the culling is off instead.
====================
*/
void CStudioModelRenderer::StudioDrawMirrorCopies( int nMirrors, alight_t *plighting, model_t *pweaponmodel )
{
	int i;
	studiohdr_t *phdr = (studiohdr_t *)IEngineStudio.Mod_Extradata( m_pRenderModel );
	size_t bonesize = sizeof( float[3][4] ) * m_nCachedBones;

	if ( !phdr )
		return;

	m_fMirrorPass = 1;
	int fWinding = MirrorGL_BeginWinding( ) ? 1 : 0;
	gEngfuncs.pTriAPI->CullFace( fWinding ? TRI_FRONT : TRI_NONE );

	// clip the reflections at the mirror's plane: a model close to the mirror would reach through it into the room
	int fClip = MirrorGL_Begin( ) ? 1 : 0;

	for ( i = 0; i < nMirrors; i++ )
	{
		const sbo_mirror_t *pMirror = Mirror_Get( m_iMirrorList[i] );
		m_iMirrorDrawn = m_iMirrorList[i];

		// keep what is behind the plane as seen from the view (StudioFindMirrors made sure the view is not on it)
		if ( fClip )
			MirrorGL_SetPlane( pMirror->axis, pMirror->plane, ( m_vRenderOrigin[pMirror->axis] > pMirror->plane ) ? -1 : 1,
				m_vRenderOrigin, m_vNormal, m_vRight, m_vUp );

		m_pStudioHeader = phdr;
		IEngineStudio.StudioSetHeader( m_pStudioHeader );
		IEngineStudio.SetRenderModel( m_pRenderModel );

		memcpy( (*m_pbonetransform), m_rgCachedBoneTransform, bonesize );
		memcpy( (*m_plighttransform), m_rgCachedLightTransform, bonesize );
		StudioMirrorBones( pMirror );

		IEngineStudio.StudioSetupLighting( plighting );
		StudioRenderModel( );

		if ( pweaponmodel )
		{
			cl_entity_t saveent = *m_pCurrentEntity;

			m_pStudioHeader = (studiohdr_t *)IEngineStudio.Mod_Extradata( pweaponmodel );
			IEngineStudio.StudioSetHeader( m_pStudioHeader );

			StudioMergeBones( pweaponmodel );
			StudioMirrorBones( pMirror );

			IEngineStudio.StudioSetupLighting( plighting );
			StudioRenderModel( );

			*m_pCurrentEntity = saveent;
		}
	}

	if ( fClip )
		MirrorGL_End( );

	if ( fWinding )
		MirrorGL_EndWinding( );
	gEngfuncs.pTriAPI->CullFace( TRI_FRONT );
	m_fMirrorPass = 0;

	// the entity's own bones back in place
	m_pStudioHeader = phdr;
	IEngineStudio.StudioSetHeader( m_pStudioHeader );
	IEngineStudio.SetRenderModel( m_pRenderModel );
	memcpy( (*m_pbonetransform), m_rgCachedBoneTransform, bonesize );
	memcpy( (*m_plighttransform), m_rgCachedLightTransform, bonesize );
}

/*
====================
StudioAttachments_AddEntity

SBO 2.0: the engine sets an entity's four attachments to its origin every frame before HUD_AddEntity
(CL_LinkPacketEntities), and the renderer computes them again when it draws the model. A model with a render mode
other than normal is drawn in the engine's sorted transparent pass, and a sprite that follows one of its attachments
(the Gargantua's eye glow: MOVETYPE_FOLLOW, body = attachment) is often sorted before it; a model the pass skips
(no blend: kRenderFxHologram far away, renderamt 0) is not drawn at all. Either way the sprite was drawn at the
model's origin (the eye glow on the Gargantua's feet). For such a model this puts back the attachments it computed
when it was drawn last frame, or computes them now when it was not (StudioComputeAttachments). Opaque models are
drawn before any sprite and are left as they are; players are left as they are.
====================
*/
#define STUDIO_ATTACHMENTS_MAX_AGE	0.1	// seconds: older ones (the model was not drawn last frame) are computed again

struct studio_attachments_t
{
	model_t	*model;			// NULL: none
	double	time;			// client time they were computed
	int		count;
	vec3_t	attachment[4];
};

static studio_attachments_t s_StudioAttachments[ MAX_EDICTS ];

extern CGameStudioModelRenderer g_StudioRenderer;	// GameStudioModelRenderer.cpp

static void StudioAttachments_Keep( cl_entity_t *ent, int count, double time )
{
	if ( !ent || ent->index <= 0 || ent->index >= MAX_EDICTS || ent->curstate.rendermode == kRenderNormal )
		return;
	if ( ent != gEngfuncs.GetEntityByIndex( ent->index ) )
		return;	// a copy the client made (mirror, static prop)

	studio_attachments_t *p = &s_StudioAttachments[ ent->index ];
	p->model = ent->model;
	p->time = time;
	p->count = count;
	for ( int i = 0; i < count; i++ )
		VectorCopy( ent->attachment[i], p->attachment[i] );
}

void StudioAttachments_AddEntity( struct cl_entity_s *ent )
{
	if ( !ent || ent->index <= 0 || ent->index >= MAX_EDICTS || ent->curstate.rendermode == kRenderNormal )
		return;
	if ( !ent->model || ent->model->type != mod_studio || ent->player )
		return;

	studio_attachments_t *p = &s_StudioAttachments[ ent->index ];
	double age = gEngfuncs.GetClientTime() - p->time;

	if ( p->model == ent->model && age >= 0 && age <= STUDIO_ATTACHMENTS_MAX_AGE )
	{
		for ( int i = 0; i < p->count; i++ )
			VectorCopy( p->attachment[i], ent->attachment[i] );
		return;
	}

	g_StudioRenderer.StudioComputeAttachments( ent );
}

/*
====================
StudioComputeAttachments

SBO 2.0: the bones and attachments of a transparent model the renderer did not draw last frame
(StudioAttachments_AddEntity), as StudioDrawModel sets them up, without drawing it. Between frames: the renderer's
state is set again by the next StudioDrawModel.
====================
*/
void CStudioModelRenderer::StudioComputeAttachments( cl_entity_t *ent )
{
	studiohdr_t *phdr = (studiohdr_t *)IEngineStudio.Mod_Extradata( ent->model );

	if ( !phdr || phdr->numattachments <= 0 || phdr->numattachments > 4 || phdr->numbones <= 0 )
		return;
	if ( ent->curstate.movetype == MOVETYPE_FOLLOW )
		return;	// its bones are its parent's (StudioMergeBones): left to the engine

	m_pCurrentEntity = ent;
	IEngineStudio.GetTimes( &m_nFrameCount, &m_clTime, &m_clOldTime );
	m_pPlayerInfo = NULL;
	m_pRenderModel = ent->model;
	m_pStudioHeader = phdr;
	IEngineStudio.StudioSetHeader( m_pStudioHeader );
	IEngineStudio.SetRenderModel( m_pRenderModel );

	StudioSetUpTransform( 0 );

	StudioSetupBones( );

	StudioCalcAttachments( );

}



/*
====================
StudioAttachmentModelSpace

SBO 2.0 movewith: attachment n of the entity's model in model space (origin 0, angles 0, the model's scale) for its
animation this frame, as StudioCalcAttachments places it. A model riding a parent's attachment is placed from it and
the parent's pose of this frame: the attachments of the parent's last draw are those of last frame's pose, and for a
parent that is itself a placed child, of its local pose. Leaves the entity's attachments as they were.
====================
*/
bool CStudioModelRenderer::StudioAttachmentModelSpace( cl_entity_t *ent, int n, float *out )
{
	studiohdr_t *phdr = ent && ent->model && ent->model->type == mod_studio ? (studiohdr_t *)IEngineStudio.Mod_Extradata( ent->model ) : NULL;

	if ( !phdr || n < 0 || n >= phdr->numattachments || phdr->numattachments > 4 || phdr->numbones <= 0 )
		return false;
	if ( ent->curstate.movetype == MOVETYPE_FOLLOW )
		return false;	// its bones are its parent's (StudioMergeBones)

	m_pCurrentEntity = ent;
	IEngineStudio.GetTimes( &m_nFrameCount, &m_clTime, &m_clOldTime );
	m_pPlayerInfo = NULL;
	m_pRenderModel = ent->model;
	m_pStudioHeader = phdr;
	IEngineStudio.StudioSetHeader( m_pStudioHeader );
	IEngineStudio.SetRenderModel( m_pRenderModel );

	// the model's own frame: no rotation, at the origin, with its scale
	float flScale = StudioModelScale( );
	for ( int i = 0; i < 3; i++ )
	{
		for ( int j = 0; j < 4; j++ )
			(*m_protationmatrix)[i][j] = ( i == j ) ? flScale : 0.0f;
	}
	StudioSetupBones( );

	mstudioattachment_t *pattachment = (mstudioattachment_t *)((byte *)m_pStudioHeader + m_pStudioHeader->attachmentindex) + n;
	vec3_t org;
	VectorScale( pattachment->org, flScale, org );
	VectorTransform( org, (*m_plighttransform)[pattachment->bone], out );
	return true;
}

bool StudioAttachments_ModelSpace( struct cl_entity_s *ent, int n, float *out )
{
	return g_StudioRenderer.StudioAttachmentModelSpace( ent, n, out );
}

/*
====================
StudioCalcAttachments

====================
*/
void CStudioModelRenderer::StudioCalcAttachments( void )
{
	int i;
	mstudioattachment_t *pattachment;

	if ( m_pStudioHeader->numattachments > 4 )
	{
		gEngfuncs.Con_DPrintf( "Too many attachments on %s\n", m_pCurrentEntity->model->name );
		exit( -1 );
	}

	// SBO 2.0: model scale: the light transforms have unit axes (StudioUnscaleLightTransforms), so the attachment's
	// offset from its bone is scaled here
	float flScale = StudioModelScale( );

	// calculate attachment points
	pattachment = (mstudioattachment_t *)((byte *)m_pStudioHeader + m_pStudioHeader->attachmentindex);
	for (i = 0; i < m_pStudioHeader->numattachments; i++)
	{
		if ( flScale != 1.0f )
		{
			vec3_t org;
			VectorScale( pattachment[i].org, flScale, org );
			VectorTransform( org, (*m_plighttransform)[pattachment[i].bone], m_pCurrentEntity->attachment[i] );
		}
		else
		{
			VectorTransform( pattachment[i].org, (*m_plighttransform)[pattachment[i].bone],  m_pCurrentEntity->attachment[i] );
		}
	}

	StudioAttachments_Keep( m_pCurrentEntity, m_pStudioHeader->numattachments, m_clTime );	// SBO 2.0
}

/*
====================
StudioRenderModel

====================
*/
void CStudioModelRenderer::StudioRenderModel( void )
{
	IEngineStudio.SetChromeOrigin();
	IEngineStudio.SetForceFaceFlags( 0 );

	if ( m_pCurrentEntity->curstate.renderfx == kRenderFxGlowShell )
	{
		m_pCurrentEntity->curstate.renderfx = kRenderFxNone;
		StudioRenderFullbright( );
		
		if ( !IEngineStudio.IsHardware() )
		{
			gEngfuncs.pTriAPI->RenderMode( kRenderTransAdd );
		}

		IEngineStudio.SetForceFaceFlags( STUDIO_NF_CHROME );

		gEngfuncs.pTriAPI->SpriteTexture( m_pChromeSprite, 0 );
		m_pCurrentEntity->curstate.renderfx = kRenderFxGlowShell;

		StudioRenderFinal( );
		if ( !IEngineStudio.IsHardware() )
		{
			gEngfuncs.pTriAPI->RenderMode( kRenderNormal );
		}
	}
	else if ( !StudioDrawFromBuffers() )	// SBO 2.4
	{
		StudioRenderFullbright( );
	}
}

/*
====================
StudioSetupLighting

SBO 2.0: fullbright model textures. The engine's StudioSetupLighting; the lighting is kept (with its light vector,
the caller's is on its stack) so that StudioRenderFullbright can put it back after its full-light pass.
====================
*/
void CStudioModelRenderer::StudioSetupLighting( alight_t *plighting )
{
	m_lighting = *plighting;
	m_vLightVec[0] = m_vLightVec[1] = m_vLightVec[2] = 0;
	if ( plighting->plightvec )
	{
		VectorCopy( plighting->plightvec, m_vLightVec );
	}
	m_lighting.plightvec = m_vLightVec;

	IEngineStudio.StudioSetupLighting( plighting );
}

/*
====================
StudioHasFullbright

SBO 2.0: fullbright model textures (docs/MODEL_FULLBRIGHT.md). Whether the current header (the entity's model, or a
player's weapon model) has a texture with STUDIO_NF_FULLBRIGHT that StudioRenderFullbright should draw: OpenGL only
(the software renderer draws the model as before), not with r_drawentities 2 - 4 (bones, hulls), not with forced
face flags (the glow shell pass), not for an env_static that is drawn with its baked light (StudioDrawBakedProp).
Textures in a separate <model>T.mdl are not looked at (the header has none). Sets m_iHiddenTexture.
====================
*/
int CStudioModelRenderer::StudioHasFullbright( void )
{
	int i;
	mstudiotexture_t *ptexture;

	m_iHiddenTexture = 0;

	if ( !m_pStudioHeader || !m_pStudioHeader->textureindex || m_pStudioHeader->numtextures <= 0 )
		return 0;

	if ( IEngineStudio.IsHardware() != 1 || IEngineStudio.GetForceFaceFlags() )
		return 0;

	if ( m_pCvarDrawEntities && m_pCvarDrawEntities->value >= 2 && m_pCvarDrawEntities->value <= 4 )
		return 0;

	ptexture = (mstudiotexture_t *)( (byte *)m_pStudioHeader + m_pStudioHeader->textureindex );
	for ( i = 0; i < m_pStudioHeader->numtextures; i++ )
	{
		if ( ptexture[i].flags & STUDIO_NF_FULLBRIGHT )
			break;
	}

	if ( i == m_pStudioHeader->numtextures )
		return 0;

	// SBO 2.3: an env_static with baked light draws its fullbright textures itself, in one pass with the others
	studiohdr_t *ptexhdr;
	if ( StudioBakedLight( &ptexhdr ) )
		return 0;

	m_iHiddenTexture = StudioFullbrightGL_HiddenTexture();
	return m_iHiddenTexture != 0;
}

/*
====================
StudioRenderFullbright

SBO 2.0: fullbright model textures (docs/MODEL_FULLBRIGHT.md; halflife-featureful's StudioRenderEntity, from
BlueNightHawk's halflife_fullbright). Valve's engine lights a STUDIO_NF_FULLBRIGHT texture like any other, so a model
with one is drawn twice: first with the lighting the caller set up and its fullbright textures hidden, then only its
fullbright textures, at full light (the light vector zero: every face as bright as the engine draws). A texture is
hidden for a pass by binding the empty texture (studio_fullbright_gl.cpp) and drawing it additive: it adds nothing.
The texture table is the model's own (in the engine's model cache); it is put back right after the two passes. The
caller's lighting is set up again afterwards (a player's weapon model, the glow shell pass). Every other model, any
model on the software renderer and an env_static with baked light go through StudioRenderFinal once.
====================
*/
#define MAX_FULLBRIGHT_TEXTURES		256

void CStudioModelRenderer::StudioRenderFullbright( void )
{
	int i, pass, numtextures;
	mstudiotexture_t *ptexture;
	int savedindex[ MAX_FULLBRIGHT_TEXTURES ];
	int savedflags[ MAX_FULLBRIGHT_TEXTURES ];

	if ( !StudioHasFullbright() )
	{
		StudioRenderFinal( );
		return;
	}

	ptexture = (mstudiotexture_t *)( (byte *)m_pStudioHeader + m_pStudioHeader->textureindex );
	numtextures = m_pStudioHeader->numtextures;
	if ( numtextures > MAX_FULLBRIGHT_TEXTURES )
		numtextures = MAX_FULLBRIGHT_TEXTURES;	// studiomdl's limit is 100 (MAXSTUDIOSKINS)

	for ( i = 0; i < numtextures; i++ )
	{
		savedindex[i] = ptexture[i].index;
		savedflags[i] = ptexture[i].flags;
	}

	for ( pass = 0; pass < 2; pass++ )
	{
		// pass 0: the lit textures (fullbright ones hidden); pass 1: the fullbright textures (the others hidden)
		for ( i = 0; i < numtextures; i++ )
		{
			int fullbright = ( savedflags[i] & STUDIO_NF_FULLBRIGHT ) ? 1 : 0;

			if ( fullbright == pass )
			{
				ptexture[i].index = savedindex[i];
				ptexture[i].flags = savedflags[i];
			}
			else
			{
				ptexture[i].index = (int)m_iHiddenTexture;
				ptexture[i].flags = savedflags[i] | STUDIO_NF_ADDITIVE;
			}
		}

		if ( pass == 1 )
		{
			// full light, the same for every face (the engine's highest). The color is a 0 - 1 scale, as the
			// engine's own lighting sets it: the engine multiplies each vertex light by it, and with a dynamic
			// light near (a muzzle flash) it looks the result up in its 1024-entry gamma table, so a value past
			// 1 drew the texture black
			alight_t full;
			float lightvec[3] = { 0, 0, 0 };

			full.ambientlight = 128;
			full.shadelight = 192;
			full.color[0] = full.color[1] = full.color[2] = 1.0f;
			full.plightvec = lightvec;
			IEngineStudio.StudioSetupLighting( &full );
		}

		StudioRenderFinal( );
	}

	for ( i = 0; i < numtextures; i++ )
	{
		ptexture[i].index = savedindex[i];
		ptexture[i].flags = savedflags[i];
	}

	m_iHiddenTexture = 0;

	// the caller's lighting back
	IEngineStudio.StudioSetupLighting( &m_lighting );
}

/*
====================
StudioRenderFinal_Software

====================
*/
void CStudioModelRenderer::StudioRenderFinal_Software( void )
{
	int i;

	// Note, rendermode set here has effect in SW
	IEngineStudio.SetupRenderer( 0 ); 

	if (m_pCvarDrawEntities->value == 2)
	{
		IEngineStudio.StudioDrawBones( );
	}
	else if (m_pCvarDrawEntities->value == 3)
	{
		IEngineStudio.StudioDrawHulls( );
	}
	else
	{
		for (i=0 ; i < m_pStudioHeader->numbodyparts ; i++)
		{
			IEngineStudio.StudioSetupModel( i, (void **)&m_pBodyPart, (void **)&m_pSubModel );
			IEngineStudio.StudioDrawPoints( );
		}
	}

	if (m_pCvarDrawEntities->value == 4)
	{
		gEngfuncs.pTriAPI->RenderMode( kRenderTransAdd );
		IEngineStudio.StudioDrawHulls( );
		gEngfuncs.pTriAPI->RenderMode( kRenderNormal );
	}

	if (m_pCvarDrawEntities->value == 5)
	{
		IEngineStudio.StudioDrawAbsBBox( );
	}
	
	IEngineStudio.RestoreRenderer();
}

/*
====================
StudioDrawPointsWithout

SBO 2.3: the engine's StudioDrawPoints for the current submodel (StudioSetupModel) without the meshes hide[] names.
Keep the mesh and normal ranges in place (the engine advances its lighting cursor across them), but submit no strips
for those meshes. Restore the shared cache before any shadow or subsequent draw.
====================
*/
void CStudioModelRenderer::StudioDrawPointsWithout( mstudiomodel_t *model, const bool *hide )
{
	if ( model->nummesh > MAXSTUDIOMESHES )
	{
		IEngineStudio.StudioDrawPoints();
		return;
	}

	byte *base = (byte *)m_pStudioHeader;
	mstudiomesh_t *meshes = (mstudiomesh_t *)( base + model->meshindex );
	struct SavedMesh { int index, offset, count; } saved[MAXSTUDIOMESHES];
	int hidden = 0;
	for ( int i = 0; i < model->nummesh; ++i )
	{
		if ( !hide[i] )
			continue;
		mstudiomesh_t &m = meshes[i];
		SavedMesh &item = saved[hidden++];
		item.index = i;
		item.offset = m.triindex;
		item.count = m.numtris;
		// A zero triangle count doubles as an empty strip list.
		m.numtris = 0;
		m.triindex = (int)( (byte *)&m.numtris - base );
	}
	if ( hidden < model->nummesh )
		IEngineStudio.StudioDrawPoints();
	for ( int j = 0; j < hidden; ++j )
	{
		mstudiomesh_t &m = meshes[saved[j].index];
		m.triindex = saved[j].offset;
		m.numtris = saved[j].count;
	}
}

// The two lighting passes hide some materials by substituting a transparent
// additive texture: submit no strips for those materials. Without strips they
// need no blending either, and an additive mesh, even an empty one, leaves the
// engine's flat shading on for the meshes after it: they have no flags here.
void CStudioModelRenderer::StudioDrawLightingPass( int part, int body, unsigned int hidden, int skin )
{
	studiohdr_t *hdr = m_pStudioHeader;
	byte *base = (byte *)hdr;
	mstudiobodyparts_t *bp = (mstudiobodyparts_t *)( base + hdr->bodypartindex ) + part;
	if ( bp->nummodels <= 0 || bp->base <= 0 || body < 0 ||
		skin < 0 || skin >= hdr->numskinfamilies || hdr->numskinref <= 0 )
	{
		IEngineStudio.StudioDrawPoints();
		return;
	}
	mstudiomodel_t *model = (mstudiomodel_t *)( base + bp->modelindex ) + ( body / bp->base ) % bp->nummodels;
	if ( model->nummesh <= 0 || model->nummesh > MAXSTUDIOMESHES )
	{
		IEngineStudio.StudioDrawPoints();
		return;
	}

	mstudiomesh_t *meshes = (mstudiomesh_t *)( base + model->meshindex );
	mstudiotexture_t *textures = (mstudiotexture_t *)( base + hdr->textureindex );
	short *refs = (short *)( base + hdr->skinindex ) + skin * hdr->numskinref;
	bool hide[MAXSTUDIOMESHES];
	int savedflags[MAXSTUDIOMESHES];
	for ( int i = 0; i < model->nummesh; ++i )
	{
		int ref = meshes[i].skinref;
		int t = ref >= 0 && ref < hdr->numskinref ? refs[ref] : -1;
		hide[i] = t >= 0 && t < hdr->numtextures && textures[t].index == (int)hidden;
		if ( hide[i] )
		{
			savedflags[i] = textures[t].flags;
			textures[t].flags = 0;
		}
	}
	StudioDrawPointsWithout( model, hide );
	for ( int i = model->nummesh - 1; i >= 0; --i )	// backwards: meshes can share a texture
	{
		if ( hide[i] )
			textures[ refs[ meshes[i].skinref ] ].flags = savedflags[i];
	}
}

/*
====================
StudioRenderFinal_Hardware

====================
*/
void CStudioModelRenderer::StudioRenderFinal_Hardware( void )
{
	int i;
	int rendermode;

	rendermode = IEngineStudio.GetForceFaceFlags() ? kRenderTransAdd : m_pCurrentEntity->curstate.rendermode;
	IEngineStudio.SetupRenderer( rendermode );
	
	if (m_pCvarDrawEntities->value == 2)
	{
		IEngineStudio.StudioDrawBones();
	}
	else if (m_pCvarDrawEntities->value == 3)
	{
		IEngineStudio.StudioDrawHulls();
	}
	else if ( !StudioDrawBakedProp() )	// SBO 2.0: env_static baked vertex light
	{
		// SBO 2.1: env_entity_glow: a glow target's pose and submodels for the glow pass (not its reflections, nor
		// the glow shell's second draw)
		if ( !m_fMirrorPass && !IEngineStudio.GetForceFaceFlags() )
			EntityGlow_Capture( m_pCurrentEntity, m_pStudioHeader, (const float (*)[3][4])m_pbonetransform );

		for (i=0 ; i < m_pStudioHeader->numbodyparts ; i++)
		{
			IEngineStudio.StudioSetupModel( i, (void **)&m_pBodyPart, (void **)&m_pSubModel );

			if (m_fDoInterp)
			{
				// interpolation messes up bounding boxes.
				m_pCurrentEntity->trivial_accept = 0; 
			}

			IEngineStudio.GL_SetRenderMode( rendermode );
			if ( m_iHiddenTexture && ( !s_shadows || !s_shadows->value ) && rendermode == kRenderNormal )
				StudioDrawLightingPass( i, m_pCurrentEntity->curstate.body, m_iHiddenTexture, m_pCurrentEntity->curstate.skin );
			else
				IEngineStudio.StudioDrawPoints();
			if ( !m_fMirrorPass )	// SBO 2.0: env_mirror: no shadow under a reflection
				IEngineStudio.GL_StudioDrawShadow();
		}
	}

	if ( m_pCvarDrawEntities->value == 4 )
	{
		gEngfuncs.pTriAPI->RenderMode( kRenderTransAdd );
		IEngineStudio.StudioDrawHulls( );
		gEngfuncs.pTriAPI->RenderMode( kRenderNormal );
	}

	IEngineStudio.RestoreRenderer();
}

/*
====================
StudioRenderFinal

====================
*/
void CStudioModelRenderer::StudioRenderFinal(void)
{
	if ( IEngineStudio.IsHardware() )
	{
		StudioRenderFinal_Hardware();
	}
	else
	{
		StudioRenderFinal_Software();
	}
}


/*
====================
StudioPreviewIdle

SBO 2.0: server menus' model preview: the sequence a standing model is shown in (the player models' "look_idle" /
"idle1", else "idle", else the first)
====================
*/
static int StudioPreviewIdle( studiohdr_t *pHdr )
{
	static const char *const names[] = { "look_idle", "idle1", "idle", "deep_idle" };
	mstudioseqdesc_t *pseq = (mstudioseqdesc_t *)( (byte *)pHdr + pHdr->seqindex );

	for ( int n = 0; n < (int)( sizeof( names ) / sizeof( names[0] ) ); n++ )
	{
		for ( int i = 0; i < pHdr->numseq; i++ )
		{
			if ( !stricmp( pseq[i].label, names[n] ) )
				return i;
		}
	}
	return 0;
}

/*
====================
StudioPreviewAddVertices

SBO 2.0: server menus' model preview: the current model's vertices of the given body, posed by the light transforms
(the model space while the rotation matrix is the identity), added to points
====================
*/
static void StudioPreviewAddVertices( studiohdr_t *pHdr, int body, float (*bones)[3][4], std::vector<float> &points )
{
	for ( int b = 0; b < pHdr->numbodyparts; b++ )
	{
		mstudiobodyparts_t *pbodypart = (mstudiobodyparts_t *)( (byte *)pHdr + pHdr->bodypartindex ) + b;
		if ( pbodypart->nummodels <= 0 )
			continue;
		const int index = ( body / ( pbodypart->base > 0 ? pbodypart->base : 1 ) ) % pbodypart->nummodels;
		mstudiomodel_t *psubmodel = (mstudiomodel_t *)( (byte *)pHdr + pbodypart->modelindex ) + index;
		const byte *pvertbone = (const byte *)pHdr + psubmodel->vertinfoindex;
		const vec3_t *pstudioverts = (const vec3_t *)( (const byte *)pHdr + psubmodel->vertindex );
		for ( int i = 0; i < psubmodel->numverts; i++ )
		{
			const int bone = pvertbone[i] < pHdr->numbones ? pvertbone[i] : 0;
			vec3_t v;
			VectorTransform( pstudioverts[i], bones[bone], v );
			points.push_back( v[0] );
			points.push_back( v[1] );
			points.push_back( v[2] );
		}
	}
}

/*
====================
StudioPreviewSetPose

SBO 2.0: server menus' model preview: the base's bones (saved for the layers), then each layer's on them
(StudioMergeBones, as a player's weapon model). drawn: the models are about to be drawn, so the light transforms
lose the preview's small scale (the engine lights the model through their axes: scaled, it was lit flat and dark).
points: the posed vertices of what is drawn are collected (the rotation matrix is the identity then).
====================
*/
void CStudioModelRenderer::StudioPreviewPose( const ServerMenuPreviewDraw &draw, void *pointsOut,
	alight_t *lighting )
{
	cl_entity_t *e = m_pCurrentEntity;
	std::vector<float> *points = (std::vector<float> *)pointsOut;

	m_pRenderModel = draw.base;
	m_pStudioHeader = (studiohdr_t *)IEngineStudio.Mod_Extradata( m_pRenderModel );
	IEngineStudio.StudioSetHeader( m_pStudioHeader );
	IEngineStudio.SetRenderModel( m_pRenderModel );
	e->model = draw.base;
	e->curstate.body = draw.baseBody;
	e->curstate.skin = draw.baseSkin;
	e->curstate.sequence = m_iPreviewBaseSequence;
	e->latched.prevsequence = m_iPreviewBaseSequence;

	StudioSetupBones( );
	if ( lighting )
		StudioPreviewUnscaleLight( );
	StudioSaveBones( );

	if ( draw.drawBase )
	{
		if ( points )
			StudioPreviewAddVertices( m_pStudioHeader, draw.baseBody, (*m_plighttransform), *points );
		if ( lighting )
		{
			m_nTopColor = e->curstate.colormap & 0xFF;
			m_nBottomColor = ( e->curstate.colormap & 0xFF00 ) >> 8;
			IEngineStudio.StudioSetRemapColors( m_nTopColor, m_nBottomColor );
			StudioRenderModel( );
		}
	}

	for ( int n = 0; n < draw.layers; n++ )
	{
		model_t *pLayer = draw.layerModel[n];
		studiohdr_t *pHdr = (studiohdr_t *)IEngineStudio.Mod_Extradata( pLayer );
		if ( !pHdr || pHdr->numbodyparts == 0 || pHdr->numseq <= 0 )
			continue;

		m_pStudioHeader = pHdr;
		m_pRenderModel = pLayer;
		IEngineStudio.StudioSetHeader( m_pStudioHeader );
		IEngineStudio.SetRenderModel( m_pRenderModel );
		e->model = pLayer;
		e->curstate.body = draw.layerBody[n];
		e->curstate.skin = draw.layerSkin[n];
		e->curstate.sequence = ( draw.layerSequence[n] >= 0 && draw.layerSequence[n] < pHdr->numseq )
			? draw.layerSequence[n] : 0;
		e->latched.prevsequence = e->curstate.sequence;

		StudioMergeBones( pLayer );
		if ( lighting )
			StudioPreviewUnscaleLight( );
		if ( points )
			StudioPreviewAddVertices( pHdr, draw.layerBody[n], (*m_plighttransform), *points );
		if ( lighting )
		{
			IEngineStudio.StudioSetupLighting( lighting );
			StudioRenderModel( );
		}
	}

	e->model = draw.base;
	e->curstate.body = draw.baseBody;
	e->curstate.skin = draw.baseSkin;
	e->curstate.sequence = m_iPreviewBaseSequence;
	e->latched.prevsequence = m_iPreviewBaseSequence;
	m_pRenderModel = draw.base;
	m_pStudioHeader = (studiohdr_t *)IEngineStudio.Mod_Extradata( m_pRenderModel );
	IEngineStudio.StudioSetHeader( m_pStudioHeader );
	IEngineStudio.SetRenderModel( m_pRenderModel );
}

/*
====================
StudioPreviewUnscaleLight

SBO 2.0: server menus' model preview: unit axes for the light transforms (StudioUnscaleLightTransforms for the
preview's own scale, which is in the rotation matrix, not in curstate.scale)
====================
*/
void CStudioModelRenderer::StudioPreviewUnscaleLight( void )
{
	for ( int i = 0; i < m_pStudioHeader->numbones; i++ )
	{
		float (*m)[4] = (*m_plighttransform)[i];
		for ( int c = 0; c < 3; c++ )
		{
			const float len = sqrt( m[0][c] * m[0][c] + m[1][c] * m[1][c] + m[2][c] * m[2][c] );
			if ( len < 0.000001f )
				continue;
			for ( int r = 0; r < 3; r++ )
				m[r][c] /= len;
		}
	}
}

/*
====================
StudioDrawPreview

SBO 2.0: server menus' model preview (server_menu_preview.h, docs/SERVER_MENUS.md). The preview's entity (the big
preview's or a card's): its base model (the player's own model, or an item's player model) facing the view and
turned by the player, with up to three models on its bones (costumes), or a card's costume piece alone on the
player's bones (as worn: the piece's own root bone points anywhere). It is placed 10 units in front of the eye,
small, so no wall the player stands at covers it, and fitted into its frame from its posed vertices so that no turn
takes it out: its height and its widest reach from the turning axis, with the perspective of its nearest point.
Behind it the frame's backer: hardware renderer, the frame cleared to the backer color and to the backer plane's
depth, the model cut to the frame (server_menu_preview_gl.cpp); software renderer, a TriAPI quad.
====================
*/
int CStudioModelRenderer::StudioDrawPreview( int flags )
{
	alight_t lighting;
	vec3_t dir;
	ServerMenuPreviewDraw draw;

	if ( !( flags & STUDIO_RENDER ) || !ServerMenuPreview_GetDraw( IEngineStudio.GetCurrentEntity(), draw ) )
		return 0;
	if ( draw.frame.x1 <= draw.frame.x0 || draw.frame.y1 <= draw.frame.y0 )
		return 0;

	m_pCurrentEntity = IEngineStudio.GetCurrentEntity();
	IEngineStudio.GetTimes( &m_nFrameCount, &m_clTime, &m_clOldTime );
	IEngineStudio.GetViewInfo( m_vRenderOrigin, m_vUp, m_vRight, m_vNormal );
	IEngineStudio.GetAliasScale( &m_fSoftwareXScale, &m_fSoftwareYScale );
	m_pPlayerInfo = NULL;

	cl_entity_t *e = m_pCurrentEntity;
	m_pRenderModel = draw.base;
	m_pStudioHeader = (studiohdr_t *)IEngineStudio.Mod_Extradata( m_pRenderModel );
	if ( !m_pStudioHeader || m_pStudioHeader->numbodyparts == 0 || m_pStudioHeader->numseq <= 0 )
		return 0;
	IEngineStudio.StudioSetHeader( m_pStudioHeader );
	IEngineStudio.SetRenderModel( m_pRenderModel );

	// standing still, looking ahead, looping its idle
	m_iPreviewBaseSequence = ( draw.baseSequence >= 0 && draw.baseSequence < m_pStudioHeader->numseq )
		? draw.baseSequence : StudioPreviewIdle( m_pStudioHeader );
	e->model = draw.base;
	e->curstate.body = draw.baseBody;
	e->curstate.skin = draw.baseSkin;
	e->curstate.colormap = draw.colormap;
	e->curstate.sequence = m_iPreviewBaseSequence;
	e->curstate.frame = 0;
	e->curstate.animtime = 0;
	e->curstate.framerate = 1.0f;
	e->curstate.scale = 1.0f;
	e->curstate.movetype = MOVETYPE_NONE;
	e->curstate.rendermode = kRenderNormal;
	e->curstate.renderfx = kRenderFxNone;
	e->curstate.renderamt = 255;
	for ( int i = 0; i < 4; i++ )
	{
		e->curstate.controller[i] = 127;
		e->latched.prevcontroller[i] = 127;
	}
	e->curstate.blending[0] = e->curstate.blending[1] = 127;
	e->latched.prevblending[0] = e->latched.prevblending[1] = 127;
	e->latched.prevsequence = e->curstate.sequence;
	e->latched.sequencetime = 0;
	e->mouth.mouthopen = 0;
	VectorClear( e->angles );
	VectorClear( e->curstate.angles );

	float (*m)[4] = (*m_protationmatrix);

	// the posed vertices' box, once per model / body / sequence: the models' own sequence boxes do not fit them
	// (the costume models' are the whole outfit's or empty)
	ServerMenuPreviewBounds bounds;
	if ( !ServerMenuPreview_FindBounds( draw, bounds ) )
	{
		static std::vector<float> points;
		points.clear();
		for ( int i = 0; i < 3; i++ )
		{
			for ( int j = 0; j < 4; j++ )
				m[i][j] = ( i == j ) ? 1.0f : 0.0f;
		}
		StudioPreviewPose( draw, &points, NULL );
		if ( points.size() < 3 )
		{
			bounds.mins[0] = bounds.mins[1] = -16; bounds.mins[2] = 0;
			bounds.maxs[0] = bounds.maxs[1] = 16; bounds.maxs[2] = 72;
		}
		else
		{
			VectorCopy( &points[0], bounds.mins );
			VectorCopy( &points[0], bounds.maxs );
			for ( size_t p = 3; p + 2 < points.size(); p += 3 )
			{
				for ( int i = 0; i < 3; i++ )
				{
					bounds.mins[i] = fminf( bounds.mins[i], points[p + i] );
					bounds.maxs[i] = fmaxf( bounds.maxs[i], points[p + i] );
				}
			}
		}
		const float cx = ( bounds.mins[0] + bounds.maxs[0] ) * 0.5f, cy = ( bounds.mins[1] + bounds.maxs[1] ) * 0.5f;
		float r2 = 0.0f;
		for ( size_t p = 0; p + 2 < points.size(); p += 3 )
			r2 = fmaxf( r2, ( points[p] - cx ) * ( points[p] - cx ) + ( points[p + 1] - cy ) * ( points[p + 1] - cy ) );
		bounds.radius = points.size() < 3 ? 16.0f : sqrtf( r2 );
		ServerMenuPreview_StoreBounds( draw, bounds );
	}
	const float tall = fmaxf( bounds.maxs[2] - bounds.mins[2], 0.5f );
	const float reach = fmaxf( bounds.radius, 0.25f );

	// the view's field of view: the engine keeps the vertical one of the 4:3 screen and widens the horizontal one
	const float dist = 10.0f;
	const float tanY = tanf( draw.fov * 0.5f * (float)M_PI / 180.0f ) * 0.75f;
	const float tanX = tanY * draw.aspect;

	// the frame's half size in world units at the distance, with a margin; the scale s keeps the model inside it at
	// any turn: a half extent a whose nearest point is reach * s nearer shows as a * s * dist / ( dist - reach * s )
	const float margin = 0.9f;
	const float halfH = ( draw.frame.y1 - draw.frame.y0 ) * dist * tanY * margin;
	const float halfW = ( draw.frame.x1 - draw.frame.x0 ) * dist * tanX * margin;
	const float sH = halfH * dist / ( tall * 0.5f * dist + halfH * reach );
	const float sW = halfW * dist / ( reach * dist + halfW * reach );
	const float scale = fminf( sH, sW );
	const float centerX = ( draw.frame.x0 + draw.frame.x1 ) * 0.5f, centerY = ( draw.frame.y0 + draw.frame.y1 ) * 0.5f;

	vec3_t target;
	for ( int i = 0; i < 3; i++ )
	{
		target[i] = m_vRenderOrigin[i] + m_vNormal[i] * dist
			+ m_vRight[i] * ( ( 2.0f * centerX - 1.0f ) * dist * tanX )
			+ m_vUp[i] * ( ( 1.0f - 2.0f * centerY ) * dist * tanY );
	}

	// the model's axes: forward towards the eye, turned by the player around the view's up; up is the view's up
	const float yaw = draw.yaw * (float)M_PI / 180.0f;
	vec3_t fwd, left, up;
	for ( int i = 0; i < 3; i++ )
	{
		fwd[i] = -m_vNormal[i] * cosf( yaw ) + m_vRight[i] * sinf( yaw );
		up[i] = m_vUp[i];
	}
	CrossProduct( up, fwd, left );

	for ( int i = 0; i < 3; i++ )
	{
		m[i][0] = fwd[i] * scale;
		m[i][1] = left[i] * scale;
		m[i][2] = up[i] * scale;
	}
	vec3_t center, origin;
	for ( int i = 0; i < 3; i++ )
		center[i] = ( bounds.mins[i] + bounds.maxs[i] ) * 0.5f;
	for ( int i = 0; i < 3; i++ )
		origin[i] = target[i] - ( m[i][0] * center[0] + m[i][1] * center[1] + m[i][2] * center[2] );

	// software renderer: the view transform as StudioSetUpTransform( 0 ) makes it
	if ( !IEngineStudio.IsHardware() )
	{
		static float viewmatrix[3][4];

		VectorCopy( m_vRight, viewmatrix[0] );
		VectorCopy( m_vUp, viewmatrix[1] );
		VectorInverse( viewmatrix[1] );
		VectorCopy( m_vNormal, viewmatrix[2] );

		m[0][3] = origin[0] - m_vRenderOrigin[0];
		m[1][3] = origin[1] - m_vRenderOrigin[1];
		m[2][3] = origin[2] - m_vRenderOrigin[2];

		ConcatTransforms( viewmatrix, (*m_protationmatrix), (*m_paliastransform) );
	}
	m[0][3] = origin[0];
	m[1][3] = origin[1];
	m[2][3] = origin[2];

	VectorCopy( origin, e->origin );
	VectorCopy( origin, e->curstate.origin );

	(*m_pModelsDrawn)++;
	(*m_pStudioModelCount)++; // render data cache cookie

	// the backer just behind the model's farthest point
	const float backerDist = dist + reach * scale * 1.05f + 0.05f;
	// the GL scissor and backer clear on the hardware renderer only (the software renderer draws into its own buffer,
	// not through a GL context that may be current): the software renderer gets the TriAPI backer
	const bool clipped = IEngineStudio.IsHardware() && ServerMenuPreviewGL_Begin( draw.clip.x0, draw.clip.y0,
		draw.clip.x1, draw.clip.y1, draw.backer, backerDist );
	if ( !clipped )
		StudioPreviewBacker( draw, backerDist, tanX, tanY );

	// lit as the place the player stands at
	lighting.plightvec = dir;
	IEngineStudio.StudioDynamicLight( e, &lighting );
	IEngineStudio.StudioEntityLight( &lighting );
	StudioSetupLighting( &lighting );

	StudioPreviewPose( draw, NULL, &lighting );

	if ( clipped )
		ServerMenuPreviewGL_End( draw.slot, gEngfuncs.GetClientTime() );	// its frame copied for the window's card
	return 1;
}

/*
====================
StudioPreviewBacker

SBO 2.0: server menus' model preview, software renderer: the backer as a TriAPI quad covering the frame at the
backer's distance (the stock white sprite, drawn in the backer's color)
====================
*/
void CStudioModelRenderer::StudioPreviewBacker( const ServerMenuPreviewDraw &draw, float backerDist, float tanX,
	float tanY )
{
	static model_t *s_pWhite = NULL;
	if ( !s_pWhite )
		s_pWhite = IEngineStudio.Mod_ForName( "sprites/white.spr", 0 );
	if ( !s_pWhite || !gEngfuncs.pTriAPI )
		return;

	vec3_t corner[4];
	const float fx[4] = { draw.frame.x0, draw.frame.x1, draw.frame.x1, draw.frame.x0 };
	const float fy[4] = { draw.frame.y0, draw.frame.y0, draw.frame.y1, draw.frame.y1 };
	for ( int c = 0; c < 4; c++ )
	{
		for ( int i = 0; i < 3; i++ )
		{
			corner[c][i] = m_vRenderOrigin[i] + m_vNormal[i] * backerDist
				+ m_vRight[i] * ( ( 2.0f * fx[c] - 1.0f ) * backerDist * tanX )
				+ m_vUp[i] * ( ( 1.0f - 2.0f * fy[c] ) * backerDist * tanY );
		}
	}

	triangleapi_t *tri = gEngfuncs.pTriAPI;
	tri->SpriteTexture( s_pWhite, 0 );
	tri->RenderMode( kRenderTransColor );
	tri->CullFace( TRI_NONE );
	tri->Color4ub( draw.backer[0], draw.backer[1], draw.backer[2], 255 );
	tri->Brightness( 1.0f );
	tri->Begin( TRI_QUADS );
	const float st[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
	for ( int c = 0; c < 4; c++ )
	{
		tri->TexCoord2f( st[c][0], st[c][1] );
		tri->Vertex3fv( corner[c] );
	}
	tri->End( );
	tri->RenderMode( kRenderNormal );
}
