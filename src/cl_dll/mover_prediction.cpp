//=========================================================
// SBO 2.0: client-side prediction of moving brush entities. docs/MOVER_PREDICTION.md.
//
// The engine runs HUD_PlayerMove once for every command the server has not acknowledged yet, starting from the last
// received state, with pmove->time = that frame's time + the msec of the commands before. Its physents are the
// entities of the last received frame, frozen: a mover is where it was then, not where the server will have it when
// the command runs (up to one round trip later). Here, client side only:
//  - every MOVETYPE_PUSH SOLID_BSP physent is placed at its pose L seconds after the received one, L = the time from
//    the first predicted command to this one, from the velocity / angular velocity and the stop the server sends
//    (dlls/client.cpp MoverPrediction_FillState: basevelocity, startpos, fuser1 / fuser2 + iuser1, endpos);
//    a stop is exact, a mover without one is extrapolated, at most MP_MAX_EXTRAPOLATE;
//  - the player is carried / pushed by that pose change like the engine's SV_PushMove / SV_PushRotate do it on the
//    server (grounded on it: moved with it; inside its new pose: pushed out; still inside: the mover is blocked and
//    holds, losing that time like its ltime);
//  - news the client cannot know in advance (a move starts, is blocked, reverses, changes speed) would make the
//    predicted pose jump by up to velocity x round trip: the lead is then limited to what keeps the pose continuous
//    and grows back at twice real time (the rider catches up at double speed instead of snapping);
//  - the mover is drawn at its predicted pose while the local player rides it or is next to it (blended in and out),
//    so the platform stays under his feet;
//  - movewith children the client places on their parent (feat/movewith, iuser4) are not predicted themselves: they
//    are composed on their parent's predicted physent (MoveWith_PlayerMove, between the two phases below), so they
//    inherit its lead, catch-up and stops, and the player is carried and pushed by them like by any mover. A chain
//    (a parent and its children) moves as one body: a rider is carried by the part he stands on and not pushed by
//    the other parts of that chain, and a part he blocks holds the whole chain (its root's time stands still), as
//    the server's movewith does.
// The server's own movement code is untouched (pm_shared runs unchanged; this is only called with server == 0).
//=========================================================

#include "hud.h"
#include "cl_util.h"
#include "const.h"
#include "entity_types.h"
#include "cl_entity.h"
#include "com_model.h"
#include "pm_defs.h"
#include "pmtrace.h"
#include "pm_shared.h"
#include "mover_prediction.h"
#include "movewith_client.h"

#include <string.h>
#include <math.h>
#include <stdlib.h>

#ifndef M_PI
#define M_PI		3.14159265358979323846	// not in the Windows math.h
#endif

// the same as dlls/client.cpp
#define MOVER_STOP_LINEAR	1
#define MOVER_STOP_ANGULAR	2
#define MOVER_TRACK			4	// a train on path_tracks (with the linear stop: it goes straight on or ends there)
#define MOVER_TRACK_PITCH	8	// it also pitches along its track

#define MP_MAX_ENTS				2048	// AddToFullPack sends no entity index beyond (11 bits)
#define MP_MAX_LEAD				1.0		// s: never predict a mover further ahead than this
#define MP_MAX_EXTRAPOLATE		0.5		// s: a mover without a known stop moves on at its velocity at most this long
#define MP_TRACK_LOOK			0.1		// s: a train on path_tracks steers for where it is this much later, and turns
										// to its track by 1 / this of the angle left each second (CFuncTrackTrain::Next)
#define MP_TRACK_STEP			0.01	// s: its turn is followed in steps of this
#define MP_TRACK_MIN_STEP		0.00001	// s: and none shorter than this
#define MP_CATCHUP_RATE			2.0		// the allowed lead grows at this x real time after a correction
#define MP_CONTINUITY_DIST		1.0		// units: the received data contradicts the shown pose by more: a correction
#define MP_CONTINUITY_ANGLE		1.0		// degrees, the same for angles
#define MP_CONTINUITY_TIME		0.03	// s: plus the mover's motion in this time; a received pose's age jitters by
										// some ms (server frames, packet timing), which is not news
#define MP_HISTORY_TIMEOUT		0.25	// s (real time): an older shown pose isn't compared with (gone from view, ...)
#define MP_DRAW_BLEND_TIME		0.25	// s: drawing a mover at its predicted pose blends in / out over this
#define MP_DRAW_NEAR			64.0	// units: the local player this near a mover's box sees it at its predicted pose
#define MP_CLOCK_SMOOTH		0.5		// s: the drawing clock takes up a change of the lead over about this long
#define MP_CLOCK_RESET		0.25	// s: a drawing clock further off than this (a lag spike, a new server) is set anew
#define MP_CLOCK_MAX_SHIFT	0.1		// s: the drawing clock shows a mover at most this far from its predicted pose
#define MP_VIEW_MAX_ERROR	64.0	// units: a rider's view follows a larger jump at once (a teleport), as the engine's does
#define MP_VIEW_HAND_OVER	0.1		// units: off the mover, the engine has the view again once its own is this near
#define MP_VIEW_GAP			0.25	// s: after a longer time without a view (spectating, paused) it starts anew
#define MP_SPLIT_MSEC		25		// the engine cuts a command over 50 ms in halves: a piece has at least this
#define MP_STAND_REACH		3.0f	// units: another player whose floor is this near his feet stands on it
#define MP_JUMP_REACH		72.0f	// units: one who jumped on a mover is still on his way back to it at most this high
#define MP_RIDER_BLEND_TIME	0.1		// s: another player gets on / off a mover drawn at its predicted pose over this
#define MP_MOVED_TIME		0.5		// s: a mover that stopped is this long still drawn catching up with its stop

struct mover_pose_t
{
	Vector	origin;
	Vector	angles;
};

struct mover_t
{
	int		modelindex;		// 0: unused; another model in the slot: another entity

	// the move as received (set up once per prediction pass)
	int		pass;			// the pass it was set up in
	mover_pose_t anchor;	// the received pose: at the pass's first command (lead 0)
	Vector	velocity;
	Vector	avelocity;
	Vector	velocityAfter;	// after the stop: going straight on (func_train corner); zero: it stops
	float	stopLead;		// s after the anchor it reaches its stop; < 0: no known stop
	int		stopAngular;	// the turning ends at the stop (an angular stop, or a linear one the turn ends with)
	int		track;			// MOVER_TRACK, MOVER_TRACK_PITCH: a train on path_tracks (MP_TrackAngles)
	float	wheels;			// its length: how far ahead on the track it points
	double	anchorTau;		// the pass's first command time
	double	limitTau;		// the furthest (command) time it may be shown at; catches up after a correction
	double	rampReal;		// real time limitTau last grew

	// this pass
	float	blocked;		// s lost to the player blocking it, like the server's pusher ltime
	int		placed;			// s_command when candidate was set (this command)
	mover_pose_t candidate;	// this command's pose (MoverPrediction_PlaceMovers), committed by MoverPrediction_MovePlayer
	double	candidateEffTau;
	double	movingReal;		// real time it was last moving
	mover_pose_t passPose;	// at the previous command
	double	passTau;
	double	passEffTau;		// the time passPose is the mover's pose of

	// the last pose shown (the newest command of the last pass): continuity check and drawing
	int		hasShown;
	mover_pose_t shown;
	double	shownEffTau;
	double	shownReal;

	// a mover that stopped while the client showed it moving on: its pose slides from the pose shown to the received
	// one over MP_DRAW_BLEND_TIME instead of jumping back
	int		settling;
	mover_pose_t settleFrom;
	double	settleReal;

	float	drawBlend;		// 0: drawn where the engine interpolates it, 1: at the predicted pose
	double	drawReal;

	// this frame's drawing, when it is drawn off the engine's pose (MoverPrediction_CreateEntities puts the other
	// players riding it there)
	int		drawnFrame;
	mover_pose_t drawPose;		// where it is drawn
	mover_pose_t smooth;		// its predicted pose at the drawing clock (MP_SmoothPose)
};

static int		s_drawFrame = 1;			// counts HUD_CreateEntities calls

static mover_t s_movers[MP_MAX_ENTS];

// a composed movewith child's physent pose at the previous command of this pass (its move this command is the
// difference, as for a mover)
struct child_t
{
	int		pass;
	mover_pose_t pose;
};
static child_t s_children[MP_MAX_ENTS];
static int		s_command;		// counts HUD_PlayerMove calls (one per predicted command)

