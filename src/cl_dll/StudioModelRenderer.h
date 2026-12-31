//========= Copyright © 1996-2002, Valve LLC, All rights reserved. ============
//
// Purpose: 
//
// $NoKeywords: $
//=============================================================================

#if !defined ( STUDIOMODELRENDERER_H )
#define STUDIOMODELRENDERER_H
#if defined( _WIN32 )
#pragma once
#endif

/*
====================
CStudioModelRenderer

====================
*/
class CStudioModelRenderer
{
public:
	// Construction/Destruction
	CStudioModelRenderer( void );
	virtual ~CStudioModelRenderer( void );

	// Initialization
	virtual void Init( void );

public:  
	// Public Interfaces
	virtual int StudioDrawModel ( int flags );
	virtual int StudioDrawPlayer ( int flags, struct entity_state_s *pplayer );
	// SBO 2.0: server menus' model preview (server_menu_preview.h)
	int StudioDrawPreview ( int flags );
	void StudioPreviewPose ( const struct ServerMenuPreviewDraw &draw, void *points, alight_t *lighting );
	void StudioPreviewUnscaleLight ( void );
	void StudioPreviewBacker ( const struct ServerMenuPreviewDraw &draw, float backerDist, float tanX, float tanY );
	int m_iPreviewBaseSequence = 0;

public:
	// Local interfaces
	//

	// Look up animation data for sequence
	virtual mstudioanim_t *StudioGetAnim ( model_t *m_pSubModel, mstudioseqdesc_t *pseqdesc );

	// Interpolate model position and angles and set up matrices
	virtual void StudioSetUpTransform (int trivial_accept);

	// Set up model bone positions
	virtual void StudioSetupBones ( void );	

	// Find final attachment points
	virtual void StudioCalcAttachments ( void );

	// SBO 2.0: the attachments of an entity the renderer does not draw this frame (studio_attachments.h)
	void StudioComputeAttachments( cl_entity_t *ent );
	bool StudioAttachmentModelSpace( cl_entity_t *ent, int n, float *out );	// SBO 2.0 movewith
	
	// Save bone matrices and names
	virtual void StudioSaveBones( void );

	// Merge cached bones with current bones for model
	virtual void StudioMergeBones ( model_t *m_pSubModel );

	// Determine interpolation fraction
	virtual float StudioEstimateInterpolant( void );

	// Determine current frame for rendering
	virtual float StudioEstimateFrame ( mstudioseqdesc_t *pseqdesc );

	// Apply special effects to transform matrix
	virtual void StudioFxTransform( cl_entity_t *ent, float transform[3][4] );

	// SBO 2.0: model scale (the entity's "scale" key; docs/MODEL_SCALE.md)
	float StudioModelScale( void );
	void StudioUnscaleLightTransforms( void );
	void StudioScaleHead( int iPlayer );	// SBO 2.0: a player's head scale (head_scale.cpp)
	int StudioCheckBBoxScaled( void );

	// Spherical interpolation of bones
	virtual void StudioSlerpBones ( vec4_t q1[], float pos1[][3], vec4_t q2[], float pos2[][3], float s );

	// Compute bone adjustments ( bone controllers )
	virtual void StudioCalcBoneAdj ( float dadt, float *adj, const byte *pcontroller1, const byte *pcontroller2, byte mouthopen );

	// Get bone quaternions
	virtual void StudioCalcBoneQuaterion ( int frame, float s, mstudiobone_t *pbone, mstudioanim_t *panim, float *adj, float *q );

	// Get bone positions
	virtual void StudioCalcBonePosition ( int frame, float s, mstudiobone_t *pbone, mstudioanim_t *panim, float *adj, float *pos );

	// Compute rotations
	virtual void StudioCalcRotations ( float pos[][3], vec4_t *q, mstudioseqdesc_t *pseqdesc, mstudioanim_t *panim, float f );

	// Send bones and verts to renderer
	virtual void StudioRenderModel ( void );

	// Finalize rendering
	virtual void StudioRenderFinal (void);
	
