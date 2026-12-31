//=========================================================
// Camera feeds: when a camera's next picture is due, and where a camera is that the server moves (camera_feed.cpp).
// Plain C++, tested offline by tests/camera_feed_pace/run_test.sh.
//=========================================================

#if !defined( CAMERA_FEED_PACE_H )
#define CAMERA_FEED_PACE_H

#include <math.h>

#define FEED_FULL_RATE	96.0f	// of a screen that is so many pixels high in the player's view; of a smaller one fewer, so
								// that what moves in the picture goes on in steps of as many pixels as in a large one
#define FEED_MIN_RATE	3.0f

// seconds from one picture to the next. framerate: the camera's own, pictures a second; tall: how many pixels high the
// largest screen that shows it is
inline double CameraFeed_Interval( float framerate, float tall )
{
	const float part = framerate * tall / FEED_FULL_RATE;
	const float least = part > FEED_MIN_RATE ? part : FEED_MIN_RATE;
	return 1.0 / ( least < framerate ? least : framerate );
}

// In the frame that is nearest to the time: at 60 frames a second a camera with 30 pictures gets one in every second
// frame, however uneven the frames are. frame: how long one takes
inline bool CameraFeed_IsDue( double next, double now, double frame )
{
	return now + frame * 0.5 >= next;
}

inline double CameraFeed_Next( double next, double now, double interval )
{
	return ( now - next < interval ) ? next + interval : now + interval;
}

// While a screen that shows it is in view: the interval may be shorter by now (the player came nearer). A frame more: the
// last picture may have come before its time.
inline double CameraFeed_Latest( double next, double now, double interval, double frame )
{
	const double latest = now + interval + frame;
	return next > latest ? latest : next;
}

// Of the cameras that are due, the one with the largest wait comes first: how many of its intervals ago it got its last
// picture. So they get equal shares, or shares that go with their rates, when there are too few frames for all.
inline double CameraFeed_Wait( double drawn, double now, double interval )
{
	return now >= drawn ? ( now - drawn ) / interval : 1e9;	// drawn after now: the clock went back
}

// While a camera moves that is on nothing the clients know, the server sends its place every 0.08 seconds
// (dlls/point_camera.cpp CAMERA_MOVE_TIME). The camera goes on from where it is to each new place in FEED_MOVE_TIME:
// longer than that, so it does not stop before the next one comes.
#define FEED_MOVE_TIME		0.1
#define FEED_CUT_DISTANCE	160.0f	// units, and degrees, from one place to the next: a move to another place, not a movement
#define FEED_CUT_ANGLE		45.0f

struct feed_move_t
{
	float	from[2][3], to[2][3];	// origin, angles
	double	start;
};

inline float CameraFeed_AngleDiff( float to, float from )
{
	return (float)remainder( (double)to - from, 360.0 );
}

inline void CameraFeed_MovePlace( const feed_move_t &m, double now, float *origin, float *angles )
{
	double part = ( now - m.start ) / FEED_MOVE_TIME;
	if ( !( part >= 0 && part < 1 ) )	// less than 0: the clock went back
		part = 1;
	for ( int i = 0; i < 3; i++ )
	{
		origin[i] = part < 1 ? (float)( m.from[0][i] + part * ( m.to[0][i] - m.from[0][i] ) ) : m.to[0][i];
		angles[i] = part < 1 ? (float)( m.from[1][i] + part * CameraFeed_AngleDiff( m.to[1][i], m.from[1][i] ) ) : m.to[1][i];
	}
}

// origin, angles: where it is, then where it is after this call. cut: there at once
inline void CameraFeed_MoveTo( feed_move_t &m, double now, const float *toOrigin, const float *toAngles, bool cut, float *origin,
	float *angles )
{
	float distance = 0;
	for ( int i = 0; i < 3; i++ )
	{
		distance += ( toOrigin[i] - origin[i] ) * ( toOrigin[i] - origin[i] );
		cut = cut || fabsf( CameraFeed_AngleDiff( toAngles[i], angles[i] ) ) > FEED_CUT_ANGLE;
	}
	cut = cut || distance > FEED_CUT_DISTANCE * FEED_CUT_DISTANCE;
	for ( int i = 0; i < 3; i++ )
	{
		if ( cut )
		{
			origin[i] = toOrigin[i];
			angles[i] = toAngles[i];
		}
		m.from[0][i] = origin[i];
		m.from[1][i] = angles[i];
		m.to[0][i] = toOrigin[i];
		m.to[1][i] = toAngles[i];
	}
	m.start = now;
}

#endif // CAMERA_FEED_PACE_H
