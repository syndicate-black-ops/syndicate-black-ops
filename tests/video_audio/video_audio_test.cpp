// Offline test of the videos' sound outputs (run_test.sh). The main thread here is the game's: it must never wait for
// the sound device, and nothing may use a device that is closed, whatever the device does.
#include "hud.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "video/video_audio.h"
#include "video/video_decoder.h"
#include "vgui_screen_shared.h"
#include "worldscreen.h"
#include "worldscreen_gl.h"
#include "worldscreen_video.h"

typedef std::chrono::steady_clock Clock;
static double Now()
{
	static const Clock::time_point s_Start = Clock::now();
	return std::chrono::duration<double>( Clock::now() - s_Start ).count();
}
static void Sleep( double seconds ) { std::this_thread::sleep_for( std::chrono::duration<double>( seconds ) ); }

static int s_iFailures = 0;
#define CHECK( x ) do { if ( !( x ) ) { printf( "  FAILED %s:%d: %s\n", __FILE__, __LINE__, #x ); s_iFailures++; } } while ( 0 )

// ------------------------------------------------------------------------------------------------- the fake SDL2
struct SDL_AudioSpec
{
	int freq; unsigned short format; unsigned char channels, silence; unsigned short samples, padding; unsigned int size;
	void *callback; void *userdata;
};
struct FakeDevice
{
	int rate = 0;
	bool open = false;
	double queued = 0;		// bytes
	double seen = 0;		// when queued was last brought up to date
	std::vector<short> played;	// all that was queued
};
static struct FakeSDL
{
	std::mutex lock;
	std::vector<FakeDevice> devices;
	bool audioOn = false;		// SDL's audio part runs
	int inits = 0, quits = 0, opens = 0, closes = 0, clears = 0, wrong = 0;
	std::thread::id initThread;
	int otherThread = 0;		// a start, opening or closing not on the thread that started the audio part
	double openTime = 0;		// how long an opening takes
	bool fail = false, stopped = false, stuck = false;
	std::atomic<bool> opening { false };
} F;
static thread_local char s_szError[64];

static FakeDevice *Device( unsigned int id )
{
	if ( id < 1 || id > F.devices.size() || !F.devices[id - 1].open )
	{
		F.wrong++;
		return nullptr;
	}
	FakeDevice &d = F.devices[id - 1];
	const double now = Now();
	if ( !F.stuck )
		d.queued = fmax( 0, d.queued - ( now - d.seen ) * d.rate * 4 );
	d.seen = now;
	return &d;
}
static void SameThread() { if ( std::this_thread::get_id() != F.initThread ) F.otherThread++; }

extern "C"
{
unsigned int SDL_WasInit( unsigned int flags ) { std::lock_guard<std::mutex> l( F.lock ); return F.audioOn ? flags : 0; }
int SDL_InitSubSystem( unsigned int )
{
	std::lock_guard<std::mutex> l( F.lock );
	F.audioOn = true;
	F.inits++;
	F.initThread = std::this_thread::get_id();
	return 0;
}
void SDL_QuitSubSystem( unsigned int ) { std::lock_guard<std::mutex> l( F.lock ); SameThread(); F.audioOn = false; F.quits++; }
unsigned int SDL_OpenAudioDevice( const char *, int, const SDL_AudioSpec *want, SDL_AudioSpec *, int )
{
	double wait;
	{
		std::lock_guard<std::mutex> l( F.lock );
		if ( F.inits )
			SameThread();
		F.opens++;
		wait = F.openTime;
	}
	F.opening = true;
	Sleep( wait );
	F.opening = false;
	std::lock_guard<std::mutex> l( F.lock );
	if ( F.fail )
	{
		strcpy( s_szError, "the test's device fails" );
		return 0;
	}
	FakeDevice d;
	d.rate = want->freq;
	d.open = true;
	d.seen = Now();
	F.devices.push_back( d );
	return (unsigned int)F.devices.size();
}
void SDL_CloseAudioDevice( unsigned int id )
{
	std::lock_guard<std::mutex> l( F.lock );
	if ( F.inits )
		SameThread();
	if ( FakeDevice *d = Device( id ) )
		d->open = false;
	F.closes++;
}
void SDL_PauseAudioDevice( unsigned int id, int ) { std::lock_guard<std::mutex> l( F.lock ); Device( id ); }
int SDL_QueueAudio( unsigned int id, const void *data, unsigned int len )
{
	std::lock_guard<std::mutex> l( F.lock );
	if ( FakeDevice *d = Device( id ) )
	{
		d->queued += len;
		d->played.insert( d->played.end(), (const short *)data, (const short *)data + len / 2 );
	}
	return 0;
}
unsigned int SDL_GetQueuedAudioSize( unsigned int id )
{
	std::lock_guard<std::mutex> l( F.lock );
	FakeDevice *d = Device( id );
	return d ? (unsigned int)d->queued & ~3u : 0;
}
void SDL_ClearQueuedAudio( unsigned int id )
{
	std::lock_guard<std::mutex> l( F.lock );
	if ( FakeDevice *d = Device( id ) )
		d->queued = 0;
	F.clears++;
}
int SDL_GetAudioDeviceStatus( unsigned int id ) { std::lock_guard<std::mutex> l( F.lock ); Device( id ); return F.stopped ? 0 : 1; }
const char *SDL_GetError( void ) { return s_szError; }
}