	// GL&D3D vs. Software renderer finishing functions
	virtual void StudioRenderFinal_Software ( void );
	virtual void StudioRenderFinal_Hardware ( void );
	// SBO 2.3: the engine's StudioDrawPoints without the submodel's meshes that hide[] names
	void StudioDrawPointsWithout ( mstudiomodel_t *model, const bool *hide );
	// one of StudioRenderFullbright's passes: a body part without the meshes whose texture is hidden
	void StudioDrawLightingPass ( int part, int body, unsigned int hidden, int skin );
	// SBO 2.0: env_static baked vertex light (static_props_light.cpp): the colors the current env_static is drawn with
	// (OpenGL) and the header with its textures; NULL: the engine draws it
	const unsigned char *StudioBakedLight ( studiohdr_t **pptexhdr );
	// draws it with these colors, each mesh by the flags of its texture; 0: not drawn, the engine draws it
	int StudioDrawBakedProp ( void );
	void StudioDrawBakedMesh ( const struct sps_mesh_t &m, const mstudiotexture_t *tex, const unsigned char *rgb );
	// its meshes with one kind of light (SPS_LIGHT_*), drawn by the engine
	void StudioDrawBakedMeshes ( studiohdr_t *texhdr, int light );
	// its dynamic and entity lights, added by the engine in an additive pass
	void StudioDrawBakedPropDynamic ( studiohdr_t *texhdr, bool elight );
	// a submodel's vertices with the current bones, for StudioDrawBakedMesh
	void StudioBakedVerts ( const mstudiomodel_t *submodel );
	void StudioDrawStaticMesh ( const studiohdr_t *texhdr, int part, int index, bool engineLight );
	// SBO 2.4: the current model with its bones and light, drawn from OpenGL buffers at the end of the view
	// (studio_buffers.cpp); false: the engine has to draw it
	bool StudioDrawFromBuffers ( void );
	// SBO 2.3: env_statics that stand still, drawn from OpenGL buffers (static_props_draw.cpp)
	int StudioDrawStaticProps ( int flags );
	studiohdr_t *StudioStaticPropPose ( cl_entity_t *ent );
	int StudioMeasureStaticProp ( struct static_draw_t *d, const studiohdr_t *texhdr, int *triangles );
	bool StudioBuildStaticProp ( struct static_draw_t *d );
	bool StudioBuildMovingProp ( struct static_draw_t *d, const studiohdr_t *texhdr );
	bool StudioPoseMovingProp ( struct static_draw_t *d, const struct static_prop_gamma_t &gamma, const float planes[5][4], int *points );
	void StudioDrawMovingProp ( struct static_draw_t *d );
	void StudioColorStaticProp ( struct static_draw_t *d, const struct static_prop_gamma_t &gamma );
	bool StudioAddLightStaticProp ( struct static_draw_t *d, const struct static_prop_gamma_t &gamma, int ambient, int shade );
	bool StudioLightStaticProp ( struct static_draw_t *d, bool dynamic );
	void StudioDrawStaticProp ( struct static_draw_t *d );
	void StudioDrawStaticMirrors ( struct static_draw_t *d, unsigned int mirrors );
	void StudioDrawStaticChrome ( struct static_draw_t *d, const struct sps_group_t *group, bool added );

	// Player specific data
	// Determine pitch and blending amounts for players
	virtual void StudioPlayerBlend ( mstudioseqdesc_t *pseqdesc, int *pBlend, float *pPitch );

	// Estimate gait frame for player
	virtual void StudioEstimateGait ( entity_state_t *pplayer );

	// Process movement of player
	virtual void StudioProcessGait ( entity_state_t *pplayer );

	// SBO 2.0: fullbright model textures (STUDIO_NF_FULLBRIGHT, docs/MODEL_FULLBRIGHT.md)
	// The engine's StudioSetupLighting, keeping a copy for StudioRenderFullbright to put back
	virtual void StudioSetupLighting ( alight_t *plighting );
	// The current header has a fullbright texture and the renderer can draw it (OpenGL)
	virtual int StudioHasFullbright ( void );
	// StudioRenderFinal in two passes: lit without the fullbright textures, then only those at full light
	virtual void StudioRenderFullbright ( void );
	// SBO 2.0: env_mirror (Spirit of Half-Life, G-Cont; cl_dll/mirror.cpp, docs/ENV_MIRROR.md)
	// The mirrors that reflect the current entity for this view: fills m_iMirrorList, returns their number
	virtual int StudioFindMirrors ( int player );
	// Reflect the current bone transforms across a mirror's plane
	virtual void StudioMirrorBones ( const struct sbo_mirror_t *pMirror );
	// Draw the current entity's reflections (after StudioSaveBones; the player's weapon model with his)
	virtual void StudioDrawMirrorCopies ( int nMirrors, alight_t *plighting, model_t *pweaponmodel );

public:

