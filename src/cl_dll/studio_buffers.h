//=========================================================
// SBO 2.4: monsters, players, their weapons and other moving studio models drawn from OpenGL buffers
// (studio_buffers.cpp).
//=========================================================

#if !defined( STUDIO_BUFFERS_H )
#define STUDIO_BUFFERS_H

void StudioBuffers_Reset( void );		// a new map: its models are others
void StudioBuffers_ViewStart( void );	// V_CalcRefdef: the entities of a view come next
// the models collected since then are drawn; the ones after it are left to the engine
void StudioBuffers_ViewEnd( void );
// a model that is in the engine's cache, for the entity of StaticPropsDraw_End on a map without props; NULL: none yet
struct model_s *StudioBuffers_AnyModel( void );

#endif // STUDIO_BUFFERS_H
