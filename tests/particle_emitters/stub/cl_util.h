// Stub for tests/particle_emitters
#ifndef PE_STUB_CL_UTIL_H
#define PE_STUB_CL_UTIL_H
#define VectorSubtract( a, b, c ) { ( c )[0] = ( a )[0] - ( b )[0]; ( c )[1] = ( a )[1] - ( b )[1]; ( c )[2] = ( a )[2] - ( b )[2]; }
inline void VectorClear( float *a ) { a[0] = a[1] = a[2] = 0; }
void VectorMA( const float *veca, float scale, const float *vecb, float *vecc );
void AngleVectors( const float *angles, float *forward, float *right, float *up );
#endif