// The other players, by entity index: the mover each one rides (its chain's root) and his place on it, per received
// state. He is drawn at that place, interpolated like the engine does it for his origin (ex_interp in the past), on the
// mover as it is drawn
#define MP_RIDER_HISTORY	64		// states (HISTORY_MAX of cl_entity.h); a power of 2
struct ride_state_t
{
	float	time;			// the state's server time; 0: unused
	int		root;			// 0: none
	Vector	feet;			// in the root's frame
	float	height;			// of his origin over his feet
};
struct rider_t
{
	ride_state_t states[MP_RIDER_HISTORY];
	int		newest;
	int		drawRoot;		// the mover he is drawn on, by this much, and where
	float	blend;
	Vector	drawFeet;
	float	drawHeight;
};
static rider_t	s_riders[MAX_CLIENTS + 1];
static int		s_ridersMessage = -1;	// the received state the newest ones are from
static double	s_ridersReal;			// the last frame they were drawn
static cvar_t	*s_pInterp;				// ex_interp
static const Vector s_vecZero( 0, 0, 0 );

static playermove_t *s_pmove;
static int		s_pass;
static double	s_passStartTau;
static double	s_lastTau = -1.0;
static double	s_lastCallReal = -1.0;
static int		s_groundEnt = -1;		// the entity the player stood on after the previous command (-1: none)
static int		s_lastGroundEnt = -1;	// after the newest command of the last pass (drawing)
static Vector	s_lastPlayerOrigin;
static double	s_lastPassReal = -1.0;
static double	s_debugReal;
// the pass that ran last, for the developer line (written once the pass is complete: the line at a command would show
// the lead of that command, which for the first command of a pass is always 0)
static int		s_passCommands, s_passMsec, s_passMovers;
static float	s_passLastLead;
static double	s_passLastTau, s_passFrameTime;

// The drawing clock (docs/MOVER_PREDICTION.md "Drawing clock"). The newest command's time (pmove->time) is the
// received state's time plus the commands not acknowledged yet. From frame to frame it jumps back and forth by a
// command or more: a new state's server time and the commands it acknowledges don't add up (the server runs commands
// as they arrive, not on its own clock), and the number of commands not acknowledged changes with the packets'
// timing. A mover at its pose for that time, and the predicted rider on it, would be drawn in bursts (forward by two
// frames' motion, then nearly still). The prediction itself stays on the commands' times (what the server runs);
// only what is drawn moves on with real time: the clock is real time + the newest command's time - real time,
// averaged (s_clockOffset). A predicted mover is drawn at its pose for the clock, and the view of a player riding it
// is moved with it by the same change (MoverPrediction_ViewOrigin), so he stays where he stands on it.
static double	s_clockOffset;
static double	s_clockReal = -1.0;
static int		s_clockValid;
static int		s_clockFrame;
static float	s_clockShift;	// this frame: the clock - the newest command's time

// A rider's view (docs/MOVER_PREDICTION.md "A rider's view"). The engine's origin for the view (pparams->simorg) is
// the predicted player behind a filter: for cl_smoothtime (0.1 s) after a prediction error it closes in on him step
// by step, so the error is not seen as a jump. On a mover nearly every packet has a small error, because the mover is
// at another place each time the same command is predicted. The engine turns the filter off while the entity under him
// moves sideways (CL_PredictMove compares its last two origins, x and y only). On one that goes straight up or down,
// or on a movewith child (sent with its place on the parent), the filter then never ends, and the view trails behind
// the mover (17 to 19 units at 256 u/s, at any ping): a player going up on a lift sees from inside its floor. So
// while he stands on a moving mover, his view is his predicted place on it, as it is drawn, and the errors are taken
// in the mover's frame, where the mover's own motion is none: only a real one (another player pushed him, the server
// put him elsewhere) is smoothed, by the same rule. The view goes over from the engine's and back to it without a jump.
static int		s_viewActive;
static int		s_viewPass;			// the pass the last view was worked out from
static double	s_viewReal;
static int		s_viewRoot;			// the moving mover he stood on then (its chain root), 0: none
static Vector	s_viewPlace;		// where the newest command left him then: in the mover's frame (0: the world's)
static mover_pose_t s_viewPose;		// how the mover was drawn then
static Vector	s_viewError;		// the error still to take out, and for how long
static float	s_viewErrorTime;
static cvar_t	*s_pSmoothTime;

// where he was before each of the last commands of this pass, in the frame of s_viewRoot
struct view_step_t
{
	int		valid;
	int		msec;
	Vector	place;
};
static view_step_t s_steps[4];
static int		s_numSteps;

static int		s_filterIndex;

#ifdef SBO_TEST_COMMANDS
// Test builds only: "test_cl_mp_trace <level> <entity index> | 0". Level 1: one MPT line per frame for that mover
// (where it is drawn and why); level 2: also one MPC line per predicted command. "test_cl_mp_off 1" turns mover
// prediction off on this client (the movewith-only behavior, to compare with).
static int		s_traceLevel;
static int		s_off;
static int		s_statCommands, s_statMovePlayer, s_statTests;	// per frame (MPT): predicted commands, carry / push checks, engine position tests

static void MP_OffCommand( void )
{
	s_off = ( gEngfuncs.Cmd_Argc() > 1 ) ? atoi( gEngfuncs.Cmd_Argv( 1 ) ) : 0;
	gEngfuncs.Con_Printf( "test_cl_mp_off: %d\n", s_off );
}
static int		s_traceIndex;

static void MP_TraceCommand( void )
{
	s_traceLevel = ( gEngfuncs.Cmd_Argc() > 1 ) ? atoi( gEngfuncs.Cmd_Argv( 1 ) ) : 0;
	s_traceIndex = ( gEngfuncs.Cmd_Argc() > 2 ) ? atoi( gEngfuncs.Cmd_Argv( 2 ) ) : 0;
	gEngfuncs.Con_Printf( "test_cl_mp_trace: level %d, entity %d\n", s_traceLevel, s_traceIndex );
}
#endif

// PM_PlayerTraceEx / PM_TestPlayerPositionEx filters (return 1 to ignore the physent)
static int MP_IgnoreAllButMover( physent_t *pe )
{
	return pe != &s_pmove->physents[s_filterIndex];
}

static int MP_IgnoreMover( physent_t *pe )
{
	return pe == &s_pmove->physents[s_filterIndex];
}

static float MP_AngleDiff( float a, float b )
{
	float d = fmod( a - b, 360.0f );
	if ( d > 180.0f )
		d -= 360.0f;
	else if ( d < -180.0f )
		d += 360.0f;
	return d;
}

// the way a train on path_tracks points when it looks along dir (UTIL_VecToAngles, and it "points west")
static void MP_TrackHeading( const Vector &dir, float *pitch, float *yaw )
{
	float flat = sqrt( dir[0] * dir[0] + dir[1] * dir[1] );
	*yaw = atan2( dir[1], dir[0] ) * ( 180.0 / M_PI ) + 180.0f;
	*pitch = atan2( dir[2], flat ) * ( 180.0 / M_PI );
}

