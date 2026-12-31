// Offline test of src/cl_dll/camera_feed_pace.h (tests/camera_feed_pace/run_test.sh)

#include <algorithm>
#include <cstdio>
#include <random>

#include "camera_feed_pace.h"

static int s_iFailures = 0;

#define CHECK( cond, ... ) \
	do { if ( !( cond ) ) { s_iFailures++; printf( "FAIL line %d: ", __LINE__ ); printf( __VA_ARGS__ ); printf( "\n" ); } } while ( 0 )

struct watched_t
{
	float	framerate;
	double	pictures;		// a second
	int		least, most;	// frames from one to the next
};

// 20 seconds of frames of (nearly) the same length, the cameras on large screens in view, one picture in a frame
static void Watch( double fps, double uneven, watched_t *cameras, int count )
{
	std::mt19937 rng( 7 );
	std::uniform_real_distribution<double> noise( -uneven, uneven );
	const double frame = 1.0 / fps;
	double next[8] = {}, drawn[8] = {}, last = 100 - frame;
	int made[8] = {}, at[8] = {};
	for ( int k = 0; k < count; k++ )
		cameras[k].least = 1000, cameras[k].most = 0;
	for ( int i = 0; i < (int)( 20 * fps ); i++ )
	{
		const double now = 100 + i * frame + noise( rng ) * frame, length = now - last;
		last = now;
		int best = -1;
		double longest = 0;
		for ( int k = 0; k < count; k++ )
		{
			const double wait = CameraFeed_Wait( drawn[k], now, CameraFeed_Interval( cameras[k].framerate, 200 ) );
			if ( CameraFeed_IsDue( next[k], now, length ) && ( best < 0 || wait > longest ) )
				best = k, longest = wait;
		}
		if ( best >= 0 )
		{
			next[ best ] = CameraFeed_Next( next[ best ], now, CameraFeed_Interval( cameras[ best ].framerate, 200 ) );
			drawn[ best ] = now;
			if ( made[ best ]++ > 1 )
			{
				cameras[ best ].least = std::min( cameras[ best ].least, i - at[ best ] );
				cameras[ best ].most = std::max( cameras[ best ].most, i - at[ best ] );
			}
			at[ best ] = i;
		}
		for ( int k = 0; k < count; k++ )
			next[k] = CameraFeed_Latest( next[k], now, CameraFeed_Interval( cameras[k].framerate, 200 ), length );
	}
	for ( int k = 0; k < count; k++ )
		cameras[k].pictures = made[k] / 20.0;
}

