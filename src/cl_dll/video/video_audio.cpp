//=========================================================
// SBO 2.0: the sound of videos through SDL2 (video_audio.h, docs/VIDEO_PLAYER.md).
//
// Aura-CL plays the sound with its own OpenAL-soft library. SBO uses the SDL2 the engine already has loaded: devices
// of its own (SDL_OpenAudioDevice: the engine's own sound keeps its device), fed from the main thread with
// SDL_QueueAudio (SDL 2.0.4 and later; HL25 ships a newer SDL2), opened and closed by a thread. The functions are looked up at run time in the
// engine's SDL2 (Windows: SDL2.dll, GetModuleHandle; Linux: dlsym in the libraries already loaded), so no SDL header
// or import library is needed and nothing is shipped. Without them the video plays without sound.
//
// Compiled with SBO's client flags (sbo_compat.h); no SBO headers.
//=========================================================

#include "video_audio.h"

#include <stddef.h>
#include <string.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#define VSDL_CALL __cdecl
#else
#include <dlfcn.h>
#define VSDL_CALL
#endif

namespace
{
typedef unsigned char VUint8;
typedef unsigned short VUint16;
typedef unsigned int VUint32;
typedef VUint32 VAudioDeviceID;

// SDL_AudioSpec (SDL_audio.h, SDL 2.0)
struct VAudioSpec
{
	int freq;
	VUint16 format;
	VUint8 channels;
	VUint8 silence;
	VUint16 samples;
	VUint16 padding;
	VUint32 size;
	void ( VSDL_CALL *callback )( void *userdata, VUint8 *stream, int len );
	void *userdata;
};

const VUint32 VSDL_INIT_AUDIO = 0x00000010;
const VUint16 VAUDIO_S16SYS = 0x8010;	// little endian: Windows and Linux x86
const int VSDL_AUDIO_STOPPED = 0;		// SDL_AudioStatus

struct
{
	VUint32 ( VSDL_CALL *WasInit )( VUint32 flags );
	int ( VSDL_CALL *InitSubSystem )( VUint32 flags );
	void ( VSDL_CALL *QuitSubSystem )( VUint32 flags );
	VAudioDeviceID ( VSDL_CALL *OpenAudioDevice )( const char *device, int iscapture, const VAudioSpec *desired,
		VAudioSpec *obtained, int allowed_changes );
	void ( VSDL_CALL *PauseAudioDevice )( VAudioDeviceID dev, int pause_on );
	int ( VSDL_CALL *QueueAudio )( VAudioDeviceID dev, const void *data, VUint32 len );
	VUint32 ( VSDL_CALL *GetQueuedAudioSize )( VAudioDeviceID dev );
	void ( VSDL_CALL *ClearQueuedAudio )( VAudioDeviceID dev );
	int ( VSDL_CALL *GetAudioDeviceStatus )( VAudioDeviceID dev );
	void ( VSDL_CALL *CloseAudioDevice )( VAudioDeviceID dev );
	const char *( VSDL_CALL *GetError )( void );
} sdl;

bool s_bResolved = false;
bool s_bAvailable = false;

void *GetProc( const char *name )
{
#ifdef _WIN32
	HMODULE lib = GetModuleHandleA( "SDL2.dll" );
	return lib ? (void *)GetProcAddress( lib, name ) : NULL;
#else
	// the engine's SDL2 (client.so links it too): its handle without loading anything new. RTLD_DEFAULT does not
	// find it: hl_linux loads it into a local scope (seen on the HL25 Linux client).
	static void *s_pLib = NULL;
	if ( !s_pLib )
		s_pLib = dlopen( "libSDL2-2.0.so.0", RTLD_NOW | RTLD_NOLOAD );
	void *p = s_pLib ? dlsym( s_pLib, name ) : NULL;
	return p ? p : dlsym( RTLD_DEFAULT, name );
#endif
}

template <typename T> bool Resolve( T &fn, const char *name )
{
	fn = (T)GetProc( name );
	return fn != NULL;
}

// The main thread, before the first request: the thread finds them looked up
bool Available( void )
{
	if ( !s_bResolved )
	{
		s_bResolved = true;
		s_bAvailable =
			Resolve( sdl.WasInit, "SDL_WasInit" ) &&
			Resolve( sdl.InitSubSystem, "SDL_InitSubSystem" ) &&
			Resolve( sdl.QuitSubSystem, "SDL_QuitSubSystem" ) &&
			Resolve( sdl.OpenAudioDevice, "SDL_OpenAudioDevice" ) &&
			Resolve( sdl.PauseAudioDevice, "SDL_PauseAudioDevice" ) &&
			Resolve( sdl.QueueAudio, "SDL_QueueAudio" ) &&
			Resolve( sdl.GetQueuedAudioSize, "SDL_GetQueuedAudioSize" ) &&
			Resolve( sdl.ClearQueuedAudio, "SDL_ClearQueuedAudio" ) &&
			Resolve( sdl.GetAudioDeviceStatus, "SDL_GetAudioDeviceStatus" ) &&
			Resolve( sdl.CloseAudioDevice, "SDL_CloseAudioDevice" );
		Resolve( sdl.GetError, "SDL_GetError" );
	}
	return s_bAvailable;
}

typedef std::chrono::steady_clock Clock;

const double STUCK_TIME = 2.0;	// seconds a filled queue may stand still before the output counts as lost
const int STUCK_FRAMES = 20;	// and frames it was looked at in that time (a long pause of the game is not enough)

// What the main thread asked for and what the thread made of it. The main thread takes an output out of
// VIDEOAUDIO_OPEN before it asks for a change, and uses device only in that state, so the thread never closes a device
// that is in use.
struct Output
{
	// under Thread::lock
	int				rate = 0;			// asked for; 0: closed
	bool			again = false;		// asked for: a new device even at the same rate
	unsigned int	ask = 0;			// counts the requests
	unsigned int	done = 0;			// the request the thread has carried out
	VAudioDeviceID	device = 0;			// valid in VIDEOAUDIO_OPEN
	int				openTime = 0;
	char			error[160] = "";

