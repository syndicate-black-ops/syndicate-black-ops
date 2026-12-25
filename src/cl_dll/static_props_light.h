//=========================================================
// SBO 2.0 env_static baked vertex light (static_props_light.cpp): the per-vertex colors that
// scripts/bake_prop_lighting.py writes to maps/<map>.vlt, and the OpenGL drawing that uses them.
//=========================================================

#if !defined( STATIC_PROPS_LIGHT_H )
#define STATIC_PROPS_LIGHT_H

void StaticPropLight_Reset( void );	// VidInit: the file of the next map is read when a prop is first drawn

// the baked colors of prop id (3 bytes RGB per triangle-command vertex entry, draw order); NULL when the map has no
// file, the file is for another build of the map, or its record does not match the prop (model, origin, body, and the
// entries of hdr, the model's studiohdr_t)
const unsigned char *StaticPropLight_Find( int id, const char *model, const float *origin, int body, const void *hdr );

// what the props' light is drawn as with the current gamma, lightgamma and brightness
struct static_prop_gamma_t
{
	const unsigned char	*baked;	// [256]: a baked color
	const int			*model;	// [SPS_GAMMA_ENTRIES]: the engine's light gamma table (static_props_studio.h)
	int					made;	// another number each time the tables are made again
};
void StaticPropLight_Gamma( static_prop_gamma_t *out );

// the header (studiohdr_t) with a model's textures: hdr, its own, or that of <model>T.mdl; NULL: there is none
void *StaticPropLight_TextureHeader( struct model_s *model, void *hdr );

// Dynamic light on a baked prop: what the engine's light sample for it has above the lowest it has been. True when it
// is enough to be drawn (StudioDrawBakedPropDynamic)
bool StaticPropLight_Dynamic( int id, float ambient, float shade, float *dynAmbient, float *dynShade );

#endif // STATIC_PROPS_LIGHT_H
