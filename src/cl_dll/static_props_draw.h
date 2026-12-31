//=========================================================
// SBO 2.3 env_static: the props that stand still are drawn from OpenGL buffers (static_props_draw.cpp).
//=========================================================

#if !defined( STATIC_PROPS_DRAW_H )
#define STATIC_PROPS_DRAW_H

void StaticPropsDraw_VidInit( void );		// a new map, or the video was started again
void StaticPropsDraw_Reset( void );			// the props are gone: gives everything back
void StaticPropsDraw_Changed( int id );		// the server sent this prop

// Every frame, by StaticProps_CreateEntities: Begin, then Add for each prop (mins, maxs: the box of its visibility test),
// then End. Add is false for a prop that has to be handed to the engine; End hands it one entity that stands for all the
// others. Each view then draws those of them that it shows.
void StaticPropsDraw_Begin( void );
bool StaticPropsDraw_Add( int id, struct cl_entity_s *ent, bool sky, const float *mins, const float *maxs );
void StaticPropsDraw_End( void );

// is this the entity of StaticPropsDraw_End? CStudioModelRenderer::StudioDrawStaticProps draws the props then
bool StaticPropsDraw_IsList( const struct cl_entity_s *ent );

// For the models that are no props (studio_buffers.cpp): can models be drawn from buffers in this frame, and does an entity
// light reach one at this point?
bool StaticPropsDraw_Active( void );
bool StaticPropsDraw_EntityLightAt( const float *origin, double time );

#endif // STATIC_PROPS_DRAW_H