/*
=================
MP_TrackAngles

A train on path_tracks (func_tracktrain) lead seconds after the anchor: CFuncTrackTrain::Next turns it every server
frame, by the angle left to a point its length ahead on the track x 10. So its turn is no steady one: it begins when
that point passes the next path_track, and dies out behind it. The server sends the turn of the moment, where it goes
on to the next track (the linear stop, the velocity after it) and its length.
=================
*/
static void MP_TrackAngles( const mover_t *m, float lead, Vector &angles )
{
	const float speed = m->velocity.Length(), speedAfter = m->velocityAfter.Length();
	Vector dir = s_vecZero, dirAfter = s_vecZero;
	if ( speed > 0 )
		dir = m->velocity * ( 1.0f / speed );
	if ( speedAfter > 0 )
		dirAfter = m->velocityAfter * ( 1.0f / speedAfter );

	// what it turns to now
	float pitchTo = m->anchor.angles[0] + m->avelocity[0] * MP_TRACK_LOOK;
	float yawTo = m->anchor.angles[1] + m->avelocity[1] * MP_TRACK_LOOK;
	const int pitches = ( m->track & MOVER_TRACK_PITCH ) != 0;

	float step;
	for ( float t = 0; lead - t > MP_TRACK_MIN_STEP; t += step )
	{
		step = fminf( lead - t, MP_TRACK_STEP );

		// one step ends where it goes on to the next track. No step is shorter than the least one, so t always grows
		const float toChange = m->stopLead - t;
		const bool changed = toChange <= MP_TRACK_MIN_STEP;
		if ( !changed && toChange < step )
			step = toChange;

		if ( speedAfter > 0 )
		{
			// the path_track is what it looks at when it goes on to the next one
			float left = speed * ( toChange + MP_TRACK_LOOK );
			float pitch, yaw;
			if ( changed )
			{
				MP_TrackHeading( dirAfter, &pitch, &yaw );
				yawTo = yaw;
				if ( pitches )
					pitchTo = pitch;
			}
			else if ( left < m->wheels )
			{
				MP_TrackHeading( dir * left + dirAfter * ( m->wheels - left ), &pitch, &yaw );
				yawTo = yaw;
				if ( pitches )
					pitchTo = pitch;
			}
		}
		else if ( changed )
		{
			break;		// the end of the track
		}

		float k = step / MP_TRACK_LOOK;
		angles[0] += MP_AngleDiff( pitchTo, angles[0] ) * k;
		angles[1] += MP_AngleDiff( yawTo, angles[1] ) * k;
	}
}

/*
=================
MP_Evaluate

The mover's pose lead seconds after the anchor. Before the anchor (a negative lead: only the continuity check) the
motion is run backwards.
=================
*/
static void MP_Evaluate( const mover_t *m, float lead, mover_pose_t *pose )
{
	if ( lead > MP_MAX_LEAD )
		lead = MP_MAX_LEAD;

	if ( m->track && lead > 0 )
	{
		float after = lead - m->stopLead;
		if ( after > MP_MAX_EXTRAPOLATE )
		{
			after = MP_MAX_EXTRAPOLATE;
			lead = m->stopLead + after;
		}

		pose->origin = m->anchor.origin + m->velocity * ( after > 0 ? m->stopLead : lead );
		if ( after > 0 )
			pose->origin = pose->origin + m->velocityAfter * after;

		pose->angles = m->anchor.angles;
		MP_TrackAngles( m, lead, pose->angles );
		pose->angles[2] += m->avelocity[2] * lead;
		return;
	}

	if ( m->stopLead < 0 )
	{
		if ( lead > MP_MAX_EXTRAPOLATE )
			lead = MP_MAX_EXTRAPOLATE;

		pose->origin = m->anchor.origin + m->velocity * lead;
		pose->angles = m->anchor.angles + m->avelocity * lead;
		return;
	}

	if ( lead <= m->stopLead )
	{
		pose->origin = m->anchor.origin + m->velocity * lead;
		pose->angles = m->anchor.angles + m->avelocity * lead;
		return;
	}

	float after = lead - m->stopLead;
	if ( after > MP_MAX_EXTRAPOLATE )
		after = MP_MAX_EXTRAPOLATE;

	// the linear stop ends a rotation only when the server says so (func_platrot, a turning func_train that stops); a
	// func_train with avelocity spins on
	pose->origin = m->anchor.origin + m->velocity * m->stopLead + m->velocityAfter * after;
	pose->angles = m->anchor.angles + m->avelocity * ( m->stopAngular ? m->stopLead : m->stopLead + after );
}

static int MP_PoseEqual( const mover_pose_t *a, const mover_pose_t *b )
{
	return a->origin == b->origin && a->angles == b->angles;
}

/*
=================
MP_StopLead

When the received move reaches its stop: linear: the stop point's coordinate along the direction of motion
(fuser1); angular: the angle still to turn on the fastest turning axis (fuser2), so a turn of more than 360 degrees
stops where it should. < 0: no known stop. A server older than 2.4.0 sends them in impacttime / starttime, which are 0
now: the sum is the one that is sent.
=================
*/
static float MP_StopLead( const mover_t *m, const entity_state_t *state )
{
	if ( ( state->iuser1 & MOVER_STOP_LINEAR ) )
	{
		float speed = m->velocity.Length();
		if ( speed <= 0 )
			return -1;

		float stop = state->fuser1 + state->impacttime;
		float lead = ( stop - DotProduct( m->anchor.origin, m->velocity ) / speed ) / speed;
		return ( lead > 0 ) ? lead : 0;
	}

	if ( ( state->iuser1 & MOVER_STOP_ANGULAR ) )
	{
		int axis = 0;
		for ( int i = 1; i < 3; i++ )
		{
			if ( fabs( m->avelocity[i] ) > fabs( m->avelocity[axis] ) )
				axis = i;
		}

		float rate = fabs( m->avelocity[axis] );
		if ( rate <= 0 )
			return -1;

		// the angle still to turn on that axis, signed (the server sends it with the anchor's angles)
		float left = state->fuser2 + state->starttime;
		if ( m->avelocity[axis] < 0 )
			left = -left;
		if ( left < 0 )
			left = 0;

		return left / rate;
	}

	return -1;
}

/*
=================
MP_SetupMover

Once per prediction pass: the move as last received, and whether it agrees with the pose shown last frame.
=================
*/
static void MP_SetupMover( mover_t *m, cl_entity_t *ent, double real )
{
	const entity_state_t *state = &ent->curstate;

	if ( m->modelindex != state->modelindex )
	{
		memset( m, 0, sizeof( *m ) );
		m->modelindex = state->modelindex;
	}

	// the move received before this one (a reversal is told from it)
	Vector prevVelocity = m->velocity, prevAvelocity = m->avelocity;

	m->pass = s_pass;
	m->anchor.origin = state->origin;
	m->anchor.angles = state->angles;
	m->velocity = state->basevelocity;
	m->avelocity = state->startpos;
	m->velocityAfter = ( state->iuser1 & MOVER_STOP_LINEAR ) ? Vector( state->endpos ) : s_vecZero;
	m->stopLead = MP_StopLead( m, state );
	m->stopAngular = ( state->iuser1 & MOVER_STOP_ANGULAR ) != 0;	// alone, or with the linear stop: the turn ends there
	m->track = ( m->stopLead >= 0 ) ? state->iuser1 & ( MOVER_TRACK | MOVER_TRACK_PITCH ) : 0;
	m->wheels = m->track ? state->fuser2 : 0;
	m->anchorTau = s_passStartTau;
	m->blocked = 0;
	m->passPose = m->anchor;
	m->passTau = s_passStartTau;
	m->passEffTau = s_passStartTau;

	float dtReal = ( m->rampReal > 0 ) ? (float)( real - m->rampReal ) : 0.0f;
	if ( dtReal < 0 )
		dtReal = 0;
	else if ( dtReal > 0.1f )
		dtReal = 0.1f;
	m->rampReal = real;

	if ( !m->hasShown || real - m->shownReal > MP_HISTORY_TIMEOUT )
	{
		// nothing shown recently to stay continuous with: start from the received pose
		m->limitTau = m->anchorTau;
		return;
	}

	// does the move as received now pass through the pose shown last frame, at that pose's time?
	mover_pose_t check;
	float lc = (float)( m->shownEffTau - m->anchorTau );
	MP_Evaluate( m, lc, &check );

	float dist = ( check.origin - m->shown.origin ).Length();
	float angle = 0;
	for ( int i = 0; i < 3; i++ )
	{
		float d = fabs( MP_AngleDiff( check.angles[i], m->shown.angles[i] ) );
		if ( d > angle )
			angle = d;
	}

	float speed = m->velocity.Length(), turn = m->avelocity.Length();
	if ( m->track && lc > 0 )
	{
		// a train on path_tracks: the speed and the turn it has there, maybe on the next track already, or had when it
		// was shown there
		mover_pose_t before;
		MP_Evaluate( m, lc - MP_TRACK_STEP, &before );
		speed = fmaxf( speed, prevVelocity.Length() );
		speed = fmaxf( speed, ( check.origin - before.origin ).Length() / MP_TRACK_STEP );
		turn = fmaxf( turn, ( check.angles - before.angles ).Length() / MP_TRACK_STEP );
	}

	float distTol = MP_CONTINUITY_DIST + speed * MP_CONTINUITY_TIME;
	float angleTol = MP_CONTINUITY_ANGLE + turn * MP_CONTINUITY_TIME;
	if ( dist <= distTol && angle <= angleTol )
	{
		m->limitTau += dtReal * MP_CATCHUP_RATE;
	}
	else
	{
		// news (started, blocked, reversed, new speed): continue from the lead nearest to the pose shown. It may be
		// before the anchor (negative): a mover that reversed was shown ahead along its old direction, and it goes on
		// from there along its new one, catching up at MP_CATCHUP_RATE, instead of jumping back
		float best = 0;
		float speed2 = DotProduct( m->velocity, m->velocity );
		float aspeed2 = DotProduct( m->avelocity, m->avelocity );
		if ( speed2 > 0 )
		{
			best = DotProduct( m->shown.origin - m->anchor.origin, m->velocity ) / speed2;
		}
		else if ( aspeed2 > 0 )
		{
			Vector d;
			for ( int i = 0; i < 3; i++ )
				d[i] = MP_AngleDiff( m->shown.angles[i], m->anchor.angles[i] );
			best = DotProduct( d, m->avelocity ) / aspeed2;
		}
		else if ( !m->settling )
		{
			// it stopped: slide from the pose shown to where it stands (once: a slide under way goes on, it is not
			// started again from where it got to)
			m->settling = 1;
			m->settleFrom = m->shown;
			m->settleReal = real;
		}

		if ( best > lc )
			best = lc;
		// before the received pose only when the mover reversed (it was shown ahead along its old direction); any
		// other news (a start, a new speed, the small mismatch of a received pose's time) starts at the received pose
		// at the earliest, else the lead would drift backwards pass after pass
		bool reversed = DotProduct( m->velocity, prevVelocity ) < 0 || DotProduct( m->avelocity, prevAvelocity ) < 0;
		if ( best < ( reversed ? -MP_MAX_LEAD : 0.0f ) )
			best = reversed ? -MP_MAX_LEAD : 0.0f;

		m->limitTau = m->anchorTau + best;
	}

	if ( m->limitTau > m->anchorTau + MP_MAX_LEAD )
		m->limitTau = m->anchorTau + MP_MAX_LEAD;
}