static int OpenDevices()
{
	std::lock_guard<std::mutex> l( F.lock );
	int n = 0;
	for ( const FakeDevice &d : F.devices )
		n += d.open;
	return n;
}
static FakeDevice Last() { std::lock_guard<std::mutex> l( F.lock ); return F.devices.empty() ? FakeDevice() : F.devices.back(); }
#define GET( x ) ( [] { std::lock_guard<std::mutex> l( F.lock ); return F.x; }() )
#define SET( x, v ) do { std::lock_guard<std::mutex> l( F.lock ); F.x = v; } while ( 0 )

// ------------------------------------------------------------------------------------------------- the stub engine
static std::vector<unsigned char> s_Sample, s_Silent;
static std::string s_Console;

static byte *LoadFile( char *path, int, int *length )
{
	const std::vector<unsigned char> &f = strstr( path, "silent" ) ? s_Silent : s_Sample;
	byte *p = (byte *)malloc( f.size() );
	memcpy( p, f.data(), f.size() );
	*length = (int)f.size();
	return p;
}
static float ClientTime( void ) { return (float)Now(); }
static void AngleVectors( const float *, float *f, float *r, float *u )
{
	const float axes[3][3] = { { 1, 0, 0 }, { 0, -1, 0 }, { 0, 0, 1 } };
	memcpy( f, axes[0], 12 ); memcpy( r, axes[1], 12 ); memcpy( u, axes[2], 12 );
}
static float Cvar( const char * ) { return 1; }
TestEngine gEngfuncs = { LoadFile, free, ClientTime, AngleVectors, Cvar };
vec3_t v_origin, v_angles;

namespace worldscreen
{
int DebugLevel() { return 0; }
static void Add( const char *fmt, va_list a ) { char b[512]; vsnprintf( b, sizeof( b ), fmt, a ); s_Console += b; }
void Printf( const char *fmt, ... ) { va_list a; va_start( a, fmt ); Add( fmt, a ); va_end( a ); }
void DebugPrintf( const char *fmt, ... ) { va_list a; va_start( a, fmt ); Add( fmt, a ); va_end( a ); }
}
namespace wsgl
{
void ResetTarget( int ) {}
bool UploadPicture( int, const unsigned char *, int, int ) { return true; }
bool HasContent( int ) { return true; }
void ShowTextureOf( int, int ) {}
int TextureSlot( int slot ) { return slot; }
}
static int Lines( const char *text )
{
	int n = 0;
	for ( size_t i = 0; ( i = s_Console.find( text, i ) ) != std::string::npos; i++ )
		n++;
	return n;
}

// ------------------------------------------------------------------------------------------------- the game
static double s_flLongest = 0;		// the longest step of the main thread