int main()
{
	// the interval goes with the camera's own rate; a small screen gets fewer pictures, at least 3 a second, and never more
	// than the camera has
	static const struct { float framerate, tall; double rate; } steps[] = {
		{ 15, 96, 15 }, { 15, 500, 15 }, { 15, 48, 7.5 }, { 15, 1, 3 }, { 30, 96, 30 }, { 30, 48, 15 }, { 30, 1, 3 },
		{ 60, 200, 60 }, { 60, 24, 15 }, { 1, 200, 1 }, { 1, 1, 1 }, { 2, 48, 2 }, { 15, 0, 3 } };
	for ( const auto &s : steps )
	{
		const double rate = 1.0 / CameraFeed_Interval( s.framerate, s.tall );
		CHECK( fabs( rate - s.rate ) < 0.001, "%g pictures, %g pixels: %g, not %g", s.framerate, s.tall, rate, s.rate );
	}

	// as many pictures as asked for, evenly, also with uneven frames
	static const struct { double fps; float framerate; double uneven, rate; int least, most; } runs[] = {
		{ 60, 30, 0.2, 30, 2, 2 }, { 60, 15, 0.2, 15, 4, 4 }, { 100, 30, 0.1, 30, 3, 4 }, { 144, 30, 0.1, 30, 4, 6 },
		{ 60, 60, 0.2, 60, 1, 1 }, { 75, 30, 0.1, 30, 2, 3 }, { 100, 1, 0.1, 1, 100, 100 }, { 30, 60, 0.1, 30, 1, 1 } };
	for ( const auto &r : runs )
	{
		watched_t c = { r.framerate, 0, 0, 0 };
		Watch( r.fps, r.uneven, &c, 1 );
		CHECK( fabs( c.pictures - r.rate ) < 0.11 && c.least >= r.least && c.most <= r.most,
			"%g frames, %g pictures: %g a second, every %d to %d frames", r.fps, r.framerate, c.pictures, c.least, c.most );
	}

	// more pictures asked for than there are frames: equal shares, and with other rates shares that go with them
	for ( const double fps : { 60.0, 75.0, 90.0, 100.0 } )
	{
		for ( int count = 1; count <= 8; count++ )
		{
			watched_t c[8];
			for ( watched_t &w : c )
				w.framerate = 30;
			Watch( fps, 0.1, c, count );
			for ( int k = 0; k < count; k++ )
				CHECK( fabs( c[k].pictures - std::min( 30.0, fps / count ) ) < 0.6, "%g frames, %d cameras at 30: number %d gets %g",
					fps, count, k, c[k].pictures );
		}
	}
	watched_t mixed[4] = { { 60, 0, 0, 0 }, { 30, 0, 0, 0 }, { 30, 0, 0, 0 }, { 15, 0, 0, 0 } };
	Watch( 60, 0.1, mixed, 4 );
	for ( const watched_t &w : mixed )
		CHECK( fabs( w.pictures - 60 * w.framerate / 135 ) < 5, "one at 60, two at 30, one at 15, 60 frames: the one at %g gets %g",
			w.framerate, w.pictures );

	// a camera that the server moves: 400 units and 90 degrees a second, through 360, a place every 0.08 to 0.09 seconds
	// with 0.01 of delay more or less. It never stands still and never goes back.
	std::mt19937 rng( 11 );
	std::uniform_real_distribution<double> delay( 0, 0.01 );
	feed_move_t move;
	float origin[3] = { 0, 0, 64 }, angles[3] = { 0, 300, 0 };
	CameraFeed_MoveTo( move, 0, origin, angles, true, origin, angles );
	double sent = 0, arrives = delay( rng ), lastX = 0, lastYaw = 300;
	const double dt = 1 / 30.0;
	for ( double now = dt; now < 4; now += dt )
	{
		while ( arrives <= now )
		{
			const float to[3] = { (float)( 400 * sent ), 0, 64 }, yaw = (float)fmod( 300 + 90 * sent, 360 ), toAngles[3] = { 0, yaw, 0 };
			CameraFeed_MovePlace( move, arrives, origin, angles );
			CameraFeed_MoveTo( move, arrives, to, toAngles, false, origin, angles );
			sent += 0.085;
			arrives = sent + delay( rng );
		}
		CameraFeed_MovePlace( move, now, origin, angles );
		const double step = origin[0] - lastX, turn = remainder( angles[1] - lastYaw, 360 );
		if ( now > 0.3 )
		{
			CHECK( step > 400 * dt * 0.7 && step < 400 * dt * 1.3, "at %.3f it went %.2f units, not about %.2f", now, step, 400 * dt );
			CHECK( turn > 90 * dt * 0.7 && turn < 90 * dt * 1.3, "at %.3f it turned %.2f degrees, not about %.2f", now, turn, 90 * dt );
			CHECK( 400 * now - origin[0] < 400 * 0.16, "at %.3f it is %.1f units behind", now, 400 * now - origin[0] );
		}
		lastX = origin[0];
		lastYaw = angles[1];
	}

	// it comes to rest at the last place, exactly; a move to another place, or a turn, is made at once
	const float last[3] = { 1700, 8, 64 }, end[3] = { 0, 290, 0 }, far[3] = { 1700, 300, 64 }, turned[3] = { 0, 20, 0 };
	CameraFeed_MovePlace( move, 4.0, origin, angles );
	CameraFeed_MoveTo( move, 4.0, last, end, false, origin, angles );
	CHECK( origin[0] != last[0], "a short way is not a cut" );
	CameraFeed_MovePlace( move, 4.2, origin, angles );
	CHECK( origin[0] == last[0] && origin[1] == last[1] && angles[1] == end[1], "it rests at %g %g, yaw %g", origin[0], origin[1], angles[1] );
	CameraFeed_MoveTo( move, 5.0, far, end, false, origin, angles );
	CHECK( origin[1] == far[1], "292 units: a cut" );
	CameraFeed_MovePlace( move, 5.01, origin, angles );
	CHECK( origin[1] == far[1], "and it stays there" );
	CameraFeed_MoveTo( move, 6.0, far, turned, false, origin, angles );
	CHECK( angles[1] == turned[1], "90 degrees: a cut" );
	CameraFeed_MoveTo( move, 7.0, last, end, true, origin, angles );
	CHECK( origin[1] == last[1] && angles[1] == end[1], "asked for" );
	CameraFeed_MoveTo( move, 8.0, end, end, false, origin, angles );
	CameraFeed_MovePlace( move, 1.0, origin, angles );
	CHECK( origin[0] == end[0], "the clock went back: the last place" );

	printf( s_iFailures ? "camera_feed_pace: %d FAILED\n" : "camera_feed_pace: all passed\n", s_iFailures );
	return s_iFailures ? 1 : 0;
}