// a world direction in the mover's frame, as the engine's rotated brush model clipping: ( d.forward, -d.right, d.up )
static Vector MP_ToLocal( const Vector &d, const Vector &angles )
{
	Vector forward, right, up;
	AngleVectors( angles, forward, right, up );
	return Vector( DotProduct( d, forward ), -DotProduct( d, right ), DotProduct( d, up ) );
}

static Vector MP_ToWorld( const Vector &local, const Vector &angles )
{
	Vector forward, right, up;
	AngleVectors( angles, forward, right, up );
	return forward * local.x - right * local.y + up * local.z;
}

static void MP_TransformPoint( const Vector &point, const mover_pose_t *from, const mover_pose_t *to, Vector &out )
{
	if ( from->angles == to->angles )
	{
		out = point + ( to->origin - from->origin );
		return;
	}

	out = to->origin + MP_ToWorld( MP_ToLocal( point - from->origin, from->angles ), to->angles );
}

/*
=================
MP_MovePlayer

What SV_PushMove / SV_PushRotate do to the player when the pusher moves from one pose to the next: standing on it,
he is moved with it; otherwise, if its new pose overlaps him, he is pushed by its move. The push is traced against
everything but the mover. If he is still inside the mover, it is blocked: returns 0, the player is not moved.
=================
*/
// Can the mover touch the player on its way from one pose to the other? Its box swept over both poses (a turned
// mover: its bounding sphere) against his. A no skips the engine's position test, which walks every physent: on a map
// with hundreds of moving children that test, once per child and command, cost more than the rest of the frame
// (co_movewith_test at 300 ms: 15-25 fps).
static int MP_NearPlayer( const physent_t *pe, const mover_pose_t *from, const mover_pose_t *to )
{
	if ( !pe->model )
		return 1;
	Vector mins = pe->model->mins, maxs = pe->model->maxs;
	if ( mins == maxs )
		return 1;	// no bounds known: the full test
	if ( from->angles != s_vecZero || to->angles != s_vecZero )
	{
		float r = mins.Length();
		if ( maxs.Length() > r )
			r = maxs.Length();
		mins = Vector( -r, -r, -r );
		maxs = Vector( r, r, r );
	}

	Vector pmins = s_pmove->player_mins[ s_pmove->usehull & 3 ], pmaxs = s_pmove->player_maxs[ s_pmove->usehull & 3 ];
	if ( pmins == pmaxs )
	{
		pmins = Vector( -16, -16, -36 );
		pmaxs = Vector( 16, 16, 36 );
	}
	for ( int k = 0; k < 3; k++ )
	{
		float lo = fminf( from->origin[k], to->origin[k] ) + mins[k] - 2;
		float hi = fmaxf( from->origin[k], to->origin[k] ) + maxs[k] + 2;
		if ( s_pmove->origin[k] + pmaxs[k] < lo || s_pmove->origin[k] + pmins[k] > hi )
			return 0;
	}
	return 1;
}

static int MP_MovePlayer( int index, const mover_pose_t *from, const mover_pose_t *to, int grounded )
{
	pmtrace_t trace;

	s_filterIndex = index;

#ifdef SBO_TEST_COMMANDS
	s_statMovePlayer++;
#endif
	if ( !grounded && !MP_NearPlayer( &s_pmove->physents[index], from, to ) )
		return 1;	// too far to touch him
#ifdef SBO_TEST_COMMANDS
	if ( !grounded )
		s_statTests++;
#endif
	if ( !grounded && s_pmove->PM_TestPlayerPositionEx( s_pmove->origin, &trace, MP_IgnoreAllButMover ) != index )
		return 1;	// not touched

	Vector start = s_pmove->origin;
	Vector end;
	MP_TransformPoint( start, from, to, end );

	trace = s_pmove->PM_PlayerTraceEx( start, end, PM_NORMAL, MP_IgnoreMover );

	Vector moved = start;
	if ( trace.fraction > 0 && !trace.allsolid )
		moved = trace.endpos;

	if ( s_pmove->PM_TestPlayerPositionEx( moved, &trace, MP_IgnoreAllButMover ) == index )
		return 0;	// blocked

	s_pmove->origin = moved;
	return 1;
}

static int MP_PlayerInteracts( const playermove_t *ppmove )
{
	if ( ppmove->dead || ppmove->spectator || ppmove->iuser1 )
		return 0;

	if ( ppmove->movetype == MOVETYPE_NOCLIP || ppmove->movetype == MOVETYPE_NONE || ppmove->movetype == MOVETYPE_FOLLOW )
		return 0;

	return ppmove->PM_PlayerTraceEx != NULL && ppmove->PM_TestPlayerPositionEx != NULL;
}

// the root of a client-placed movewith chain (the entity itself when it isn't such a child)
static int MP_ChainRoot( int index )
{
	for ( int depth = 0; depth < 16 && index > 0 && index < MP_MAX_ENTS; depth++ )
	{
		cl_entity_t *ent = gEngfuncs.GetEntityByIndex( index );
		int parent = ent ? MoveWith_ClientParent( ent ) : 0;
		if ( !parent )
			break;
		index = parent;
	}
	return index;
}

// it moves by prediction now: not one that only could (a closed door, a func_wall)
static int MP_IsMoving( const mover_t *m )
{
	return m->velocity != s_vecZero || m->avelocity != s_vecZero || m->settling;
}

// The place the player is at before this command, for his view: the newest command of the last view's frame ended
// there too, so what differs is a prediction error (MP_PredictionError)
static void MP_NoteStep( const playermove_t *ppmove )
{
	if ( s_passCommands == 0 )
		s_numSteps = 0;
	const int max = sizeof( s_steps ) / sizeof( s_steps[0] );
	if ( s_numSteps == max )
	{
		memmove( &s_steps[0], &s_steps[1], ( max - 1 ) * sizeof( s_steps[0] ) );
		s_numSteps--;
	}

	view_step_t *s = &s_steps[s_numSteps++];
	s->msec = ppmove->cmd.msec;
	s->valid = 1;
	s->place = ppmove->origin;
	if ( s_viewRoot > 0 )
	{
		const mover_t *m = &s_movers[s_viewRoot];
		s->valid = ( m->placed == s_command );
		s->place = MP_ToLocal( s->place - m->passPose.origin, m->passPose.angles );
	}
}