	std::atomic<int> state { VIDEOAUDIO_CLOSED };	// written under the lock

	// the thread only
	VAudioDeviceID	own = 0;
	int				ownRate = 0;

	// the main thread only: VideoAudio_IsLost
	int				lastQueued = 0;
	int				stuckFrames = 0;
	Clock::time_point stuckSince;
};
Output s_Outputs[VIDEOAUDIO_OUTPUTS];

// The device buffer, sample frames
const int BUFFER_FRAMES[VIDEOAUDIO_OUTPUTS] = { 1024, 2048 };

// Everything SDL does for the outputs' life is done by this one thread: starting its audio part, opening, closing (on
// Windows they share COM objects of the thread that made them). Allocated and never freed before the join, so nothing
// is destroyed under a waiting thread when the library unloads.
struct Thread
{
	std::mutex				lock;
	std::condition_variable	wake;
	bool					quit = false;
	bool					startedSDL = false;	// the thread only: it started SDL's audio part
	std::thread				thread;
};
Thread *s_pThread = NULL;

VAudioDeviceID OpenDevice( Thread *t, int rate, int samples, std::string &error )
{
	// the engine's sound may not use SDL (Windows): start SDL's audio part once
	if ( !( sdl.WasInit( VSDL_INIT_AUDIO ) & VSDL_INIT_AUDIO ) )
	{
		if ( sdl.InitSubSystem( VSDL_INIT_AUDIO ) != 0 )
		{
			error = sdl.GetError ? sdl.GetError() : "SDL_InitSubSystem failed";
			return 0;
		}
		t->startedSDL = true;
	}

	VAudioSpec want;
	memset( &want, 0, sizeof( want ) );
	want.freq = rate;
	want.format = VAUDIO_S16SYS;
	want.channels = 2;
	want.samples = (VUint16)samples;
	want.callback = NULL;	// queued from the main thread

	// allowed_changes 0: SDL converts to what the sound card takes
	const VAudioDeviceID dev = sdl.OpenAudioDevice( NULL, 0, &want, NULL, 0 );
	if ( !dev )
	{
		error = sdl.GetError ? sdl.GetError() : "SDL_OpenAudioDevice failed";
		return 0;
	}

	sdl.PauseAudioDevice( dev, 0 );
	return dev;
}

// The thread, its lock held: carries out what is asked for (the lock is open meanwhile). False: nothing was.
bool Work( Thread *t, std::unique_lock<std::mutex> &l )
{
	for ( int i = 0; i < VIDEOAUDIO_OUTPUTS; i++ )
	{
		Output &o = s_Outputs[i];
		if ( o.done == o.ask )
			continue;

		const unsigned int ask = o.ask;
		const int rate = o.rate;
		const bool again = o.again;
		o.again = false;
		l.unlock();

		if ( o.own && ( again || o.ownRate != rate ) )
		{
			sdl.CloseAudioDevice( o.own );
			o.own = 0;
		}
		std::string error;
		int openTime = -1;
		if ( rate && !o.own )
		{
			const Clock::time_point start = Clock::now();
			o.own = OpenDevice( t, rate, BUFFER_FRAMES[i], error );
			o.ownRate = rate;
			openTime = (int)std::chrono::duration_cast<std::chrono::milliseconds>( Clock::now() - start ).count();
		}

		l.lock();
		o.done = ask;
		if ( o.ask == ask )	// else something else was asked for meanwhile: this is not what the main thread gets to see
		{
			if ( openTime >= 0 )
				o.openTime = openTime;
			o.device = o.own;
			strncpy( o.error, error.c_str(), sizeof( o.error ) - 1 );
			o.state.store( !rate ? VIDEOAUDIO_CLOSED : ( o.own ? VIDEOAUDIO_OPEN : VIDEOAUDIO_FAILED ), std::memory_order_release );
		}
		return true;
	}
	return false;
}

// Nothing is asked for any more: closes what is open
void CloseAll( Thread *t )
{
	for ( Output &o : s_Outputs )
	{
		if ( o.own )
			sdl.CloseAudioDevice( o.own );
		o.own = 0;
	}
	if ( t->startedSDL )
		sdl.QuitSubSystem( VSDL_INIT_AUDIO );
	t->startedSDL = false;
}

void ThreadMain( Thread *t )
{
	{
		std::unique_lock<std::mutex> l( t->lock );
		while ( !t->quit )
		{
			if ( !Work( t, l ) )
				t->wake.wait( l );
		}
	}
	CloseAll( t );
}

// The main thread: rate is wanted for the output (0: closed); state: what it is until the thread is done
void Ask( int output, int rate, bool again, int state )
{
	Output &o = s_Outputs[output];
	if ( !s_pThread )
	{
		s_pThread = new Thread;
		try
		{
			s_pThread->thread = std::thread( ThreadMain, s_pThread );
		}
		catch ( ... )
		{
			// no thread: the work is done here
		}
	}

	std::unique_lock<std::mutex> l( s_pThread->lock );
	o.rate = rate;
	o.again = o.again || again;
	o.ask++;
	o.device = 0;
	o.error[0] = 0;
	o.stuckFrames = 0;
	o.state.store( state, std::memory_order_release );
	if ( s_pThread->thread.joinable() )
	{
		l.unlock();
		s_pThread->wake.notify_one();
	}
	else
	{
		while ( Work( s_pThread, l ) )
			;
	}
}

bool IsOpen( int output )
{
	return s_Outputs[output].state.load( std::memory_order_acquire ) == VIDEOAUDIO_OPEN;
}
}

