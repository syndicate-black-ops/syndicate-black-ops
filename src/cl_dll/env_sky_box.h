//=========================================================
// SBO 2.1 env_sky: the map's 2D skybox on the env_sky faces while no sky room is drawn (env_sky_box.cpp).
// docs/ENV_SKY.md.
//=========================================================

#if !defined( ENV_SKY_BOX_H )
#define ENV_SKY_BOX_H

// HUD_DrawNormalTriangles: on a map with an env_sky, while no sky room is drawn (the 3D sky is off, a demo is recorded or
// played, or the software renderer), the 2D skybox where the view drew nothing
void EnvSkyBox_Draw( void );

// HUD_DrawNormalTriangles in the sky pass: while the env_sky that is on has a sky fog, its 2D skybox fogged too
void EnvSkyBox_DrawSkyFog( void );

// SBO 2.3: true at the end of the sky pass (HUD_DrawTransparentTriangles): the engine's beams and particles drawn
// after it are not shown in the sky; false at the start of the view's own pass (view.cpp V_SkyViewDone)
void EnvSkyBox_MaskSkyPassEnd( bool bMask );

#endif // ENV_SKY_BOX_H