// By its index, not by physent_t::player: the engine sets that for a player and never takes it back when another entity
// gets the slot, so every mover in a slot a player once had kept it
static int MP_IsMoverPhysent( const physent_t *pe )
{
	return pe->info > gEngfuncs.GetMaxClients() && pe->movetype == MOVETYPE_PUSH && pe->solid == SOLID_BSP && pe->model
		&& pe->info < MP_MAX_ENTS;
}

static int MP_IgnoreAllButPushers( physent_t *pe )
{
	return !MP_IsMoverPhysent( pe );
}

// The mover (its chain's root) under a player standing at this place, at most reach below his feet; 0: none
static int MP_GroundRoot( const Vector &origin, int ducked, float reach )
{
	Vector start = origin + Vector( 0.0f, 0.0f, 1.0f );
	Vector end = origin - Vector( 0.0f, 0.0f, reach );
	int usehull = s_pmove->usehull;

	s_pmove->usehull = ducked ? 1 : 0;
	pmtrace_t trace = s_pmove->PM_PlayerTraceEx( start, end, PM_NORMAL, MP_IgnoreAllButPushers );
	if ( trace.startsolid || trace.allsolid )
	{
		// a wall of the mover touches him: the floor under his middle
		s_pmove->usehull = 2;	// a point
		start = origin;
		end.z = origin.z - ( ducked ? 18.0f : 36.0f ) - reach;
		trace = s_pmove->PM_PlayerTraceEx( start, end, PM_NORMAL, MP_IgnoreAllButPushers );
	}
	s_pmove->usehull = usehull;

	if ( trace.startsolid || trace.allsolid || trace.fraction >= 1.0f || trace.ent <= 0 || trace.ent >= s_pmove->numphysent
		|| trace.plane.normal[2] < 0.7f )
		return 0;
	return MP_ChainRoot( s_pmove->physents[trace.ent].info );
}

/*
=================
MP_FindRiders

Which mover each other player rides: told once per received state, where he and the movers are of the same time (the
physents at a pass's first command, the movewith children placed on their parents). A trace with his hull against the
pushing physents: the box of a mover says nothing about where its floor is (a lift with a roof, a car with walls), and
the floor can be a movewith child. A rider who jumps stays one while the same mover is under him.
=================
*/
static void MP_FindRiders( double real )
{
	cl_entity_t *local = gEngfuncs.GetLocalPlayer();
	if ( !local || local->curstate.messagenum == s_ridersMessage )
		return;
	s_ridersMessage = local->curstate.messagenum;

	bool moving = false;
	for ( int i = 1; i < s_pmove->numphysent && !moving; i++ )
	{
		const physent_t *pe = &s_pmove->physents[i];
		if ( MP_IsMoverPhysent( pe ) && s_movers[pe->info].placed == s_command )
			moving = ( real - s_movers[pe->info].movingReal < MP_MOVED_TIME );
	}

	int maxClients = gEngfuncs.GetMaxClients();
	for ( int p = 1; p <= maxClients && p <= MAX_CLIENTS; p++ )
	{
		rider_t *r = &s_riders[p];
		int lastRoot = r->states[r->newest].root;
		r->newest = ( r->newest + 1 ) & ( MP_RIDER_HISTORY - 1 );
		ride_state_t *s = &r->states[r->newest];
		s->time = local->curstate.msg_time;
		s->root = 0;

		cl_entity_t *pl = moving ? gEngfuncs.GetEntityByIndex( p ) : NULL;
		if ( !pl || pl == local || !pl->player || pl->curstate.messagenum != local->curstate.messagenum )
			continue;

		Vector origin = pl->curstate.origin;
		int ducked = pl->curstate.usehull;
		int root = MP_GroundRoot( origin, ducked, MP_STAND_REACH );
		if ( !root && lastRoot )
		{
			// his mover can stand off its received pose already (it reversed, or it slides to its stop)
			Vector there = origin;
			const mover_t *m = &s_movers[lastRoot];
			if ( m->placed == s_command )
				MP_TransformPoint( origin, &m->anchor, &m->candidate, there );
			if ( MP_GroundRoot( there, ducked, MP_JUMP_REACH ) == lastRoot )
				root = lastRoot;
		}
		if ( !root || s_movers[root].placed != s_command )
			continue;	// none, or not one that is predicted

		const mover_pose_t *pose = &s_movers[root].anchor;
		s->root = root;
		s->height = ducked ? 18.0f : 36.0f;
		s->feet = MP_ToLocal( origin - Vector( 0.0f, 0.0f, s->height ) - pose->origin, pose->angles );
	}
}

// The mover a player rides at this (server) time and his place on it, between two received states; 0: none
static int MP_RiderAt( const rider_t *r, float time, Vector &feet, float &height )
{
	const ride_state_t *after = NULL;
	for ( int i = 0; i < MP_RIDER_HISTORY; i++ )
	{
		const ride_state_t *s = &r->states[( r->newest - i ) & ( MP_RIDER_HISTORY - 1 )];
		if ( s->time <= 0 )
			break;
		if ( s->time <= time )
		{
			feet = s->feet;
			height = s->height;
			if ( s->root && after && after->root == s->root && after->time > s->time )
			{
				float f = ( time - s->time ) / ( after->time - s->time );
				feet = feet + ( after->feet - feet ) * f;
				height += ( after->height - height ) * f;
			}
			return s->root;
		}
		after = s;
	}
	return 0;
}

/*
=================
MoverPrediction_PlaceMovers

Phase 1, before movewith composes its children: every pushing physent (not a client-placed child) is put at its pose
for this command. The player is not touched yet.
=================
*/
void MoverPrediction_PlaceMovers( struct playermove_s *ppmove )
{
	s_command++;

	if ( ppmove->server )
		return;
#ifdef SBO_TEST_COMMANDS
	if ( s_off )
		return;
#endif

	// observers move through everything; their view of the movers is the engine's
	if ( ppmove->spectator || ppmove->iuser1 )
		return;

	s_pmove = ppmove;

	double tau = ppmove->time * 0.001;
	double real = gEngfuncs.GetAbsoluteTime();

	// a new prediction pass: a new client frame (the client time, which is the same for every command the engine
	// replays in one frame; the absolute time is a running clock and differs between those calls), or the engine
	// predicts again from the last received state: the time goes back, or stays when the last pass was one command
	double frameTime = gEngfuncs.GetClientTime();
	bool again = tau < s_lastTau || ( s_passMsec > 0 && tau == s_passStartTau );
	if ( frameTime != s_lastCallReal || again )
	{
		// developer 1: once a second while something moves, the last complete pass: its commands, the time base on
		// this engine and the lead of its newest command
		if ( s_passMovers && real - s_debugReal > 1.0 )
		{
			s_debugReal = real;
			gEngfuncs.Con_DPrintf( "MoverPrediction: %d moving, pass of %d commands, first %.3f, last %.3f, client time %.3f, lead %.3f\n",
				s_passMovers, s_passCommands, s_passStartTau, s_passLastTau, s_passFrameTime, s_passLastLead );
		}
		s_passCommands = 0;
		s_passMsec = 0;
		s_passMovers = 0;
		s_passLastLead = 0;
		s_passFrameTime = frameTime;
		s_pass++;
		s_passStartTau = tau;
		s_groundEnt = -1;
		s_lastPassReal = real;
	}
	s_passMsec += ppmove->cmd.msec;
	s_lastCallReal = frameTime;
	s_lastTau = tau;

#ifdef SBO_TEST_COMMANDS
	s_statCommands++;
	if ( s_traceLevel >= 2 )
		gEngfuncs.Con_Printf( "MPC %.4f %.4f pass %d tau %.4f msec %d ft %.4f org %.2f %.2f %.2f\n", real, frameTime, s_pass,
			tau, ppmove->cmd.msec, ppmove->frametime, ppmove->origin[0], ppmove->origin[1], ppmove->origin[2] );
#endif

	for ( int i = 1; i < ppmove->numphysent; i++ )
	{
		physent_t *pe = &ppmove->physents[i];
		if ( !MP_IsMoverPhysent( pe ) )
			continue;

		cl_entity_t *ent = gEngfuncs.GetEntityByIndex( pe->info );
		if ( !ent )
			continue;

		// a movewith child the client places on its parent is sent with its local pose: it is composed on its parent
		// (MoveWith_PlayerMove), not predicted from its own state
		if ( MoveWith_ClientParent( ent ) )
			continue;

		mover_t *m = &s_movers[pe->info];
		if ( m->pass != s_pass || m->modelindex != ent->curstate.modelindex )
			MP_SetupMover( m, ent, real );
		if ( MP_IsMoving( m ) )
			m->movingReal = real;

		float lead = (float)( tau - m->anchorTau ) - m->blocked;
		float limit = (float)( m->limitTau - m->anchorTau );
		if ( lead > limit )
			lead = limit;
		if ( lead < -MP_MAX_LEAD )
			lead = -MP_MAX_LEAD;

		MP_Evaluate( m, lead, &m->candidate );
		m->candidateEffTau = m->anchorTau + lead;

		if ( m->settling )
		{
			float f = (float)( ( real - m->settleReal ) / MP_DRAW_BLEND_TIME );
			if ( f >= 1 || m->velocity != s_vecZero || m->avelocity != s_vecZero )
			{
				m->settling = 0;
			}
			else
			{
				if ( f < 0 )
					f = 0;
				for ( int k = 0; k < 3; k++ )
				{
					m->candidate.origin[k] = m->settleFrom.origin[k] + ( m->candidate.origin[k] - m->settleFrom.origin[k] ) * f;
					m->candidate.angles[k] = m->settleFrom.angles[k] + MP_AngleDiff( m->candidate.angles[k], m->settleFrom.angles[k] ) * f;
				}
			}
		}
		m->placed = s_command;

		pe->origin = m->candidate.origin;
		pe->angles = m->candidate.angles;
	}

	if ( s_viewActive )
		MP_NoteStep( ppmove );
}