template <typename T> static void Step( T f )
{
	const double t = Now();
	f();
	s_flLongest = fmax( s_flLongest, Now() - t );
}
static void NewMap() { Step( [] { wsvideo::RemoveAll(); } ); }
const int PLAY = WSCREEN_FLAG_ACTIVE | WSCREEN_FLAG_MOVIE | WSCREEN_FLAG_LOOP | WSCREEN_FLAG_SOUND2D;
static void Movie( int slot, const char *name = "sample.ogv", int flags = PLAY )
{
	int wide, tall;
	bool ok = false;
	Step( [&] { ok = wsvideo::Define( slot, name, 0, flags, 10, 300, wide, tall ); } );
	CHECK( ok );
}
static void Frames( double seconds, double frameTime = 0.004 )
{
	static const float centers[WORLDSCREEN_MAX][3] = {};
	bool active[WORLDSCREEN_MAX];
	for ( int i = 0; i < WORLDSCREEN_MAX; i++ )
		active[i] = wsvideo::IsMovie( i );
	const int slots[2] = { 0, 1 };
	for ( const double end = Now() + seconds; Now() < end; Sleep( frameTime ) )
	{
		Step( [&] { wsvideo::Frame( centers, active, WORLDSCREEN_MAX ); } );
		Step( [&] { wsvideo::UpdatePictures( slots, 2, 2 ); } );
	}
}
static void Quit()
{
	wsvideo::RemoveAll();
	wsvideo::Shutdown();
	CHECK( OpenDevices() == 0 );
	CHECK( GET( wrong ) == 0 );
	CHECK( GET( otherThread ) == 0 );
	CHECK( GET( inits ) == GET( quits ) );
	CHECK( GET( audioOn ) == false );
}
// keep: the open output of the part before is used on
static void Begin( const char *what, bool keep = false )
{
	printf( "%s\n", what );
	if ( !keep )
	{
		std::lock_guard<std::mutex> l( F.lock );
		F.devices.clear();
		F.audioOn = F.fail = F.stopped = F.stuck = false;
		F.inits = F.quits = F.opens = F.closes = F.clears = F.wrong = F.otherThread = 0;
		F.openTime = 0.01;
	}
	s_Console.clear();
	s_flLongest = 0;
}

// Where in the movie's sound (sample frames) a block of the output comes from, -1: nowhere
static int Find( const std::vector<short> &played, size_t from )
{
	static std::vector<short> track;
	if ( track.empty() )
	{
		CVideoDecoder d;
		d.Open( s_Sample.data(), s_Sample.size() );
		short b[4096 * 2];
		for ( int n; ( n = d.ReadAudio( b, 4096 ) ) > 0; )
			track.insert( track.end(), b, b + n * 2 );
	}
	const size_t N = 400;	// frames
	if ( ( from + N ) * 2 > played.size() )
		return -1;
	for ( size_t i = 0; ( i + N ) * 2 <= track.size(); i++ )
		if ( !memcmp( &track[i * 2], &played[from * 2], N * 4 ) )
			return (int)i;
	return -1;
}

