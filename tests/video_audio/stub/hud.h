// The part of hud.h that worldscreen_video.cpp uses (tests/video_audio)
#pragma once
typedef unsigned char byte;
typedef float vec3_t[3];
struct TestEngine
{
	byte *(*COM_LoadFile)( char *path, int usehunk, int *length );
	void (*COM_FreeFile)( void *buffer );
	float (*GetClientTime)( void );
	void (*pfnAngleVectors)( const float *angles, float *forward, float *right, float *up );
	float (*pfnGetCvarFloat)( const char *name );
};
extern TestEngine gEngfuncs;