// a chain held: its root's candidate goes back to the previous command's pose, its time stands still for this step
static void MP_HoldChain( int root, double tau )
{
	if ( root <= 0 || root >= MP_MAX_ENTS )
		return;

	mover_t *m = &s_movers[root];
	if ( m->placed != s_command )
		return;		// not a predicted mover (a monster, a cycler...): nothing to hold on the client

	m->blocked += (float)( tau - m->passTau );
	m->candidate = m->passPose;
	m->candidateEffTau = m->passEffTau;

	for ( int i = 1; i < s_pmove->numphysent; i++ )
	{
		physent_t *pe = &s_pmove->physents[i];
		if ( pe->info == root && MP_IsMoverPhysent( pe ) )
		{
			pe->origin = m->candidate.origin;
			pe->angles = m->candidate.angles;
		}
	}
}

/*
=================
MoverPrediction_MovePlayer

Phase 2, after movewith composed its children on the placed movers: the player is carried / pushed by every pushing
physent whose pose changed since the previous command (a predicted mover or a composed child), the part he stands on
first. The other parts of the chain he stands on move with his ground and don't push him. A part that stays inside
him holds its whole chain for this step; then the chain is composed again.
=================
*/
void MoverPrediction_MovePlayer( struct playermove_s *ppmove )
{
	if ( ppmove->server || ppmove->spectator || ppmove->iuser1 || s_pmove != ppmove )
		return;
#ifdef SBO_TEST_COMMANDS
	if ( s_off )
		return;
#endif

	double tau = ppmove->time * 0.001;
	double real = gEngfuncs.GetAbsoluteTime();
	int interacts = MP_PlayerInteracts( ppmove );
	int movers = 0;
	float newestLead = 0;

	if ( s_passCommands == 0 )
		MP_FindRiders( real );

	// where the player was before each chain first moved him this step: a chain that is then held gives that back,
	// as the server's blocked pusher puts back what it moved
	int chainRoot[16];
	Vector chainBefore[16];
	int numChains = 0;

	for ( int order = 0; order < 2 && interacts; order++ )
	{
		for ( int i = 1; i < ppmove->numphysent; i++ )
		{
			physent_t *pe = &ppmove->physents[i];
			if ( !MP_IsMoverPhysent( pe ) )
				continue;

			int grounded = ( s_groundEnt == pe->info );
			if ( ( order == 0 ) != ( grounded != 0 ) )
				continue;	// the ground first, then the rest

			cl_entity_t *ent = gEngfuncs.GetEntityByIndex( pe->info );
			if ( !ent )
				continue;

			mover_pose_t from, to;
			to.origin = pe->origin;
			to.angles = pe->angles;

			int root = pe->info;
			if ( MoveWith_ClientParent( ent ) )
			{
				child_t *c = &s_children[pe->info];
				if ( c->pass != s_pass )
					continue;	// the first command of the pass: no move yet
				from = c->pose;
				root = MP_ChainRoot( pe->info );
			}
			else
			{
				mover_t *m = &s_movers[pe->info];
				if ( m->placed != s_command )
					continue;
				from = m->passPose;
			}

			if ( MP_PoseEqual( &from, &to ) )
				continue;

			// The other parts of the chain he stands on move with his ground, which carried him first: they no longer
			// touch him, unless something cut his carry short (a wall). Then the part that runs into him pushes him,
			// and if he can't move, it is blocked and the whole chain holds, as on the server.
			int c = 0;
			while ( c < numChains && chainRoot[c] != root )
				c++;
			if ( c == numChains && numChains < 16 )
			{
				chainRoot[numChains] = root;
				chainBefore[numChains++] = ppmove->origin;
			}

			if ( !MP_MovePlayer( i, &from, &to, grounded ) )
			{
				// blocked: the chain's root stays and its time stands still for that step, its children follow, and
				// what the chain moved the player this step is undone
				if ( c < numChains )
					ppmove->origin = chainBefore[c];
				MP_HoldChain( root, tau );
				MoveWith_PlayerMove( ppmove );
			}
		}
	}

	// commit this command's poses
	for ( int i = 1; i < ppmove->numphysent; i++ )
	{
		physent_t *pe = &ppmove->physents[i];
		if ( !MP_IsMoverPhysent( pe ) )
			continue;

		cl_entity_t *ent = gEngfuncs.GetEntityByIndex( pe->info );
		if ( !ent )
			continue;

		if ( MoveWith_ClientParent( ent ) )
		{
			child_t *c = &s_children[pe->info];
			c->pass = s_pass;
			c->pose.origin = pe->origin;
			c->pose.angles = pe->angles;
			continue;
		}

		mover_t *m = &s_movers[pe->info];
		if ( m->placed != s_command )
			continue;

		m->passPose = m->candidate;
		m->passTau = tau;
		m->passEffTau = m->candidateEffTau;

		m->hasShown = 1;
		m->shown = m->candidate;
		m->shownEffTau = m->candidateEffTau;
		m->shownReal = real;

		if ( m->velocity != s_vecZero || m->avelocity != s_vecZero )
		{
			movers++;
			newestLead = (float)( m->candidateEffTau - m->anchorTau );
		}
	}

	// for the developer line of this pass (MoverPrediction_PlaceMovers prints it when the next pass starts)
	s_passCommands++;
	s_passLastTau = tau;
	if ( movers )
	{
		s_passMovers = movers;
		s_passLastLead = newestLead;
	}
}

void MoverPrediction_PostMove( struct playermove_s *ppmove )
{
	if ( ppmove->server || ppmove->spectator || ppmove->iuser1 )
		return;

	s_groundEnt = -1;
	if ( ppmove->onground > 0 && ppmove->onground < ppmove->numphysent )
		s_groundEnt = ppmove->physents[ppmove->onground].info;

	s_lastGroundEnt = ppmove->dead ? -1 : s_groundEnt;	// a body is not carried (MP_PlayerInteracts)
	s_lastPlayerOrigin = ppmove->origin;
}