void VideoAudio_Open( int output, int rate, bool again )
{
	Output &o = s_Outputs[output];
	if ( rate <= 0 )
		return;
	if ( !Available() )
	{
		strcpy( o.error, "SDL2 audio functions not found" );
		o.state.store( VIDEOAUDIO_FAILED );
		return;
	}
	const int state = VideoAudio_State( output );
	if ( !again && o.rate == rate && ( state == VIDEOAUDIO_OPEN || state == VIDEOAUDIO_OPENING ) )
		return;
	Ask( output, rate, again, VIDEOAUDIO_OPENING );
}

void VideoAudio_Close( int output )
{
	if ( VideoAudio_State( output ) == VIDEOAUDIO_CLOSED )
		return;
	VideoAudio_Clear( output );
	if ( s_pThread )
		Ask( output, 0, false, VIDEOAUDIO_CLOSED );
	else
		s_Outputs[output].state.store( VIDEOAUDIO_CLOSED );
}

int VideoAudio_State( int output )
{
	return s_Outputs[output].state.load( std::memory_order_acquire );
}

const char *VideoAudio_Error( int output )
{
	return VideoAudio_State( output ) == VIDEOAUDIO_FAILED ? s_Outputs[output].error : "";
}

int VideoAudio_OpenTime( int output )
{
	return VideoAudio_State( output ) == VIDEOAUDIO_OPENING ? 0 : s_Outputs[output].openTime;
}

int VideoAudio_Queued( int output )
{
	return IsOpen( output ) ? (int)( sdl.GetQueuedAudioSize( s_Outputs[output].device ) / 4 ) : 0;
}

void VideoAudio_Queue( int output, const short *pcm, int frames )
{
	if ( !IsOpen( output ) || !pcm || frames <= 0 )
		return;
	sdl.QueueAudio( s_Outputs[output].device, pcm, (VUint32)frames * 4 );
	s_Outputs[output].stuckFrames = 0;	// there was room again
}

void VideoAudio_Clear( int output )
{
	if ( IsOpen( output ) )
		sdl.ClearQueuedAudio( s_Outputs[output].device );
}

bool VideoAudio_IsLost( int output )
{
	if ( !IsOpen( output ) )
		return false;
	Output &o = s_Outputs[output];
	if ( sdl.GetAudioDeviceStatus( o.device ) == VSDL_AUDIO_STOPPED )
		return true;

	const int queued = VideoAudio_Queued( output );
	if ( !queued || queued != o.lastQueued || !o.stuckFrames )
	{
		o.lastQueued = queued;
		o.stuckFrames = 1;
		o.stuckSince = Clock::now();
		return false;
	}
	o.stuckFrames++;
	return o.stuckFrames > STUCK_FRAMES &&
		std::chrono::duration<double>( Clock::now() - o.stuckSince ).count() > STUCK_TIME;
}

void VideoAudio_Shutdown( void )
{
	if ( !s_pThread )
		return;
	if ( s_pThread->thread.joinable() )
	{
		{
			std::lock_guard<std::mutex> l( s_pThread->lock );
			s_pThread->quit = true;
		}
		s_pThread->wake.notify_all();
		s_pThread->thread.join();
	}
	else
		CloseAll( s_pThread );
	delete s_pThread;
	s_pThread = NULL;

	for ( Output &o : s_Outputs )
	{
		o.rate = 0;
		o.done = o.ask;
		o.device = 0;
		o.state.store( VIDEOAUDIO_CLOSED );
	}
}
