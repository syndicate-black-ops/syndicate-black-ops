//=========================================================
// SBO 2.0: the sound of videos (video_audio.cpp, docs/VIDEO_PLAYER.md): game_playvideo's and the world screens'. Each
// has an SDL2 output of its own, fed from the main thread (SDL_QueueAudio). SDL2 is the engine's: HL25 loads it on
// Windows (SDL2.dll) and on Linux (libSDL2-2.0.so.0); its functions are looked up at run time, so nothing new is
// linked or shipped.
//
// Opening and closing an output waits for the system and the sound card's driver, so a thread of its own does it: the
// main thread asks and looks at the state in a later frame. The game never stands still for it.
//
// Every function here is for the main thread.
//=========================================================

#if !defined( VIDEO_AUDIO_H )
#define VIDEO_AUDIO_H

enum
{
	VIDEOAUDIO_SCREENS,		// the movie screens' mixer (worldscreen/worldscreen_video.cpp)
	VIDEOAUDIO_PLAYER,		// game_playvideo (video_player.cpp)
	VIDEOAUDIO_OUTPUTS
};

enum
{
	VIDEOAUDIO_CLOSED,
	VIDEOAUDIO_OPENING,		// the thread is at it
	VIDEOAUDIO_OPEN,
	VIDEOAUDIO_FAILED		// VideoAudio_Error says why; stays so until the next VideoAudio_Open
};

// Asks for the output, 16-bit stereo at rate (SDL converts for the sound card). It stays open until VideoAudio_Close.
// Open or on its way at that rate already: nothing happens. again: close it first and open it anew (VideoAudio_IsLost).
void VideoAudio_Open( int output, int rate, bool again = false );
// Silent at once; the thread closes it.
void VideoAudio_Close( int output );
// VIDEOAUDIO_CLOSED ... VIDEOAUDIO_FAILED
int VideoAudio_State( int output );
// Why the last VideoAudio_Open failed (SDL's message), "" when it did not
const char *VideoAudio_Error( int output );
// How long the last opening took, milliseconds
int VideoAudio_OpenTime( int output );

// The rest: nothing (0) while the output is not open.
// Sample frames waiting in the queue
int VideoAudio_Queued( int output );
// Interleaved 16-bit stereo frames to the end of the queue
void VideoAudio_Queue( int output, const short *pcm, int frames );
// Drops what is waiting
void VideoAudio_Clear( int output );
// The sound device is gone (SDL has stopped the output), or it has taken nothing out of a filled queue for seconds.
// Call it once a frame while sound is queued.
bool VideoAudio_IsLost( int output );

// HUD_Shutdown: closes the outputs and ends the thread; waits for an opening on its way.
void VideoAudio_Shutdown( void );

#endif // VIDEO_AUDIO_H