#ifdef SBO_TEST_COMMANDS
static void MP_TraceFrame( const mover_t *m, const cl_entity_t *ent, double real, int current, const Vector &interp )
{
	if ( s_traceLevel < 1 || ent->index != s_traceIndex )
		return;

	gEngfuncs.Con_Printf( "MPT %.4f %.4f cur %d pass %d cmds %d first %.4f last %.4f anchor %.2f %.2f %.2f msg %.4f %d "
		"interp %.2f %.2f %.2f shown %.2f %.2f %.2f lead %.4f limit %.4f blend %.2f drawn %.2f %.2f %.2f vel %.1f %.1f %.1f "
		"shift %.4f view %d cmds %d carries %d tests %d\n",
		real, gEngfuncs.GetClientTime(), current, m->pass, s_passCommands, s_passStartTau, s_passLastTau,
		m->anchor.origin[0], m->anchor.origin[1], m->anchor.origin[2], ent->curstate.msg_time, ent->curstate.messagenum,
		interp[0], interp[1], interp[2], m->shown.origin[0], m->shown.origin[1], m->shown.origin[2],
		m->shownEffTau - m->anchorTau, m->limitTau - m->anchorTau, m->drawBlend, ent->origin[0], ent->origin[1],
		ent->origin[2], m->velocity[0], m->velocity[1], m->velocity[2], s_clockShift, s_viewActive, s_statCommands, s_statMovePlayer, s_statTests );
	s_statCommands = s_statMovePlayer = s_statTests = 0;
}
#endif

/*
=================
MP_UpdateClock

Once per frame, before the first mover is drawn: the drawing clock follows the newest command's time on average.
=================
*/
static void MP_UpdateClock( double real )
{
	if ( s_clockFrame == s_drawFrame )
		return;
	s_clockFrame = s_drawFrame;

	double sample = s_passLastTau - real;
	if ( !s_clockValid || fabs( sample - s_clockOffset ) > MP_CLOCK_RESET )
	{
		s_clockOffset = sample;
	}
	else
	{
		double k = ( real - s_clockReal ) / MP_CLOCK_SMOOTH;
		if ( k > 1 )
			k = 1;
		else if ( k < 0 )
			k = 0;
		s_clockOffset += ( sample - s_clockOffset ) * k;
	}
	s_clockReal = real;
	s_clockValid = 1;

	float shift = (float)( real + s_clockOffset - s_passLastTau );
	if ( shift > MP_CLOCK_MAX_SHIFT )
		shift = MP_CLOCK_MAX_SHIFT;
	else if ( shift < -MP_CLOCK_MAX_SHIFT )
		shift = -MP_CLOCK_MAX_SHIFT;
	s_clockShift = shift;
}

// the mover's pose at the drawing clock: its shown (newest command's) pose moved on by the clock's shift along the
// same move. Not while the player holds it or it settles (those poses are not a time on its move)
static void MP_SmoothPose( mover_t *m )
{
	m->smooth = m->shown;
	if ( m->blocked > 0 || m->settling )
		return;

	float lead = (float)( m->shownEffTau - m->anchorTau ) + s_clockShift;
	float limit = (float)( m->limitTau - m->anchorTau );
	if ( lead > limit )
		lead = limit;
	if ( lead < -MP_MAX_LEAD )
		lead = -MP_MAX_LEAD;
	MP_Evaluate( m, lead, &m->smooth );
}

/*
=================
MoverPrediction_AddEntity

The engine draws a mover where it was ex_interp before the last update; the predicted local player stands on it as
it will be when his newest command runs. While he rides it or is next to it, it is drawn at that pose, so it stays
under his feet / where he collides with it (blended in and out). Others see each other's movers as the engine draws
them.
=================
*/
void MoverPrediction_AddEntity( int type, struct cl_entity_s *ent )
{
#ifdef SBO_TEST_COMMANDS
	if ( s_off )
		return;
#endif
	if ( type != ET_NORMAL || !ent || ent->index <= 0 || ent->index >= MP_MAX_ENTS )
		return;

	if ( MoveWith_ClientParent( ent ) )
		return;		// a movewith child: placed on its (predicted) parent by movewith

	mover_t *m = &s_movers[ent->index];
	if ( !m->modelindex || m->modelindex != ent->curstate.modelindex )
		return;

	double real = gEngfuncs.GetAbsoluteTime();
	MP_UpdateClock( real );

	// only with this frame's prediction (none for an observer, with cl_predict 0, ...)
	int current = m->hasShown && real - m->shownReal < 0.05 && real - s_lastPassReal < 0.05;

	float target = 0;
	if ( current )
	{
		// he stands on it, or on a movewith child of it (the chain's parts are placed on this pose)
		if ( s_lastGroundEnt == ent->index || ( s_lastGroundEnt > 0 && MP_ChainRoot( s_lastGroundEnt ) == ent->index ) )
		{
			target = 1;
		}
		else if ( m->velocity != s_vecZero || m->avelocity != s_vecZero || m->drawBlend > 0 )
		{
			// near its box at the predicted pose (a rotating one: its bounding sphere)
			Vector mins = ent->curstate.mins, maxs = ent->curstate.maxs;
			if ( m->avelocity != s_vecZero || m->shown.angles != s_vecZero )
			{
				float r = mins.Length();
				if ( maxs.Length() > r )
					r = maxs.Length();
				mins = Vector( -r, -r, -r );
				maxs = Vector( r, r, r );
			}

			Vector absmin = m->shown.origin + mins;
			Vector absmax = m->shown.origin + maxs;
			const float nearDist = MP_DRAW_NEAR + 36;	// + the player's half size

			if ( s_lastPlayerOrigin.x > absmin.x - nearDist && s_lastPlayerOrigin.x < absmax.x + nearDist
				&& s_lastPlayerOrigin.y > absmin.y - nearDist && s_lastPlayerOrigin.y < absmax.y + nearDist
				&& s_lastPlayerOrigin.z > absmin.z - nearDist && s_lastPlayerOrigin.z < absmax.z + nearDist )
			{
				target = 1;
			}
		}
	}

	float dt = ( m->drawReal > 0 ) ? (float)( real - m->drawReal ) : 0.0f;
	m->drawReal = real;
	if ( dt < 0 || dt > 0.1f )
		dt = 0.1f;

	float step = dt / MP_DRAW_BLEND_TIME;
	if ( m->drawBlend < target )
	{
		m->drawBlend += step;
		if ( m->drawBlend > target )
			m->drawBlend = target;
	}
	else if ( m->drawBlend > target )
	{
		m->drawBlend -= step;
		if ( m->drawBlend < target )
			m->drawBlend = target;
	}

#ifdef SBO_TEST_COMMANDS
	Vector traceInterp = ent->origin;
#endif
	if ( m->drawBlend <= 0 || !current )
	{
		if ( !current )
			m->drawBlend = 0;
#ifdef SBO_TEST_COMMANDS
		MP_TraceFrame( m, ent, real, current, traceInterp );
#endif
		return;
	}

	float b = m->drawBlend;
	MP_SmoothPose( m );
	for ( int i = 0; i < 3; i++ )
	{
		ent->origin[i] += ( m->smooth.origin[i] - ent->origin[i] ) * b;
		ent->angles[i] += MP_AngleDiff( m->smooth.angles[i], ent->angles[i] ) * b;
	}
	m->drawPose.origin = ent->origin;
	m->drawPose.angles = ent->angles;
#ifdef SBO_TEST_COMMANDS
	MP_TraceFrame( m, ent, real, current, traceInterp );
#endif
	m->drawnFrame = s_drawFrame;
}

/*
=================
MoverPrediction_CreateEntities

HUD_CreateEntities, after every entity of the frame is in: another player riding a mover (MP_FindRiders) that is drawn
at its predicted pose is drawn at his place on it, so he stands on it instead of sinking into a rising lift, floating
above a sinking one or trailing behind a train. The engine draws both in the past together otherwise.
=================
*/
void MoverPrediction_CreateEntities( void )
{
	double real = gEngfuncs.GetAbsoluteTime();
	float step = ( s_ridersReal > 0 ) ? (float)( ( real - s_ridersReal ) / MP_RIDER_BLEND_TIME ) : 1.0f;
	s_ridersReal = real;
	if ( step < 0 )
		step = 0;

	// the time the engine draws him at
	float drawTime = gEngfuncs.GetClientTime() - ( s_pInterp ? s_pInterp->value : 0.1f );

	cl_entity_t *local = gEngfuncs.GetLocalPlayer();
	int maxClients = gEngfuncs.GetMaxClients();
	for ( int p = 1; p <= maxClients && p <= MAX_CLIENTS; p++ )
	{
		rider_t *r = &s_riders[p];
		Vector feet;
		float height;
		int root = MP_RiderAt( r, drawTime, feet, height );
		if ( root )
		{
			r->drawRoot = root;
			r->drawFeet = feet;
			r->drawHeight = height;
		}
		r->blend = root ? fminf( r->blend + step, 1.0f ) : fmaxf( r->blend - step, 0.0f );
		if ( r->blend <= 0 || !r->drawRoot )
			continue;

		const mover_t *m = &s_movers[r->drawRoot];
		cl_entity_t *pl = gEngfuncs.GetEntityByIndex( p );
		if ( m->drawnFrame != s_drawFrame || !pl || pl == local || !pl->player || !pl->model
			|| ( local && pl->curstate.messagenum != local->curstate.messagenum ) )
			continue;

		// his feet stay on the deck; he stays upright
		Vector origin = pl->origin;
		Vector there = m->drawPose.origin + MP_ToWorld( r->drawFeet, m->drawPose.angles ) + Vector( 0.0f, 0.0f, r->drawHeight );
		pl->origin = origin + ( there - origin ) * r->blend;
	}

	s_drawFrame++;
}

