/***
*
*	Copyright (c) 1996-2002, Valve LLC. All rights reserved.
*	
*	This product contains software technology licensed from Id 
*	Software, Inc. ("Id Technology").  Id Technology (c) 1996 Id Software, Inc. 
*	All Rights Reserved.
*
*   Use, distribution, and modification of this source code and/or resulting
*   object code is restricted to non-commercial enhancements to products from
*   Valve LLC.  All other use, distribution, or modification is prohibited
*   without written permission from Valve LLC.
*
****/
#ifndef TRAINS_H
#define TRAINS_H

// Tracktrain spawn flags
#define SF_TRACKTRAIN_NOPITCH		0x0001
#define SF_TRACKTRAIN_NOCONTROL		0x0002
#define SF_TRACKTRAIN_FORWARDONLY	0x0004
#define SF_TRACKTRAIN_PASSABLE		0x0008

// Spawnflag for CPathTrack
#define SF_PATH_DISABLED		0x00000001
#define SF_PATH_FIREONCE		0x00000002
#define SF_PATH_ALTREVERSE		0x00000004
#define SF_PATH_DISABLE_TRAIN	0x00000008
#define SF_PATH_ALTERNATE		0x00008000

// Spawnflags of CPathCorner
#define SF_CORNER_WAITFORTRIG	0x001
#define SF_CORNER_TELEPORT		0x002
#define SF_CORNER_FIREONCE		0x004

//#define PATH_SPARKLE_DEBUG		1	// This makes a particle effect around path_track entities for debugging
class CPathTrack : public CPointEntity
{
public:
	void		Spawn( void );
	void		Activate( void );
	void		KeyValue( KeyValueData* pkvd);
	
	void		SetPrevious( CPathTrack *pprevious );
	void		Link( void );
	void		Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value );

	CPathTrack	*ValidPath( CPathTrack *ppath, int testFlag );		// Returns ppath if enabled, NULL otherwise
	void		Project( CPathTrack *pstart, CPathTrack *pend, Vector *origin, float dist );

	static CPathTrack *Instance( edict_t *pent );

	CPathTrack	*LookAhead( Vector *origin, float dist, int move );
	CPathTrack	*PathEnd( int backward );	// the last enabled track this way, or this one on a loop
	CPathTrack	*Nearest( Vector origin );

	CPathTrack	*GetNext( void );
	CPathTrack	*GetPrevious( void );

	virtual int		Save( CSave &save );
	virtual int		Restore( CRestore &restore );
	
	static	TYPEDESCRIPTION m_SaveData[];
#if PATH_SPARKLE_DEBUG
	void EXPORT Sparkle(void);
#endif

	// The tracks it is linked to; NULL once one is removed (killtarget): the path ends there
	CPathTrack	*NextTrack( void ) { return (CPathTrack *)(CBaseEntity *)m_hNext; }
	CPathTrack	*PreviousTrack( void ) { return (CPathTrack *)(CBaseEntity *)m_hPrevious; }
	CPathTrack	*AltTrack( void ) { return (CPathTrack *)(CBaseEntity *)m_hAltPath; }

	float		m_length;
	string_t	m_altName;
	EHANDLE		m_hNext;
	EHANDLE		m_hPrevious;
	EHANDLE		m_hAltPath;
};


class CFuncTrackTrain : public CBaseEntity
{
public:
	void Spawn( void );
	void Precache( void );

	void Blocked( CBaseEntity *pOther );
	void Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value );
	void KeyValue( KeyValueData* pkvd );

	void EXPORT Next( void );
	void EXPORT Find( void );
	void EXPORT NearestPath( void );
	void EXPORT DeadEnd( void );

	void		NextThink( float thinkTime, BOOL alwaysThink );

	// SBO 2.0 mover prediction: its course from here to the next path_track and on from there (FALSE: not known)
	BOOL		MoverCourse( Vector &vecVelocity, Vector &vecTurn, Vector &vecChange, Vector &vecAfter );
	float		MoverLength( void ) { return m_length > 0 ? m_length : 100; }	// how far ahead on its track it points

	// The track it is on: NULL without one, or once it is removed (killtarget)
	CPathTrack	*Path( void ) { return (CPathTrack *)(CBaseEntity *)m_hPath; }
	void SetTrack( EHANDLE hTrack );
	void SetControls( entvars_t *pevControls );
	BOOL OnControls( entvars_t *pev );

	void StopSound ( void );
	void UpdateSound ( void );
	
	static CFuncTrackTrain *Instance( edict_t *pent );

	// SBO 2.1: On while it moves (any speed, forward or back), Off while it stands
	virtual STATE GetState( CBaseEntity *pActivator ) { return pev->speed != 0 ? STATE_ON : STATE_OFF; }

	virtual int		Save( CSave &save );
	virtual int		Restore( CRestore &restore );
	
	static	TYPEDESCRIPTION m_SaveData[];
	virtual int	ObjectCaps( void ) { return (CBaseEntity :: ObjectCaps() & ~FCAP_ACROSS_TRANSITION) | FCAP_DIRECTIONAL_USE; }

	virtual void	OverrideReset( void );

	EHANDLE		m_hPath;
	float		m_length;
	float		m_height;
	float		m_speed;
	float		m_dir;
	float		m_startSpeed;
	Vector		m_controlMins;
	Vector		m_controlMaxs;
	int			m_soundPlaying;
	int			m_sounds;
	float		m_flVolume;
	float		m_flBank;
	float		m_oldSpeed;

	// SBO 2.0, from Featureful (CFuncTrackTrain; no map sets these keys): "custommovesnd" a move sound file instead of
	// Sounds 1-6 (played and re-pitched on the server, not through the train event), "customstopsnd" the brake sound
	// (plats/ttrain_brake1.wav by default), "soundradius" (soundradius.h)
	string_t	m_iszCustomMoveSnd;
	string_t	m_iszCustomStopSnd;
	short		m_iSoundRadius;