	// Client clock
	double			m_clTime;				
	// Old Client clock
	double			m_clOldTime;			

	// Do interpolation?
	int				m_fDoInterp;			
	// Do gait estimation?
	int				m_fGaitEstimation;		

	// Current render frame #
	int				m_nFrameCount;

	// Cvars that studio model code needs to reference
	//
	// Use high quality models?
	cvar_t			*m_pCvarHiModels;	
	// Developer debug output desired?
	cvar_t			*m_pCvarDeveloper;
	// Draw entities bone hit boxes, etc?
	cvar_t			*m_pCvarDrawEntities;

	// The entity which we are currently rendering.
	cl_entity_t		*m_pCurrentEntity;		

	// The model for the entity being rendered
	model_t			*m_pRenderModel;

	// Player info for current player, if drawing a player
	player_info_t	*m_pPlayerInfo;

	// The index of the player being drawn
	int				m_nPlayerIndex;

	// The player's gait movement
	float			m_flGaitMovement;

	// Pointer to header block for studio model data
	studiohdr_t		*m_pStudioHeader;
	
	// Pointers to current body part and submodel
	mstudiobodyparts_t *m_pBodyPart;
	mstudiomodel_t	*m_pSubModel;

	// Palette substition for top and bottom of model
	int				m_nTopColor;			
	int				m_nBottomColor;

	//
	// Sprite model used for drawing studio model chrome
	model_t			*m_pChromeSprite;

	// Caching
	// Number of bones in bone cache
	int				m_nCachedBones; 
	// Names of cached bones
	char			m_nCachedBoneNames[ MAXSTUDIOBONES ][ 32 ];
	// Cached bone & light transformation matrices
	float			m_rgCachedBoneTransform [ MAXSTUDIOBONES ][ 3 ][ 4 ];
	float			m_rgCachedLightTransform[ MAXSTUDIOBONES ][ 3 ][ 4 ];

	// Software renderer scale factors
	float			m_fSoftwareXScale, m_fSoftwareYScale;

	// Current view vectors and render origin
	float			m_vUp[ 3 ];
	float			m_vRight[ 3 ];
	float			m_vNormal[ 3 ];

	float			m_vRenderOrigin[ 3 ];
	
	// Model render counters ( from engine )
	int				*m_pStudioModelCount;
	int				*m_pModelsDrawn;

	// Matrices
	// Model to world transformation
	float			(*m_protationmatrix)[ 3 ][ 4 ];	
	// Model to view transformation
	float			(*m_paliastransform)[ 3 ][ 4 ];	

	// Concatenated bone and light transforms
	float			(*m_pbonetransform) [ MAXSTUDIOBONES ][ 3 ][ 4 ];
	float			(*m_plighttransform)[ MAXSTUDIOBONES ][ 3 ][ 4 ];

	// SBO 2.0: fullbright model textures: the lighting last set up (StudioSetupLighting) and its light vector
	alight_t		m_lighting;
	float			m_vLightVec[ 3 ];
	// The GL texture that hides a mesh in a pass (studio_fullbright_gl.cpp), 0: no fullbright pass
	unsigned int	m_iHiddenTexture;
	// SBO 2.0: env_mirror
	// Drawing the first-person copy of the view player: his reflections only (cl_dll/mirror.cpp)
	int				m_fMirrorOnly;
	// Drawing a reflection (no shadow)
	int				m_fMirrorPass;
	// The mirrors StudioFindMirrors found (indices for Mirror_Get)
	int				m_iMirrorList[ 32 ];
	int				m_iMirrorDrawn;		// while m_fMirrorPass is set: the one of them that is drawn
};

// The engine's light sample for an entity, from its info_light_origin when it has one; rotation: the engine's rotation
// matrix, with the entity's origin
void StudioDynamicLight_LightOrigin ( cl_entity_t *ent, alight_t *lighting, float (*rotation)[3][4] );

#endif // STUDIOMODELRENDERER_H