// the moving mover the local player stands on (the root of the chain, for a movewith child), drawn this frame; 0: none
static int MP_ViewRoot( void )
{
	if ( s_lastGroundEnt <= 0 || s_lastGroundEnt >= MP_MAX_ENTS )
		return 0;

	int root = MP_ChainRoot( s_lastGroundEnt );
	if ( root <= 0 || root >= MP_MAX_ENTS )
		return 0;

	const mover_t *m = &s_movers[root];
	return ( m->modelindex && m->drawnFrame == s_drawFrame - 1 && MP_IsMoving( m ) ) ? root : 0;
}

// How far the prediction now puts the player from where it had him at the last view, at the end of the same command
// (then the newest one): 0 as long as it was right. In the frame of the mover he stood on then, turned to the world's
// axes as it is drawn now. frameTime: s between the two frames (the commands made since then)
static int MP_PredictionError( float frameTime, Vector &error )
{
	int i = s_numSteps - 1;
	if ( i < 0 )
		return 0;

	// one command a frame; the pieces of one that the engine cut belong together
	float time = s_steps[i].msec * 0.001f;
	while ( i > 0 && s_steps[i].msec >= MP_SPLIT_MSEC && time + s_steps[i - 1].msec * 0.0005f < frameTime )
	{
		i--;
		time += s_steps[i].msec * 0.001f;
	}

	if ( !s_steps[i].valid )
		return 0;

	error = s_steps[i].place - s_viewPlace;
	if ( s_viewRoot > 0 )
		error = MP_ToWorld( error, s_movers[s_viewRoot].shown.angles );
	return 1;
}

/*
=================
MoverPrediction_ViewOrigin

V_CalcRefdef, before the view is worked out from it: the local player's origin for the view (pparams->simorg) while he
stands on a moving mover (see s_viewActive above). floorRise: how far the mover has lifted him since the last view, so
the smoothing of stair steps (V_CalcNormalRefdef) takes that for its floor and not for a step.
=================
*/
void MoverPrediction_ViewOrigin( float *origin, float *floorRise )
{
	*floorRise = 0;

	double real = gEngfuncs.GetAbsoluteTime();
	float dt = ( s_viewReal > 0 ) ? (float)( real - s_viewReal ) : 0.0f;
	s_viewReal = real;

	int newPass = ( s_pass != s_viewPass );
	s_viewPass = s_pass;

	bool on = newPass && dt >= 0 && dt < MP_VIEW_GAP;
#ifdef SBO_TEST_COMMANDS
	if ( s_off )
		on = false;
#endif
	int root = on ? MP_ViewRoot() : 0;
	if ( !on || ( !s_viewActive && !root ) )
	{
		s_viewActive = 0;
		s_viewRoot = 0;
		return;
	}

	Vector engine( origin[0], origin[1], origin[2] );
	Vector target = s_lastPlayerOrigin;
	const mover_t *m = root ? &s_movers[root] : NULL;
	if ( m )
		MP_TransformPoint( s_lastPlayerOrigin, &m->shown, &m->drawPose, target );

	float smoothTime = s_pSmoothTime ? s_pSmoothTime->value : 0.1f;
	if ( !s_viewActive )
	{
		// from where the engine has the view
		s_viewActive = 1;
		s_viewError = engine - target;
		s_viewErrorTime = smoothTime;
	}
	else
	{
		Vector error;
		if ( MP_PredictionError( dt, error ) )
		{
			s_viewError = s_viewError - error;
			if ( error.Length() > 0.03f )	// 1/32 unit: how exact the engine sends his origin
				s_viewErrorTime = smoothTime;
		}

		// he got on or off: a mover is drawn off its predicted pose by the drawing clock, and the view with it
		if ( root != s_viewRoot )
		{
			const mover_t *last = s_viewRoot > 0 ? &s_movers[s_viewRoot] : NULL;
			Vector before = s_lastPlayerOrigin;
			if ( last && last->drawnFrame == s_drawFrame - 1 )
				MP_TransformPoint( s_lastPlayerOrigin, &last->shown, &last->drawPose, before );
			s_viewError = s_viewError + before - target;
			s_viewErrorTime = smoothTime;
		}
	}

	s_viewErrorTime -= dt;
	if ( s_viewErrorTime <= 0 || smoothTime <= 0 || s_viewError.Length() > MP_VIEW_MAX_ERROR )
	{
		s_viewErrorTime = 0;
		s_viewError = s_vecZero;
	}
	else
	{
		s_viewError = s_viewError * ( s_viewErrorTime / smoothTime );
	}

	Vector view = target + s_viewError;
	if ( m && root == s_viewRoot )
	{
		Vector last;
		MP_TransformPoint( view, &m->drawPose, &s_viewPose, last );
		*floorRise = view.z - last.z;
	}

#ifdef SBO_TEST_COMMANDS
	if ( s_traceLevel >= 1 )
		gEngfuncs.Con_Printf( "MPV %.4f root %d engine %.2f %.2f %.2f player %.2f %.2f %.2f view %.2f %.2f %.2f error %.2f %.2f %.2f rise %.2f\n",
			real, root, engine.x, engine.y, engine.z, s_lastPlayerOrigin.x, s_lastPlayerOrigin.y, s_lastPlayerOrigin.z,
			view.x, view.y, view.z, s_viewError.x, s_viewError.y, s_viewError.z, *floorRise );
#endif

	// off the mover: the engine's own view again, once it has caught up with him
	if ( !m && ( view - engine ).Length() < MP_VIEW_HAND_OVER )
	{
		s_viewActive = 0;
		s_viewRoot = 0;
		return;
	}

	s_viewRoot = root;
	s_viewPlace = s_lastPlayerOrigin;
	if ( m )
	{
		s_viewPose = m->drawPose;
		s_viewPlace = MP_ToLocal( s_lastPlayerOrigin - m->shown.origin, m->shown.angles );
	}
	for ( int i = 0; i < 3; i++ )
		origin[i] = view[i];

	// and his own body, in third person: the engine has put it at its own origin for the view
	cl_entity_t *local = gEngfuncs.GetLocalPlayer();
	if ( local )
		local->origin = view;
}

void MoverPrediction_Reset( void )
{
#ifdef SBO_TEST_COMMANDS
	static int s_registered = 0;
	if ( !s_registered )
	{
		s_registered = 1;
		gEngfuncs.pfnAddCommand( "test_cl_mp_trace", MP_TraceCommand );
		gEngfuncs.pfnAddCommand( "test_cl_mp_off", MP_OffCommand );
	}
#endif
	memset( s_movers, 0, sizeof( s_movers ) );
	for ( int i = 0; i < MP_MAX_ENTS; i++ )
		s_children[i].pass = 0;
	memset( s_riders, 0, sizeof( s_riders ) );
	s_ridersMessage = -1;
	s_ridersReal = -1.0;
	s_pInterp = gEngfuncs.pfnGetCvarPointer( "ex_interp" );
	s_pass = 0;
	s_lastTau = -1.0;
	s_lastCallReal = -1.0;
	s_lastPassReal = -1.0;
	s_groundEnt = -1;
	s_lastGroundEnt = -1;
	s_clockValid = 0;
	s_clockReal = -1.0;
	s_clockShift = 0;
	s_viewActive = 0;
	s_viewPass = 0;
	s_viewReal = -1.0;
	s_viewRoot = 0;
	s_numSteps = 0;
	s_pSmoothTime = gEngfuncs.pfnGetCvarPointer( "cl_smoothtime" );
}
