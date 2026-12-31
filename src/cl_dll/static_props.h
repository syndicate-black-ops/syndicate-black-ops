//=========================================================
// SBO 2.0 env_static, client side (static_props.cpp, docs/ENV_STATIC.md): the props the server sends in the
// "StaticProp" message, drawn as client-only entities every frame (HUD_CreateEntities).
//=========================================================

#if !defined( STATIC_PROPS_CLIENT_H )
#define STATIC_PROPS_CLIENT_H

void StaticProps_Init( void );			// hooks the message
void StaticProps_Preload( void );		// InitHUD: loads the map's large models before its props arrive
void StaticProps_Reset( void );			// VidInit: a new map or server has no props until the server sends them
void StaticProps_CreateEntities( void );	// HUD_CreateEntities: the frame's props
// SBO 2.3: a view is drawn from here now, its 3D sky first: the frame's main view, or the second one (a spectator's
// inset, the Game Master's window)
// or what a camera sees (camera_feed.cpp), before both
#define STATICPROPS_VIEW_MAIN	0
#define STATICPROPS_VIEW_SECOND	1
#define STATICPROPS_VIEW_FEED	2
void StaticProps_SetView( const float *org, int view );
void StaticProps_FeedDone( void );	// a camera's view is drawn, and no other one yet
// of the view being drawn (static_props_draw.cpp): is it in one of the prop's zones and near enough to it, and does its
// PVS hold a leaf that this box reaches?
bool StaticProps_InReach( int id );
bool StaticProps_InPVS( const float *mins, const float *maxs );
bool StaticProps_PropInPVS( const struct cl_entity_s *ent, bool sky, const float *mins, const float *maxs );
void StaticProps_Eye( int id, float *eye );	// and where it sees the prop from
// SBO 2.3: a prop that the engine draws and the view being drawn does not show (the engine draws the entities of a
// frame in each of its views)
bool StaticProps_IsHidden( const struct cl_entity_s *ent );
// SBO 2.0 info_light_origin: the point a prop is lit from (FALSE: not a prop, or lit as usual)
BOOL StaticProps_LightOrigin( const struct cl_entity_s *ent, float *out );
// SBO 2.1: a prop flagged "In the 3D sky": drawn in the env_sky pass only
bool StaticProps_IsSkyProp( const struct cl_entity_s *ent );
// SBO 2.3: view.cpp V_SkyViewDone, right after the main view's sky pass: which sky props its PVS holds
void StaticProps_SkyPassDone( void );
// SBO 2.0 baked vertex light (static_props_light.cpp): the baked colors of the prop this entity draws (hdr: its model's
// studiohdr_t); NULL: not a prop, or no matching bake
const unsigned char *StaticProps_BakedLight( const struct cl_entity_s *ent, const void *hdr );

#endif // STATIC_PROPS_CLIENT_H