int main( int argc, char **argv )
{
	for ( int i = 1; i < 3; i++ )
	{
		FILE *f = argc > i ? fopen( argv[i], "rb" ) : nullptr;
		if ( !f )
			return printf( "usage: test <movie with sound> <movie without sound>\n" ), 2;
		std::vector<unsigned char> &v = i == 1 ? s_Sample : s_Silent;
		for ( int c; ( c = fgetc( f ) ) != EOF; )
			v.push_back( (unsigned char)c );
		fclose( f );
	}
	const double SLOW = 1.0;
	const double MOMENT = 0.25;		// a main thread that waits for a slow opening is well above this (a sanitizer slows it down)

	Begin( "a slow device: the game goes on, the sound comes in where the movie is" );
	SET( openTime, SLOW );
	NewMap();
	Movie( 0 );
	const double start = Now();
	Frames( 0.5 );
	CHECK( VideoAudio_State( VIDEOAUDIO_SCREENS ) == VIDEOAUDIO_OPENING );
	CHECK( Lines( "sound output open" ) == 0 );
	while ( VideoAudio_State( VIDEOAUDIO_SCREENS ) == VIDEOAUDIO_OPENING && Now() - start < 10 )
		Frames( 0.02 );
	const double opened = Now() - start;
	Frames( 0.5 );
	CHECK( s_flLongest < MOMENT );
	CHECK( Lines( "sound output open after 10" ) + Lines( "sound output open after 11" ) == 1 );
	{
		const int at = Find( Last().played, 0 );
		printf( "  open after %.2f s, the sound starts at %.2f s of the movie; longest step %.0f ms\n", opened, at / 44100.0, s_flLongest * 1000 );
		CHECK( at >= 0 && fabs( at / 44100.0 - opened ) < 0.2 );
	}

	Begin( "that movie again on the next maps: no opening, nothing left of the last sound", true );
	for ( int i = 0; i < 5; i++ )
	{
		NewMap();
		CHECK( VideoAudio_Queued( VIDEOAUDIO_SCREENS ) == 0 );
		Movie( 0 );
		Frames( 0.15 );
		CHECK( VideoAudio_Queued( VIDEOAUDIO_SCREENS ) > 0 );
	}
	CHECK( GET( opens ) == 1 );
	NewMap();
	Frames( 0.1 );			// a map without movies
	CHECK( VideoAudio_Queued( VIDEOAUDIO_SCREENS ) == 0 );
	CHECK( VideoAudio_State( VIDEOAUDIO_SCREENS ) == VIDEOAUDIO_OPEN );
	CHECK( s_flLongest < MOMENT );
	CHECK( GET( opens ) == 1 );
	Quit();

	Begin( "maps without a sound to play open nothing" );
	NewMap();
	Frames( 0.05 );
	Movie( 0, "silent.ogv" );
	Movie( 1, "sample.ogv", PLAY | WSCREEN_FLAG_NOSOUND );
	Frames( 0.05 );
	CHECK( GET( opens ) == 0 && GET( inits ) == 0 );
	Quit();

	Begin( "a movie that starts later has its output ready" );
	NewMap();
	Movie( 0, "sample.ogv", PLAY & ~WSCREEN_FLAG_ACTIVE );
	Frames( 0.2 );
	CHECK( VideoAudio_State( VIDEOAUDIO_SCREENS ) == VIDEOAUDIO_OPEN && Last().played.empty() );
	Step( [] { wsvideo::SetFlags( 0, PLAY ); } );
	Frames( 0.1 );
	CHECK( Find( Last().played, 0 ) >= 0 && Find( Last().played, 0 ) < 44100 / 10 );
	Quit();

	Begin( "a failing device: tried once a map, said once" );
	SET( fail, true );
	for ( int i = 0; i < 3; i++ )
	{
		NewMap();
		Movie( 0 );
		Movie( 1 );
		Frames( 0.15 );
	}
	CHECK( GET( opens ) == 3 );
	CHECK( Lines( "no sound device for the movie screens: the test's device fails" ) == 1 );
	SET( fail, false );
	NewMap();
	Movie( 0 );
	Frames( 0.15 );
	CHECK( VideoAudio_Queued( VIDEOAUDIO_SCREENS ) > 0 );
	Quit();

	Begin( "a device that is unplugged: a new one, once a map" );
	NewMap();
	Movie( 0 );
	Frames( 0.15 );
	SET( stopped, true );
	Frames( 0.3 );
	CHECK( GET( opens ) == 2 && Lines( "lost" ) == 1 );
	SET( stopped, false );
	Frames( 0.15 );
	CHECK( OpenDevices() == 1 && Last().played.size() > 0 );
	SET( stopped, true );
	NewMap();
	Movie( 0 );
	Frames( 0.3 );
	CHECK( GET( opens ) == 3 );
	SET( stopped, false );
	Quit();

	Begin( "a device that takes nothing any more: a new one after two seconds" );
	NewMap();
	Movie( 0 );
	Frames( 0.15 );
	SET( stuck, true );
	Frames( 1.5 );
	CHECK( GET( opens ) == 1 );
	Frames( 1.2 );
	CHECK( GET( opens ) == 2 );
	SET( stuck, false );
	Quit();

	Begin( "playing for four seconds at a steady 43 frames a second is not taken for that" );
	NewMap();
	Movie( 0 );
	Frames( 4, 1024 / 44100.0 );
	CHECK( GET( opens ) == 1 && Lines( "lost" ) == 0 );
	Quit();

	Begin( "map changes while it is being opened" );
	SET( openTime, SLOW );
	for ( int i = 0; i < 5; i++ )
	{
		NewMap();
		if ( i != 2 )
			Movie( 0 );
		Frames( 0.05 );
	}
	CHECK( GET( opens ) == 1 && s_flLongest < MOMENT );
	Frames( 1.5 );
	CHECK( VideoAudio_Queued( VIDEOAUDIO_SCREENS ) > 0 );
	Quit();

	Begin( "two hundred quick map changes" );
	for ( int i = 0; i < 200; i++ )
	{
		NewMap();
		if ( i % 3 )
			Movie( i % 2 );
		Frames( 0.002, 0.001 );
	}
	CHECK( GET( opens ) == 1 );
	Quit();

	Begin( "quitting while it is being opened, again and again" );
	for ( int i = 0; i < 6; i++ )
	{
		SET( openTime, 0.2 );
		NewMap();
		Movie( 0 );
		Frames( 0.03 * i );
		Quit();		// waits for it
		CHECK( !F.opening );
	}

	Begin( "the engine's sound uses SDL too (Linux): its audio part is left alone" );
	SET( audioOn, true );
	NewMap();
	Movie( 0 );
	Frames( 0.1 );
	wsvideo::RemoveAll();
	wsvideo::Shutdown();
	CHECK( OpenDevices() == 0 && GET( inits ) == 0 && GET( quits ) == 0 && GET( audioOn ) && GET( wrong ) == 0 );

	Begin( "game_playvideo's output beside the screens': other rates, closed while opening" );
	SET( openTime, 0.1 );
	NewMap();
	Movie( 0 );
	Step( [] { VideoAudio_Open( VIDEOAUDIO_PLAYER, 48000 ); } );
	Step( [] { VideoAudio_Close( VIDEOAUDIO_PLAYER ); } );
	CHECK( VideoAudio_State( VIDEOAUDIO_PLAYER ) == VIDEOAUDIO_CLOSED );
	Step( [] { VideoAudio_Open( VIDEOAUDIO_PLAYER, 48000 ); } );
	Frames( 0.05 );
	Step( [] { VideoAudio_Open( VIDEOAUDIO_PLAYER, 22050 ); } );
	Frames( 0.6 );
	CHECK( VideoAudio_State( VIDEOAUDIO_PLAYER ) == VIDEOAUDIO_OPEN && Last().rate == 22050 && OpenDevices() == 2 );
	{
		const short pcm[64] = {};
		VideoAudio_Queue( VIDEOAUDIO_PLAYER, pcm, 32 );
		Step( [] { VideoAudio_Close( VIDEOAUDIO_PLAYER ); } );
		VideoAudio_Queue( VIDEOAUDIO_PLAYER, pcm, 32 );
		CHECK( VideoAudio_Queued( VIDEOAUDIO_PLAYER ) == 0 );
	}
	Frames( 0.2 );
	CHECK( OpenDevices() == 1 && VideoAudio_Queued( VIDEOAUDIO_SCREENS ) > 0 );
	SET( fail, true );
	VideoAudio_Open( VIDEOAUDIO_PLAYER, 44100 );
	Frames( 0.2 );
	CHECK( VideoAudio_State( VIDEOAUDIO_PLAYER ) == VIDEOAUDIO_FAILED && VideoAudio_Error( VIDEOAUDIO_PLAYER )[0] );
	VideoAudio_Close( VIDEOAUDIO_PLAYER );
	CHECK( VideoAudio_State( VIDEOAUDIO_PLAYER ) == VIDEOAUDIO_CLOSED );
	SET( fail, false );
	CHECK( s_flLongest < MOMENT );
	Quit();

	printf( "%s\n", s_iFailures ? "FAILED" : "all passed" );
	return s_iFailures ? 1 : 0;
}