private:
	unsigned short m_usAdjustPitch;
};

// HL25: func_vehicle (Counter-Strike drivable vehicle), see vehicle.cpp
class CBasePlayer;

class CFuncVehicle : public CBaseEntity
{
public:
	void Spawn( void );
	void Precache( void );

	void Blocked( CBaseEntity *pOther );
	void Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value );
	void KeyValue( KeyValueData* pkvd );

	void EXPORT Next( void );
	void EXPORT Find( void );
	void EXPORT NearestPath( void );
	void EXPORT DeadEnd( void );

	void		NextThink( float thinkTime, BOOL alwaysThink );
	int			Classify( void );
	void		CollisionDetection( void );
	void		TerrainFollowing( void );
	void		CheckTurning( void );

	// The track it is on: NULL without one, or once it is removed (killtarget)
	CPathTrack	*Path( void ) { return (CPathTrack *)(CBaseEntity *)m_hPath; }
	void SetTrack( CPathTrack *track ) { m_hPath = track->Nearest(pev->origin); }
	void SetControls( entvars_t *pevControls );
	BOOL OnControls( entvars_t *pev );

	void StopSound ( void );
	void UpdateSound ( void );

	static CFuncVehicle *Instance( edict_t *pent );

	// HL25 stores the driver as a raw CBasePlayer *m_pDriver; an EHANDLE plus validation avoids a stale
	// pointer after the driver disconnects, dies or steps off the controls.
	void SetDriver( CBasePlayer *pDriver );
	void ReleaseDriver( CBasePlayer *pDriver );	// only if pDriver is the current driver
	CBasePlayer *GetDriver( void );

	virtual int		Save( CSave &save );
	virtual int		Restore( CRestore &restore );

	static	TYPEDESCRIPTION m_SaveData[];
	virtual int	ObjectCaps( void ) { return (CBaseEntity :: ObjectCaps() & ~FCAP_ACROSS_TRANSITION) | FCAP_DIRECTIONAL_USE; }

	virtual void	OverrideReset( void );

	EHANDLE		m_hPath;
	float		m_length;
	float		m_width;
	float		m_height;
	float		m_speed;
	float		m_dir;
	float		m_startSpeed;
	Vector		m_controlMins;
	Vector		m_controlMaxs;
	int			m_soundPlaying;
	int			m_sounds;
	int			m_acceleration;
	float		m_flVolume;
	float		m_flBank;
	float		m_oldSpeed;
	int			m_iTurnAngle;
	float		m_flSteeringWheelDecay;
	float		m_flAcceleratorDecay;
	float		m_flTurnStartTime;
	float		m_flLaunchTime;				// Time at which the vehicle has become airborne
	float		m_flLastNormalZ;
	float		m_flCanTurnNow;
	float		m_flUpdateSound;
	Vector		m_vFrontLeft;
	Vector		m_vFront;
	Vector		m_vFrontRight;
	Vector		m_vBackLeft;
	Vector		m_vBack;
	Vector		m_vBackRight;
	Vector		m_vSurfaceNormal;
	Vector		m_vVehicleDirection;
	EHANDLE		m_hDriver;
	int			m_iCollisionCount;		// SBO 2.0 (ReGameDLL REGAMEDLL_FIXES): bounces in a row; the third stops the vehicle

	// SBO 2.0, from Featureful (dlls/vehicle.cpp, Half-Life 1 SDK license): no map has a func_vehicle
	float		m_reverseSpeed;			// "reverse_speed": top speed backwards; 0: 0.35 x speed (Half-Life)
	int			m_deceleration;			// "deceleration": speed lost per 0.1 s without throttle; 0: 20
	BOOL		m_stopSoundWhenAtHalt;	// "stop_sound_at_halt": engine sound off when stopped with no driver
	string_t	m_touchProxyName;		// "touch_proxy_name": a func_vehicle_proxy of this name touches triggers
	EHANDLE		m_hVehicleProxy;
	void		UpdateOnRemove( void );

private:
	unsigned short m_usAdjustPitch;
};

#endif
