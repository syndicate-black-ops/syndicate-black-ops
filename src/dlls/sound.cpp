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
//=========================================================
// sound.cpp 
//=========================================================

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "movewith.h"	// SBO 2.0: an ambient_generic child plays on its parent
#include "weapons.h"
#include "player.h"
#include "talkmonster.h"
#include "gamerules.h"
#include "client_sendqueue.h"
#include "map_music_shared.h"	// game_shared
#include "cheat_commands.h"	// SBO 2.1: Cheat_SoundPrecached (ambient_generic "message" changed at run time)
#include "entity_leafs.h"	// SBO 2.3: EntityLeafs_MapLoaded


static char *memfgets( byte *pMemFile, int fileSize, int &filePos, char *pBuffer, int bufferSize );


// ==================== GENERIC AMBIENT SOUND ======================================

// runtime pitch shift and volume fadein/out structure

// NOTE: IF YOU CHANGE THIS STRUCT YOU MUST CHANGE THE SAVE/RESTORE VERSION NUMBER
// SEE BELOW (in the typedescription for the class)
typedef struct dynpitchvol
{
	// NOTE: do not change the order of these parameters 
	// NOTE: unless you also change order of rgdpvpreset array elements!
	int preset;

	int pitchrun;		// pitch shift % when sound is running 0 - 255
	int pitchstart;		// pitch shift % when sound stops or starts 0 - 255
	int spinup;			// spinup time 0 - 100
	int spindown;		// spindown time 0 - 100

	int volrun;			// volume change % when sound is running 0 - 10
	int volstart;		// volume change % when sound stops or starts 0 - 10
	int fadein;			// volume fade in time 0 - 100
	int fadeout;		// volume fade out time 0 - 100

						// Low Frequency Oscillator
	int	lfotype;		// 0) off 1) square 2) triangle 3) random
	int lforate;		// 0 - 1000, how fast lfo osciallates
	
	int lfomodpitch;	// 0-100 mod of current pitch. 0 is off.
	int lfomodvol;		// 0-100 mod of current volume. 0 is off.

	int cspinup;		// each trigger hit increments counter and spinup pitch


	int	cspincount;

	int pitch;			
	int spinupsav;
	int spindownsav;
	int pitchfrac;

	int vol;
	int fadeinsav;
	int fadeoutsav;
	int volfrac;

	int	lfofrac;
	int	lfomult;


} dynpitchvol_t;

#define CDPVPRESETMAX 27

// presets for runtime pitch and vol modulation of ambient sounds

dynpitchvol_t rgdpvpreset[CDPVPRESETMAX] = 
{
// pitch	pstart	spinup	spindwn	volrun	volstrt	fadein	fadeout	lfotype	lforate	modptch modvol	cspnup		
{1,	255,	 75,	95,		95,		10,		1,		50,		95, 	0,		0,		0,		0,		0,		0,0,0,0,0,0,0,0,0,0}, 
{2,	255,	 85,	70,		88,		10,		1,		20,		88,		0,		0,		0,		0,		0,		0,0,0,0,0,0,0,0,0,0}, 
{3,	255,	100,	50,		75,		10,		1,		10,		75,		0,		0,		0,		0,		0,		0,0,0,0,0,0,0,0,0,0},
{4,	100,	100,	0,		0,		10,		1,		90,		90,		0,		0,		0,		0,		0,		0,0,0,0,0,0,0,0,0,0},
{5,	100,	100,	0,		0,		10,		1,		80,		80,		0,		0,		0,		0,		0,		0,0,0,0,0,0,0,0,0,0},
{6,	100,	100,	0,		0,		10,		1,		50,		70,		0,		0,		0,		0,		0,		0,0,0,0,0,0,0,0,0,0},
{7,	100,	100,	0,		0,		 5,		1,		40,		50,		1,		50,		0,		10,		0,		0,0,0,0,0,0,0,0,0,0},
{8,	100,	100,	0,		0,		 5,		1,		40,		50,		1,		150,	0,		10,		0,		0,0,0,0,0,0,0,0,0,0},
{9,	100,	100,	0,		0,		 5,		1,		40,		50,		1,		750,	0,		10,		0,		0,0,0,0,0,0,0,0,0,0},
{10,128,	100,	50,		75,		10,		1,		30,		40,		2,		 8,		20,		0,		0,		0,0,0,0,0,0,0,0,0,0},
{11,128,	100,	50,		75,		10,		1,		30,		40,		2,		25,		20,		0,		0,		0,0,0,0,0,0,0,0,0,0},
{12,128,	100,	50,		75,		10,		1,		30,		40,		2,		70,		20,		0,		0,		0,0,0,0,0,0,0,0,0,0},
{13,50,		 50,	0,		0,		10,		1,		20,		50,		0,		0,		0,		0,		0,		0,0,0,0,0,0,0,0,0,0},
{14,70,		 70,	0,		0,		10,		1,		20,		50,		0,		0,		0,		0,		0,		0,0,0,0,0,0,0,0,0,0},
{15,90,		 90,	0,		0,		10,		1,		20,		50,		0,		0,		0,		0,		0,		0,0,0,0,0,0,0,0,0,0},
{16,120,	120,	0,		0,		10,		1,		20,		50,		0,		0,		0,		0,		0,		0,0,0,0,0,0,0,0,0,0},
{17,180,	180,	0,		0,		10,		1,		20,		50,		0,		0,		0,		0,		0,		0,0,0,0,0,0,0,0,0,0},
{18,255,	255,	0,		0,		10,		1,		20,		50,		0,		0,		0,		0,		0,		0,0,0,0,0,0,0,0,0,0},
{19,200,	 75,	90,		90,		10,		1,		50,		90,		2,		100,	20,		0,		0,		0,0,0,0,0,0,0,0,0,0},
{20,255,	 75,	97,		90,		10,		1,		50,		90,		1,		40,		50,		0,		0,		0,0,0,0,0,0,0,0,0,0},
{21,100,	100,	0,		0,		10,		1,		30,		50,		3,		15,		20,		0,		0,		0,0,0,0,0,0,0,0,0,0},
{22,160,	160,	0,		0,		10,		1,		50,		50,		3,		500,	25,		0,		0,		0,0,0,0,0,0,0,0,0,0},
{23,255,	 75,	88,		0,		10,		1,		40,		0,		0,		0,		0,		0,		5,		0,0,0,0,0,0,0,0,0,0}, 
{24,200,	 20,	95,	    70,		10,		1,		70,		70,		3,		20,		50,		0,		0,		0,0,0,0,0,0,0,0,0,0}, 
{25,180,	100,	50,		60,		10,		1,		40,		60,		2,		90,		100,	100,	0,		0,0,0,0,0,0,0,0,0,0}, 
{26,60,		 60,	0,		0,		10,		1,		40,		70,		3,		80,		20,		50,		0,		0,0,0,0,0,0,0,0,0,0}, 
{27,128,	 90,	10,		10,		10,		1,		20,		40,		1,		5,		10,		20,		0,		0,0,0,0,0,0,0,0,0,0}
};

// ---- SevenKewp (dlls/env/CAmbientGeneric.cpp, dlls/util/util.cpp, dlls/util/wav.cpp): ambient_music, MP3 files
// as the sound, and the play modes of ambient_generic (docs/MAP_MUSIC.md). An ambient_generic without "playmode"
// and with a .wav or a sentence runs the SDK's code unchanged.

// ambient_music spawnflags (ambient_generic's own are in util.h)
#define SF_MUSIC_START_SILENT	1
#define SF_MUSIC_LOOP			2

// "playmode" of ambient_generic
enum playmodes
{
	PLAYMODE_DEFAULT,		// the spawnflags and the file's cue points decide (the SDK's behavior)
	PLAYMODE_ONCE,			// play once, also a file with cue points
	PLAYMODE_LOOP,			// loop, also a file without cue points

	PLAYMODE_UNUSED,
	PLAYMODE_UNUSED2,

	PLAYMODE_ONCE_LINEAR,	// as PLAYMODE_ONCE, the volume falls linearly from "linearmin" to "linearmax"
	PLAYMODE_LOOP_LINEAR	// as PLAYMODE_LOOP, the volume falls linearly from "linearmin" to "linearmax"
};

#define SVC_SPAWNSTATICSOUND	29			// the engine's ambient sound message (protocol.h)
#define SND_SENTENCE			(1<<4)		// duplicated in protocol.h: the sound number is a sentence number

// What the play modes need to know of a .wav
typedef struct wavinfo
{
	int		durationMillis;
	BOOL	isLooped;		// the file loops by itself: it has cue points
} wavinfo_t;

static unsigned int WaveLong( const byte *p )	{ return p[0] | ( p[1] << 8 ) | ( p[2] << 16 ) | ( (unsigned int)p[3] << 24 ); }
static unsigned int WaveShort( const byte *p )	{ return p[0] | ( p[1] << 8 ); }

// SevenKewp parseWaveInfo / getWaveFileInfo, reduced to the duration and the cue points and reading through the
// engine's file system (the file may be in the fallback directory). path is relative to sound/.
static wavinfo_t GetWaveFileInfo( const char *path )
{
	wavinfo_t info;
	char filename[128];
	int length = 0;

	memset( &info, 0, sizeof( info ) );

	snprintf( filename, sizeof( filename ), "sound/%s", path );
	filename[ sizeof( filename ) - 1 ] = '\0';

	byte *pFile = LOAD_FILE_FOR_ME( filename, &length );

	if ( !pFile )
	{
		ALERT( at_console, "Missing WAVE file: %s\n", path );
		return info;
	}

	if ( length < 12 || strncmp( (const char *)pFile, "RIFF", 4 ) || strncmp( (const char *)pFile + 8, "WAVE", 4 ) )
	{
		ALERT( at_error, "Invalid WAVE header: %s\n", filename );
		FREE_FILE( pFile );
		return info;
	}

	unsigned int fsize = length;
	unsigned int pos = 12;
	unsigned int sampleRate = 0;
	unsigned int bytesPerSample = 0;

	while ( pos + 8 < fsize )
	{
		const byte *chunk = pFile + pos;
		unsigned int size = WaveLong( chunk + 4 );

		pos += 8;

		if ( size > fsize - pos )
			size = fsize - pos;		// a chunk cut off by the end of the file

		if ( !strncmp( (const char *)chunk, "fmt ", 4 ) )
		{
			if ( size == 16 || size == 18 || size == 40 )
			{
				bytesPerSample = WaveShort( pFile + pos + 2 ) * ( WaveShort( pFile + pos + 14 ) / 8 );
				sampleRate = WaveLong( pFile + pos + 4 );
			}

			if ( !bytesPerSample || !sampleRate )
			{
				ALERT( at_error, "Invalid WAVE fmt chunk: %s\n", filename );
				break;
			}
		}
		else if ( !strncmp( (const char *)chunk, "data", 4 ) )
		{
			if ( bytesPerSample && sampleRate && size )
				info.durationMillis = ( (float)( size / bytesPerSample ) / sampleRate ) * 1000.0f;
		}
		else if ( !strncmp( (const char *)chunk, "cue ", 4 ) )
		{
			// 1 cue point: the loop starts there; 2 or more: the loop is between the first two
			if ( size >= 4 )
				info.isLooped = WaveLong( pFile + pos ) > 0;
		}

		pos += ( ( size + 1 ) / 2 ) * 2;	// chunks are word-aligned
	}

	FREE_FILE( pFile );
	return info;
}

static BOOL HasExtension( const char *path, const char *ext )
{
	int len = strlen( path );
	int extLen = strlen( ext );

	return len > extLen && !stricmp( path + len - extLen, ext );
}

// SevenKewp ambientsound_msg ("copied from rehlds"): the engine's ambient sound message, for one client. The
// engine call (EMIT_AMBIENT_SOUND) only sends to everybody. soundnum is what PRECACHE_SOUND returned for samp.
static void AmbientSoundMsg( edict_t *entity, const Vector &vecOrigin, const char *samp, int soundnum, float vol, float attenuation, int fFlags, int pitch, edict_t *dest )
{
	if ( !samp || !dest || FBitSet( dest->v.flags, FL_FAKECLIENT ) )
		return;

	if ( samp[0] == '!' )
	{
		char name[32];

		if ( SENTENCEG_Lookup( samp, name ) < 0 )
			return;

		fFlags |= SND_SENTENCE;
		soundnum = atoi( name + 1 );
		if ( soundnum >= CVOXFILESENTENCEMAX )
		{
			ALERT( at_error, "invalid sentence number: %s", &name[1] );
			return;
		}
	}

	if ( vol > 1.0f )
		vol = 1.0f;
	if ( vol < 0.0f )
		vol = 0.0f;

	MESSAGE_BEGIN( MSG_ONE, SVC_SPAWNSTATICSOUND, vecOrigin, dest );
		WRITE_COORD( vecOrigin.x );
		WRITE_COORD( vecOrigin.y );
		WRITE_COORD( vecOrigin.z );

		WRITE_SHORT( soundnum );
		WRITE_BYTE( (int)( vol * 255.0 ) );
		WRITE_BYTE( (int)( attenuation * 64.0 ) );
		WRITE_SHORT( ENTINDEX( entity ) );
		WRITE_BYTE( pitch );
		WRITE_BYTE( fFlags );
	MESSAGE_END();
}

// ---- global MP3 music (SevenKewp dlls/util/util.cpp: UTIL_PlayGlobalMp3, UTIL_StopGlobalMp3, g_mp3Command;
// dlls/hooks/hlds_hooks.cpp: ClientPutInServer)
//
// SevenKewp sends the engine's console command "mp3 ..." to the clients (SVC_STUFFTEXT). HL25 clients drop such a
// server command when it holds one of their filtered words anywhere ("exec", "rate", ...: ValidStuffText), so SBO
// sends the state in the message "MapMusic" and the client library runs the command locally
// (game_shared/map_music_shared.h, cl_dll/map_music.cpp): to everybody when an entity starts or stops, and to a
// client at its HUD init (the send queue, s_MusicSender below).

extern int gmsgMapMusic;	// player.cpp

#define GLOBAL_MP3_PATH_MAX		MAPMUSIC_PATH_MAX	// the longest path + 1, "sound/" included

// the current track (MAPMUSIC_STOP: none): sent to a client that joins (GlobalMp3_InitClient)
static int g_iMp3State = MAPMUSIC_STOP;
static int g_iMp3Serial;		// a new number for every start (the client ignores a repeat of the same start)
static char g_szMp3Path[ MAPMUSIC_PATH_MAX ];

// Last entity that started global MP3 playback.
// This is used to prevent other entities stopping each other from playing.
// If another entity starts playing music, all others are stopped automatically because the client
// can only play one track at a time
static EHANDLE g_hLastMp3PlayerEnt;

// SBO: SevenKewp puts the mapper's "message" into the command as it is. The path becomes part of a console
// command on every client (which checks it again), so only a plain path is taken: game_shared/map_music_shared.h.
static BOOL GlobalMp3_IsSafePath( const char *path )
{
	return MapMusic_IsSafePath( path ) ? TRUE : FALSE;
}

extern int CountPlayers( void );	// multiplay_gamerules.cpp

static void GlobalMp3_Send( edict_t *target )
{
	if ( !gmsgMapMusic )
		return;

	// Music that starts with the map, before a client is in the game: a client gets the current state at its HUD init
	// (s_MusicSender), and stock HLDS prints "Unknown User Msg" for a broadcast before the first client has joined
	if ( !target && CountPlayers() == 0 )
		return;

	MESSAGE_BEGIN( target ? MSG_ONE : MSG_ALL, gmsgMapMusic, NULL, target );
		WRITE_BYTE( g_iMp3State );
		WRITE_BYTE( g_iMp3Serial );
		WRITE_STRING( g_iMp3State == MAPMUSIC_STOP ? "" : g_szMp3Path );
	MESSAGE_END();
}

// path: "sound/...mp3" (checked by the caller: GlobalMp3_IsSafePath), for everybody, and joiners later
static void UTIL_PlayGlobalMp3( const char *path, BOOL loop )
{
	g_iMp3State = loop ? MAPMUSIC_LOOP : MAPMUSIC_PLAY;
	g_iMp3Serial = ( g_iMp3Serial + 1 ) & 255;
	strncpy( g_szMp3Path, path, sizeof( g_szMp3Path ) - 1 );
	g_szMp3Path[ sizeof( g_szMp3Path ) - 1 ] = '\0';

	ALERT( at_console, "MP3 Command: 'mp3 %s %s'\n", ( loop ? "loop" : "play" ), path );
	GlobalMp3_Send( NULL );
}

static void UTIL_StopGlobalMp3( void )
{
	g_iMp3State = MAPMUSIC_STOP;
	g_szMp3Path[0] = '\0';

	ALERT( at_console, "MP3 Command: 'mp3 stop'\n" );
	GlobalMp3_Send( NULL );
}

// A new map: no music yet (CWorld::Precache)
void GlobalMp3_Reset( void )
{
	g_iMp3State = MAPMUSIC_STOP;
	g_szMp3Path[0] = '\0';
	g_hLastMp3PlayerEnt = NULL;
}

// SevenKewp ClientPutInServer: a client that joins gets the map's music from its start, or a stop (no music from
// the previous map or server). SBO: from the send queue at the client's HUD init (s_MusicSender below).
static void GlobalMp3_InitClient( edict_t *pClient )
{
	GlobalMp3_Send( pClient );
}

class CAmbientGeneric : public CBaseEntity
{
public:
	void KeyValue( KeyValueData* pkvd);
	void Spawn( void );
	void Precache( void );
	void EXPORT ToggleUse ( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value );
	void EXPORT RampThink( void );
	void InitModulationParms(void);
	void UpdateLinearVolume( int iExtraFlags = 0 );	// SBO 2.1: iExtraFlags, SND_CHANGE_PITCH for a run-time pitch
	void InitSoundForNewJoiner( edict_t *target );
	void UpdateOnRemove( void );
	virtual void NextSound( void ) {}	// SBO 2.0: ambient_random picks its next sound (pev->message) when turned on

	// SBO 2.1: keys changed at run time (trigger_changevalue / trigger_copyvalue): volume ("health") and pitch reach
	// a playing sound, a new sound name replaces the playing one
	CKeyValue GetKeyValue( const char *keyName );
	void RuntimeKeyValueChanged( const char *keyName );
	void SoundChanged( void );
	void SendLiveChange( int iFlags );
	void PlayAgain( void );
	string_t m_iszSound;	// the sound in use (pev->message when it was taken): the one a stop must name
	void EmitAmbient( const char *samp, float vol, float attenuation, int flags, int pitch );
	void Activate( void );
	void MoveWithCatchUp( void );

	virtual int		Save( CSave &save );
	virtual int		Restore( CRestore &restore );
	static	TYPEDESCRIPTION m_SaveData[];
	virtual int	ObjectCaps( void ) { return (CBaseEntity :: ObjectCaps() & ~FCAP_ACROSS_TRANSITION); }

	float m_flAttenuation;		// attenuation value
	dynpitchvol_t m_dpv;	

	BOOL	m_fActive;	// only TRUE when the entity is playing a looping sound
	BOOL	m_fLooping;	// TRUE when the sound played will loop

	// SevenKewp (not saved: SBO has no saved games)
	BOOL	m_forceLoop;	// TRUE if mapper wants the sound to loop even if the file has no cue points
	BOOL	m_forceOnce;	// TRUE if mapper wants the sound to play once even if the file has cue points

	BOOL	m_isLinear;
	int		m_linearStart;
	int		m_linearEnd;
	byte	m_lastLinearVolume[32];	// last volume sent to player

	// use the client's MP3 player for music, if an mp3 file is the sound
	BOOL	m_isGlobalMp3;
	string_t m_iszMp3Path;	// "sound/<message>"

	int		m_playmode;

	BOOL	m_isWav;		// TRUE for a .wav of an ambient_music or of a play mode: m_wavInfo is read
	wavinfo_t m_wavInfo;
	float	m_lastPlayTime;
	int		m_iSoundIndex;	// PRECACHE_SOUND's number of the sound, for messages to one client

	// SBO 2.0 movewith (EmitAmbient): the map-start sound waits for the link
	BOOL	m_bMoveWithStart;
};

LINK_ENTITY_TO_CLASS( ambient_generic, CAmbientGeneric );
LINK_ENTITY_TO_CLASS( ambient_music, CAmbientGeneric );
TYPEDESCRIPTION	CAmbientGeneric::m_SaveData[] = 
{
	DEFINE_FIELD( CAmbientGeneric, m_flAttenuation, FIELD_FLOAT ),
	DEFINE_FIELD( CAmbientGeneric, m_fActive, FIELD_BOOLEAN ),
	DEFINE_FIELD( CAmbientGeneric, m_fLooping, FIELD_BOOLEAN ),

	// HACKHACK - This is not really in the spirit of the save/restore design, but save this
	// out as a binary data block.  If the dynpitchvol_t is changed, old saved games will NOT
	// load these correctly, so bump the save/restore version if you change the size of the struct
	// The right way to do this is to split the input parms (read in keyvalue) into members and re-init this
	// struct in Precache(), but it's unlikely that the struct will change, so it's not worth the time right now.
	DEFINE_ARRAY( CAmbientGeneric, m_dpv, FIELD_CHARACTER, sizeof(dynpitchvol_t) ),
	DEFINE_FIELD( CAmbientGeneric, m_iszSound, FIELD_STRING ),	// SBO 2.1
};

IMPLEMENT_SAVERESTORE( CAmbientGeneric, CBaseEntity );

//
// ambient_generic - general-purpose user-defined static sound
//
void CAmbientGeneric :: Spawn( void )
{
/*
		-1 : "Default"
		0  : "Everywhere"
		200 : "Small Radius"
		125 : "Medium Radius"
		80  : "Large Radius"
*/

	BOOL fMusic = FClassnameIs( pev, "ambient_music" );

	if ( fMusic )
	{
		// SevenKewp: ambient_music is heard everywhere and has its own two flags
		m_flAttenuation = ATTN_NONE;
		m_forceLoop = FBitSet( pev->spawnflags, SF_MUSIC_LOOP ) ? TRUE : FALSE;
	}
	else
	{
	if ( FBitSet ( pev->spawnflags, AMBIENT_SOUND_EVERYWHERE) )
	{
		m_flAttenuation = ATTN_NONE;

		// disable falloff
		if ( m_playmode == PLAYMODE_LOOP_LINEAR )
			m_playmode = PLAYMODE_LOOP;
		if ( m_playmode == PLAYMODE_ONCE_LINEAR )
			m_playmode = PLAYMODE_ONCE;
	}
	else if ( FBitSet ( pev->spawnflags, AMBIENT_SOUND_SMALLRADIUS) )
	{
		m_flAttenuation = ATTN_IDLE;
	}
	else if ( FBitSet ( pev->spawnflags, AMBIENT_SOUND_MEDIUMRADIUS) )
	{
		m_flAttenuation = ATTN_STATIC;
	}
	else if ( FBitSet ( pev->spawnflags, AMBIENT_SOUND_LARGERADIUS) )
	{
		m_flAttenuation = ATTN_NORM;
	}
	else 
	{// if the designer didn't set a sound attenuation, default to one.
		m_flAttenuation = ATTN_STATIC;
	}

		m_forceLoop = m_playmode == PLAYMODE_LOOP || m_playmode == PLAYMODE_LOOP_LINEAR;
		m_forceOnce = m_playmode == PLAYMODE_ONCE || m_playmode == PLAYMODE_ONCE_LINEAR;
		m_isLinear = m_playmode == PLAYMODE_LOOP_LINEAR || m_playmode == PLAYMODE_ONCE_LINEAR;
	}
	
	char* szSoundFile = (char*) STRING(pev->message);

	if ( FStringNull( pev->message ) || strlen( szSoundFile ) < 1 )
	{
		ALERT( at_error, "EMPTY AMBIENT AT: %f, %f, %f\n", pev->origin.x, pev->origin.y, pev->origin.z );
		pev->nextthink = gpGlobals->time + 0.1;
		SetThink( &CAmbientGeneric::SUB_Remove );
		return;
	}
    pev->solid		= SOLID_NOT;
    pev->movetype	= MOVETYPE_NONE;

	// Set up think function for dynamic modification 
	// of ambient sound's pitch or volume. Don't
	// start thinking yet.

	SetThink(&CAmbientGeneric::RampThink);
	pev->nextthink = 0;

	// allow on/off switching via 'use' function.

	SetUse ( &CAmbientGeneric::ToggleUse );
	
	m_fActive = FALSE;

	if ( FBitSet ( pev->spawnflags, AMBIENT_SOUND_NOT_LOOPING ) )
		m_fLooping = FALSE;
	else
		m_fLooping = TRUE;

	// SevenKewp: the play mode / ambient_music's loop flag overrules the flag
	if ( m_forceOnce )
		m_fLooping = FALSE;
	if ( m_forceLoop )
		m_fLooping = TRUE;

	m_isGlobalMp3 = HasExtension( szSoundFile, ".mp3" );

	if ( m_isGlobalMp3 )
	{
		// played by the clients' MP3 player: no position, pitch or play mode; it loops if told to
		char path[ GLOBAL_MP3_PATH_MAX + 32 ];

		snprintf( path, sizeof( path ), "sound/%s", szSoundFile );
		path[ sizeof( path ) - 1 ] = '\0';

		for ( char *pch = path; *pch; pch++ )
		{
			if ( *pch == '\\' )
				*pch = '/';
		}

		if ( !GlobalMp3_IsSafePath( path ) )
		{
			ALERT( at_error, "%s \"%s\": \"%s\" is not a usable MP3 path (letters, digits, / _ - . only, %d characters at most)\n",
				STRING( pev->classname ), STRING( pev->targetname ), szSoundFile, GLOBAL_MP3_PATH_MAX - 7 );
			pev->nextthink = gpGlobals->time + 0.1;
			SetThink( &CAmbientGeneric::SUB_Remove );
			return;
		}

		m_iszMp3Path = ALLOC_STRING( path );
		m_fLooping = m_forceLoop;
		m_isLinear = FALSE;
	}
	else if ( ( fMusic || m_playmode != PLAYMODE_DEFAULT ) && HasExtension( szSoundFile, ".wav" ) )
	{
		m_wavInfo = GetWaveFileInfo( szSoundFile );
		m_isWav = TRUE;

		if ( m_wavInfo.durationMillis <= 0 )
		{
			// SBO: no length (file missing or unreadable): the play mode would restart the sound every frame.
			// The SDK's behavior instead.
			ALERT( at_error, "%s \"%s\": no length read from \"%s\", Play Mode ignored\n",
				STRING( pev->classname ), STRING( pev->targetname ), szSoundFile );
			m_isWav = FALSE;
			m_forceLoop = m_forceOnce = m_isLinear = FALSE;
			m_playmode = PLAYMODE_DEFAULT;
			m_fLooping = fMusic ? FBitSet( pev->spawnflags, SF_MUSIC_LOOP ) != 0 : !FBitSet( pev->spawnflags, AMBIENT_SOUND_NOT_LOOPING );
		}

		if ( m_forceLoop && !m_wavInfo.isLooped )
		{
			// prefer using cue points because then the sound won't reset whenever the player
			// enters the audible range. Also network usage will be reduced from server not needing
			// to send loop/start messages every second.
			ALERT( at_console, "%s forced loop mode on unlooped WAVE: %s\n", STRING( pev->classname ), szSoundFile );
		}
		if ( m_forceOnce && m_wavInfo.isLooped )
		{
			// prefer removing cue points to prevent sound looping for a fraction of a second
			// due to client/server lag
			ALERT( at_console, "%s forced play-once mode on looped WAVE: %s\n", STRING( pev->classname ), szSoundFile );
		}
	}

	Precache( );
}


void CAmbientGeneric :: Precache( void )
{
	char* szSoundFile = (char*) STRING(pev->message);

	if ( !FStringNull( pev->message ) && strlen( szSoundFile ) > 1 )
	{
		if ( m_isGlobalMp3 )
			PRECACHE_GENERIC( (char *)STRING( m_iszMp3Path ) );	// a plain file in the download table
		else if (*szSoundFile != '!')
			m_iSoundIndex = PRECACHE_SOUND(szSoundFile);
	}
	m_iszSound = pev->message;	// SBO 2.1

	// init all dynamic modulation parms
	InitModulationParms();

	BOOL startSilent = FBitSet (pev->spawnflags, AMBIENT_SOUND_START_SILENT );

	if ( FClassnameIs( pev, "ambient_music" ) )
		startSilent = FBitSet( pev->spawnflags, SF_MUSIC_START_SILENT );

	if ( !startSilent )
	{
		// start the sound ASAP
		if (m_fLooping || m_isGlobalMp3)
			m_fActive = TRUE;
	}
	if ( m_fActive )
	{
		if ( m_isGlobalMp3 )
		{
			g_hLastMp3PlayerEnt = this;
			UTIL_PlayGlobalMp3( STRING( m_iszMp3Path ), m_fLooping );
		}
		else if ( !m_isWav || m_playmode == PLAYMODE_DEFAULT )
		{
			EmitAmbient( szSoundFile,
					(m_dpv.vol * 0.01), m_flAttenuation, SND_SPAWNING, m_dpv.pitch);
		}
		// else: SevenKewp starts a play mode's sound per client: InitSoundForNewJoiner a second after a client
		// joined, UpdateLinearVolume for the linear modes

		pev->nextthink = gpGlobals->time + 0.1;
	}
}

// RampThink - Think at 5hz if we are dynamically modifying 
// pitch or volume of the playing sound.  This function will
// ramp pitch and/or volume up or down, modify pitch/volume
// with lfo if active.

// SBO 2.0 movewith: an ambient_generic that moves with a parent plays on the parent's entity (CHAN_STATIC), which
// the clients receive, so the sound moves with it on every client (an ambient sound stays where it started). A map-
// start sound (SND_SPAWNING) of a child waits for the link: Activate starts it. A change or a stop goes to the entity
// the sound started on, also when that entity is no longer sent (hidden) or the ambient lost its parent.
void CAmbientGeneric :: EmitAmbient( const char *samp, float vol, float attenuation, int flags, int pitch )
{
	const int iChange = SND_STOP | SND_CHANGE_VOL | SND_CHANGE_PITCH;
	edict_t *pStarted = ( flags & iChange ) ? MoveWith_SoundStartedOn( edict(), samp ) : NULL;
	if ( pStarted )
	{
		EMIT_SOUND_DYN( pStarted, CHAN_STATIC, samp, vol, attenuation, flags & ~SND_SPAWNING, pitch );
		if ( flags & SND_STOP )
			MoveWith_SoundStopped( edict() );
		return;
	}

	edict_t *pSoundEnt = MoveWith_SoundEntity( edict() );

	if ( pSoundEnt )
	{
		EMIT_SOUND_DYN( pSoundEnt, CHAN_STATIC, samp, vol, attenuation, flags & ~SND_SPAWNING, pitch );
		if ( !( flags & iChange ) )
			MoveWith_SoundStarted( edict(), pSoundEnt, samp );
		else if ( flags & SND_STOP )
			MoveWith_SoundStopped( edict() );
		return;
	}

	if ( ( flags & SND_SPAWNING ) && MoveWith_HasParentKey( edict() ) )
	{
		m_bMoveWithStart = TRUE;	// Activate plays it, once linked
		return;
	}

	UTIL_EmitAmbientSound( edict(), pev->origin, samp, vol, attenuation, flags, pitch );
}

// map start, after the links (movewith.cpp, ServerActivate): the sound Precache held back
void CAmbientGeneric :: Activate( void )
{
	if ( !m_bMoveWithStart )
		return;

	m_bMoveWithStart = FALSE;
	if ( !m_fActive )
		return;
	if ( !MoveWith_IsChild( this ) )
	{
		// its parent wasn't found or the link was refused: the map-start sound it held back, at its own place, still
		// in the spawn phase, so players who join later hear it too (R11)
		UTIL_EmitAmbientSound( edict(), pev->origin, STRING( pev->message ), ( m_dpv.vol * 0.01 ), m_flAttenuation, SND_SPAWNING,
			m_dpv.pitch );
		return;
	}
	EmitAmbient( STRING( pev->message ), ( m_dpv.vol * 0.01 ), m_flAttenuation, 0, m_dpv.pitch );
}

// A playing loop of a child, sent again as a volume change: a client that has it changes nothing (the sound engine
// alters the channel in place), a client that hasn't (joined later, or out of range when it started) starts it.
// Only at events (movewith.cpp: a client's HUD init, its sound entity coming into a client's PVS), at most once a
// second; never periodically.
void CAmbientGeneric :: MoveWithCatchUp( void )
{
	const char *szSoundFile = FStringNull( m_iszSound ) ? "" : STRING( m_iszSound );	// the sound playing now
	edict_t *pSoundEnt = MoveWith_SoundStartedOn( edict(), szSoundFile );
	if ( !pSoundEnt )
		pSoundEnt = MoveWith_SoundEntity( edict() );

	if ( !pSoundEnt || !m_fActive || !m_fLooping || !szSoundFile[0] || szSoundFile[0] == '!' )
		return;
	EMIT_SOUND_DYN( pSoundEnt, CHAN_STATIC, szSoundFile, ( m_dpv.vol * 0.01 ), m_flAttenuation, SND_CHANGE_VOL, m_dpv.pitch );
}

// every CAmbientGeneric class: ambient_generic, ambient_music, ambient_random (Featureful)
void AmbientGeneric_MoveWithCatchUp( CBaseEntity *pAmbient )
{
	if ( pAmbient && ( FClassnameIs( pAmbient->pev, "ambient_generic" ) || FClassnameIs( pAmbient->pev, "ambient_music" )
		|| FClassnameIs( pAmbient->pev, "ambient_random" ) ) )
		( (CAmbientGeneric *)pAmbient )->MoveWithCatchUp();
}

void CAmbientGeneric :: RampThink( void )
{
	char* szSoundFile = (char*) STRING(pev->message);
	int pitch = m_dpv.pitch; 
	int vol = m_dpv.vol;
	int flags = 0;
	int fChanged = 0;		// FALSE if pitch and vol remain unchanged this round
	int	prev;

	// SevenKewp: play modes
	if ( m_isWav && ( ( m_wavInfo.isLooped && m_forceOnce ) || ( !m_wavInfo.isLooped && m_forceLoop ) ) )
	{
		// forcing a looped sound to play once, or an unlooped sound to loop
		float endTime = m_lastPlayTime + ( m_wavInfo.durationMillis / 1000.0f );
		float timeLeft = endTime - g_engfuncs.pfnTime();

		if ( m_forceLoop && m_fActive )
		{
			if ( !m_isLinear )
			{
				// restart the sound when it stops
				EmitAmbient( szSoundFile,
					( vol * 0.01 ), m_flAttenuation, SND_CHANGE_PITCH, pitch );
			}

			if ( timeLeft <= 0 )
			{
				m_lastPlayTime = g_engfuncs.pfnTime();

				if ( m_isLinear )
				{
					// force new volumes to be calculated and replay the sound
					memset( m_lastLinearVolume, 0, sizeof( m_lastLinearVolume ) );
				}
			}

			if ( m_flAttenuation == 0 )
			{
				pev->nextthink = gpGlobals->time + timeLeft;
			}
			else
			{
				// periodically send sound messages because the client will not start
				// the sound unless they are close enough to hear it.
				pev->nextthink = gpGlobals->time + min( 1.0f, timeLeft );
			}
		}

		if ( m_forceOnce && m_lastPlayTime )
		{
			if ( timeLeft <= 0 )
			{
				// stop the sound loop
				EmitAmbient( szSoundFile, 0, 0, SND_STOP, 0 );
				m_lastPlayTime = 0;
			}
			else
			{
				pev->nextthink = gpGlobals->time + timeLeft;
			}
		}

		// Time() from the previous map carries over to the current map on startup, so this can be negative
		// if the ambient sound starts on, which would then break sound looping/stopping
		pev->nextthink = max( pev->nextthink, gpGlobals->time );
	}

	UpdateLinearVolume();

	if (!m_dpv.spinup && !m_dpv.spindown && !m_dpv.fadein && !m_dpv.fadeout && !m_dpv.lfotype)
		return;						// no ramps or lfo, stop thinking

	// ==============
	// pitch envelope
	// ==============
	if (m_dpv.spinup || m_dpv.spindown)
	{
		prev = m_dpv.pitchfrac >> 8;

		if (m_dpv.spinup > 0)
			m_dpv.pitchfrac += m_dpv.spinup;
		else if (m_dpv.spindown > 0)
			m_dpv.pitchfrac -= m_dpv.spindown;

		pitch = m_dpv.pitchfrac >> 8;
		
		if (pitch > m_dpv.pitchrun)
		{
			pitch = m_dpv.pitchrun;
			m_dpv.spinup = 0;				// done with ramp up
		}

		if (pitch < m_dpv.pitchstart)
		{
			pitch = m_dpv.pitchstart;
			m_dpv.spindown = 0;				// done with ramp down

			// shut sound off
			EmitAmbient( szSoundFile, 
					0, 0, SND_STOP, 0);

			// return without setting nextthink
			return;
		}

		if (pitch > 255) pitch = 255;
		if (pitch < 1) pitch = 1;

		m_dpv.pitch = pitch;

		fChanged |= (prev != pitch);
		flags |= SND_CHANGE_PITCH;
	}

	// ==================
	// amplitude envelope
	// ==================
	if (m_dpv.fadein || m_dpv.fadeout)
	{
		prev = m_dpv.volfrac >> 8;

		if (m_dpv.fadein > 0)
			m_dpv.volfrac += m_dpv.fadein;
		else if (m_dpv.fadeout > 0)
			m_dpv.volfrac -= m_dpv.fadeout;

		vol = m_dpv.volfrac >> 8;

		if (vol > m_dpv.volrun)
		{
			vol = m_dpv.volrun;
			m_dpv.fadein = 0;				// done with ramp up
		}

		if (vol < m_dpv.volstart)
		{
			vol = m_dpv.volstart;
			m_dpv.fadeout = 0;				// done with ramp down
			
			// shut sound off
			EmitAmbient( szSoundFile, 
					0, 0, SND_STOP, 0);

			// return without setting nextthink
			return;
		}

		if (vol > 100) vol = 100;
		if (vol < 1) vol = 1;

		m_dpv.vol = vol;

		fChanged |= (prev != vol);
		flags |= SND_CHANGE_VOL;
	}

	// ===================
	// pitch/amplitude LFO
	// ===================
	if (m_dpv.lfotype)
	{
		int pos;

		if (m_dpv.lfofrac > 0x6fffffff)
			m_dpv.lfofrac = 0;

		// update lfo, lfofrac/255 makes a triangle wave 0-255
		m_dpv.lfofrac += m_dpv.lforate;
		pos = m_dpv.lfofrac >> 8;

		if (m_dpv.lfofrac < 0)
		{
			m_dpv.lfofrac = 0;
			m_dpv.lforate = abs(m_dpv.lforate);
			pos = 0;
		}
		else if (pos > 255)
		{
			pos = 255;
			m_dpv.lfofrac = (255 << 8);
			m_dpv.lforate = -abs(m_dpv.lforate);
		}

		switch(m_dpv.lfotype)
		{
		case LFO_SQUARE:
			if (pos < 128)
				m_dpv.lfomult = 255;
			else
				m_dpv.lfomult = 0;
			
			break;
		case LFO_RANDOM:
			if (pos == 255)
				m_dpv.lfomult = RANDOM_LONG(0, 255);
			break;
		case LFO_TRIANGLE:
		default: 
			m_dpv.lfomult = pos;
			break;
		}

		if (m_dpv.lfomodpitch)
		{
			prev = pitch;

			// pitch 0-255
			pitch += ((m_dpv.lfomult - 128) * m_dpv.lfomodpitch) / 100;

			if (pitch > 255) pitch = 255;
			if (pitch < 1) pitch = 1;

			
			fChanged |= (prev != pitch);
			flags |= SND_CHANGE_PITCH;
		}

		if (m_dpv.lfomodvol)
		{
			// vol 0-100
			prev = vol;

			vol += ((m_dpv.lfomult - 128) * m_dpv.lfomodvol) / 100;

			if (vol > 100) vol = 100;
			if (vol < 0) vol = 0;
			
			fChanged |= (prev != vol);
			flags |= SND_CHANGE_VOL;
		}

	}

	// Send update to playing sound only if we actually changed
	// pitch or volume in this routine.

	if (flags && fChanged && !m_isGlobalMp3)
	{
		if (pitch == PITCH_NORM)
			pitch = PITCH_NORM + 1; // don't send 'no pitch' !

		EmitAmbient( szSoundFile, 
				(vol * 0.01), m_flAttenuation, flags, pitch);
	}

	// update ramps at 5hz
	pev->nextthink = gpGlobals->time + 0.2;
	return;
}

// SevenKewp: the linear play modes. The engine's own falloff is off (attenuation 0) and every client is sent its
// own volume, by its distance: full up to "linearmin", falling to nothing at "linearmax".
void CAmbientGeneric :: UpdateLinearVolume( int iExtraFlags )
{
	if ( ( m_fLooping && !m_fActive ) || !m_isLinear )
		return;

	float endTime = m_lastPlayTime + ( m_wavInfo.durationMillis / 1000.0f );
	if ( m_lastPlayTime && endTime - g_engfuncs.pfnTime() < 0.2f && !m_fLooping )
	{
		return; // don't update too close to the end or the sound will restart
	}

	if ( !pev->nextthink || pev->nextthink - gpGlobals->time > 0.1f )
		pev->nextthink = gpGlobals->time + 0.1f;

	char* szSoundFile = (char*) STRING(pev->message);

	for ( int i = 1; i <= gpGlobals->maxClients && i <= (int)sizeof( m_lastLinearVolume ); i++ )
	{
		CBaseEntity *plr = UTIL_PlayerByIndex( i );
		int idx = i - 1;

		if ( !plr )
			continue;

		float dist = ( ( plr->pev->origin + plr->pev->view_ofs ) - pev->origin ).Length();

		if ( dist > m_linearEnd )
		{
			if ( m_lastLinearVolume[idx] != 1 )
			{
				// "stop" the sound, but set volume to the minimum possible so that the client keeps
				// playing it. This way music doesn't restart when briefly leaving the audible range.
				const float minVolume = 1.0f / 255.0f;
				AmbientSoundMsg( ENT(pev), pev->origin, szSoundFile, m_iSoundIndex,
					minVolume, 0.0f, SND_CHANGE_VOL | iExtraFlags, m_dpv.pitch, plr->edict() );
			}

			m_lastLinearVolume[idx] = 1;
			continue;
		}

		float t = 1.0f;
		if ( m_linearEnd > m_linearStart )
			t = min( 1.0f, 1.0f - ( ( dist - m_linearStart ) / ( m_linearEnd - m_linearStart ) ) );
		float vol = m_dpv.vol * t * 0.01f;

		int ivol = ( (int)( vol * 255 ) / 5 ) * 5; // round to multiple of 5 for fewer messages

		if ( ivol != m_lastLinearVolume[idx] )
		{
			AmbientSoundMsg( ENT(pev), pev->origin, szSoundFile, m_iSoundIndex, vol, 0.0f,
				SND_CHANGE_VOL | iExtraFlags, m_dpv.pitch, plr->edict() );
		}

		m_lastLinearVolume[idx] = ivol;
	}
}

// Init all ramp params in preparation to 
// play a new sound

void CAmbientGeneric :: InitModulationParms(void)
{
	int pitchinc;

	m_dpv.volrun = pev->health * 10;	// 0 - 100
	if (m_dpv.volrun > 100) m_dpv.volrun = 100;
	if (m_dpv.volrun < 0) m_dpv.volrun = 0;

	// get presets
	if (m_dpv.preset != 0 && m_dpv.preset <= CDPVPRESETMAX)
	{
		// load preset values
		m_dpv = rgdpvpreset[m_dpv.preset - 1];

		// fixup preset values, just like
		// fixups in KeyValue routine.
		if (m_dpv.spindown > 0)
			m_dpv.spindown = (101 - m_dpv.spindown) * 64;
		if (m_dpv.spinup > 0)
			m_dpv.spinup = (101 - m_dpv.spinup) * 64;

		m_dpv.volstart *= 10;
		m_dpv.volrun *= 10;

		if (m_dpv.fadein > 0)
			m_dpv.fadein = (101 - m_dpv.fadein) * 64;
		if (m_dpv.fadeout > 0)
			m_dpv.fadeout = (101 - m_dpv.fadeout) * 64;

		m_dpv.lforate *= 256;

		m_dpv.fadeinsav = m_dpv.fadein;
		m_dpv.fadeoutsav = m_dpv.fadeout;
		m_dpv.spinupsav = m_dpv.spinup;
		m_dpv.spindownsav = m_dpv.spindown;
	}

	m_dpv.fadein = m_dpv.fadeinsav;
	m_dpv.fadeout = 0; 
	
	if (m_dpv.fadein)
		m_dpv.vol = m_dpv.volstart;
	else
		m_dpv.vol = m_dpv.volrun;

	m_dpv.spinup = m_dpv.spinupsav;
	m_dpv.spindown = 0; 

	if (m_dpv.spinup)
		m_dpv.pitch = m_dpv.pitchstart;
	else
		m_dpv.pitch = m_dpv.pitchrun;

	if (m_dpv.pitch == 0)
		m_dpv.pitch = PITCH_NORM;

	m_dpv.pitchfrac = m_dpv.pitch << 8;
	m_dpv.volfrac = m_dpv.vol << 8;

	m_dpv.lfofrac = 0;
	m_dpv.lforate = abs(m_dpv.lforate);

	m_dpv.cspincount = 1;
	
	if (m_dpv.cspinup) 
	{
		pitchinc = (255 - m_dpv.pitchstart) / m_dpv.cspinup;

		m_dpv.pitchrun = m_dpv.pitchstart + pitchinc;
		if (m_dpv.pitchrun > 255) m_dpv.pitchrun = 255;
	}

	if ((m_dpv.spinupsav || m_dpv.spindownsav || (m_dpv.lfotype && m_dpv.lfomodpitch))
		&& (m_dpv.pitch == PITCH_NORM))
		m_dpv.pitch = PITCH_NORM + 1; // must never send 'no pitch' as first pitch
									  // if we intend to pitch shift later!
}

//
// ToggleUse - turns an ambient sound on or off.  If the 
// ambient is a looping sound, mark sound as active (m_fActive)
// if it's playing, innactive if not.  If the sound is not
// a looping sound, never mark it as active.
//
void CAmbientGeneric :: ToggleUse ( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value )
{
	char* szSoundFile = (char*) STRING(pev->message);
	float fraction;

	if ( useType != USE_TOGGLE )
	{
		if ( (m_fActive && useType == USE_ON) || (!m_fActive && useType == USE_OFF) )
			return;
	}
	// Directly change pitch if arg passed. Only works if sound is already playing.

	if (useType == USE_SET && m_fActive && !m_isGlobalMp3)		// Momentary buttons will pass down a float in here
	{

		fraction = value;
		
		if ( fraction > 1.0 )
			fraction = 1.0;
		if (fraction < 0.0)
			fraction = 0.01;

		m_dpv.pitch = fraction * 255;

		EmitAmbient( szSoundFile, 
					0, 0, SND_CHANGE_PITCH, m_dpv.pitch);

		return;
	}

	// Toggle

	// m_fActive is TRUE only if a looping sound is playing.
	
	if ( m_fActive )
	{// turn sound off

		if (m_dpv.cspinup)
		{
			// Don't actually shut off. Each toggle causes
			// incremental spinup to max pitch

			if (m_dpv.cspincount <= m_dpv.cspinup)
			{	
				int pitchinc;

				// start a new spinup
				m_dpv.cspincount++;
				
				pitchinc = (255 - m_dpv.pitchstart) / m_dpv.cspinup;

				m_dpv.spinup = m_dpv.spinupsav;
				m_dpv.spindown = 0;

				m_dpv.pitchrun = m_dpv.pitchstart + pitchinc * m_dpv.cspincount;
				if (m_dpv.pitchrun > 255) m_dpv.pitchrun = 255;

				pev->nextthink = gpGlobals->time + 0.1;
			}
			
		}
		else
		{
			m_fActive = FALSE;
			
			// HACKHACK - this makes the code in Precache() work properly after a save/restore
			pev->spawnflags |= AMBIENT_SOUND_START_SILENT;

			if (m_dpv.spindownsav || m_dpv.fadeoutsav)
			{
				// spin it down (or fade it) before shutoff if spindown is set
				m_dpv.spindown = m_dpv.spindownsav;
				m_dpv.spinup = 0;

				m_dpv.fadeout = m_dpv.fadeoutsav;
				m_dpv.fadein = 0;
				pev->nextthink = gpGlobals->time + 0.1;
			}
			else if ( m_isGlobalMp3 )
			{
				// stop the music, if no other entity's music replaced this one's meanwhile
				if ( g_hLastMp3PlayerEnt == this )
					UTIL_StopGlobalMp3();
			}
			else
				EmitAmbient( szSoundFile, 
					0, 0, SND_STOP, 0);
		}
	}
	else 
	{// turn sound on

		// only toggle if this is a looping sound.  If not looping, each
		// trigger will cause the sound to play.  If the sound is still
		// playing from a previous trigger press, it will be shut off
		// and then restarted.

		if (m_fLooping || m_isGlobalMp3)
			m_fActive = TRUE;
		else
		{
			// shut sound off now - may be interrupting a long non-looping sound
			BOOL isPlaying = TRUE;

			if ( m_isLinear )
			{
				isPlaying = FALSE;

				if ( m_lastPlayTime )
				{
					// linear sound won't start if stop sound comes at the same time
					float endTime = m_lastPlayTime + ( m_wavInfo.durationMillis / 1000.0f );
					if ( endTime > g_engfuncs.pfnTime() )
						isPlaying = TRUE;
					m_lastPlayTime = 0;
				}
			}

			if ( isPlaying )
				EmitAmbient( szSoundFile,
					0, 0, SND_STOP, 0);
		}
			
		// init all ramp params for startup

		InitModulationParms();

		NextSound();	// SBO 2.0: ambient_random (the old sound was stopped above)
		szSoundFile = (char*) STRING(pev->message);
		m_iszSound = pev->message;	// SBO 2.1

		if ( m_isGlobalMp3 )
		{
			UTIL_PlayGlobalMp3( STRING( m_iszMp3Path ), m_fLooping );
			g_hLastMp3PlayerEnt = this;
		}
		else if ( m_isLinear )
		{
			memset( m_lastLinearVolume, 0, sizeof( m_lastLinearVolume ) );
			UpdateLinearVolume();
		
			// in case SND_STOP was sent this frame too, this will start the sound again
			memset( m_lastLinearVolume, 0, sizeof( m_lastLinearVolume ) );
		}
		else
		{
			EmitAmbient( szSoundFile,
					(m_dpv.vol * 0.01), m_flAttenuation, 0, m_dpv.pitch);
		}

		m_lastPlayTime = g_engfuncs.pfnTime();
		pev->nextthink = gpGlobals->time + 0.1;

	} 
}

// SBO 2.1: the readable class key (trigger_changevalue's operations, trigger_copyvalue): "pitch" as KeyValue keeps it
CKeyValue CAmbientGeneric :: GetKeyValue( const char *keyName )
{
	if ( FStrEq( keyName, "pitch" ) )
	{
		CKeyValue keyvalue = g_emptyKeyValue;
		keyvalue.keyType = KEY_TYPE_INT;
		keyvalue.keyName = "pitch";
		keyvalue.iVal = m_dpv.pitchrun;
		return keyvalue;
	}
	return CBaseEntity::GetKeyValue( keyName );
}

// SBO 2.1: a key changed at run time (keyvalue.cpp KeyValue_DispatchRuntime). Volume ("health", 0-10) and "pitch"
// (0-255) take InitModulationParms' limits and reach a looping sound that plays at once (SND_CHANGE_VOL /
// SND_CHANGE_PITCH, as RampThink sends); a fade or spin in progress keeps running toward the new value. With a
// preset, the preset sets both (InitModulationParms), so they wait for the next turn-on as before. "message": see
// SoundChanged. Any other key applies from the next turn-on, as in 1.38.
void CAmbientGeneric :: RuntimeKeyValueChanged( const char *keyName )
{
	if ( FStrEq( keyName, "message" ) )
	{
		SoundChanged();
		return;
	}

	if ( m_isGlobalMp3 || m_dpv.preset )
		return;

	if ( FStrEq( keyName, "health" ) )
	{
		int vol = (int)( pev->health * 10 );
		if ( vol > 100 ) vol = 100;
		if ( vol < 0 ) vol = 0;
		m_dpv.volrun = vol;
		if ( !m_dpv.fadein && !m_dpv.fadeout )
		{
			m_dpv.vol = vol;
			m_dpv.volfrac = vol << 8;
		}
		SendLiveChange( SND_CHANGE_VOL );
	}
	else if ( FStrEq( keyName, "pitch" ) )
	{
		if ( m_dpv.spinup || m_dpv.spindown || m_dpv.cspinup )
			return;	// the spin ends at the new pitch, or the incremental spin-up keeps its own
		int pitch = m_dpv.pitchrun ? m_dpv.pitchrun : PITCH_NORM;
		if ( pitch == PITCH_NORM && ( m_dpv.spinupsav || m_dpv.spindownsav || ( m_dpv.lfotype && m_dpv.lfomodpitch ) ) )
			pitch = PITCH_NORM + 1;	// as InitModulationParms
		m_dpv.pitch = pitch;
		m_dpv.pitchfrac = pitch << 8;
		SendLiveChange( SND_CHANGE_PITCH );
	}
}

// the playing looping sound takes the new volume / pitch (a one-shot sound plays to its end: a change message
// would start it again)
void CAmbientGeneric :: SendLiveChange( int iFlags )
{
	if ( !m_fActive || m_isGlobalMp3 )
		return;

	if ( m_isLinear )
	{
		// every client's volume again (by its distance), with the pitch
		memset( m_lastLinearVolume, 0, sizeof( m_lastLinearVolume ) );
		UpdateLinearVolume( iFlags & SND_CHANGE_PITCH );
		return;
	}

	EmitAmbient( STRING( m_iszSound ), m_dpv.vol * 0.01, m_flAttenuation, iFlags,
		m_dpv.pitch );
}

// the sound starts again (a new sound name while it plays), as ToggleUse turns it on, with its current volume and pitch
void CAmbientGeneric :: PlayAgain( void )
{
	if ( m_isLinear )
	{
		memset( m_lastLinearVolume, 0, sizeof( m_lastLinearVolume ) );
		UpdateLinearVolume();
		memset( m_lastLinearVolume, 0, sizeof( m_lastLinearVolume ) );
	}
	else
	{
		EmitAmbient( STRING( m_iszSound ), m_dpv.vol * 0.01, m_flAttenuation, 0,
			m_dpv.pitch );
	}
	m_lastPlayTime = g_engfuncs.pfnTime();
	pev->nextthink = gpGlobals->time + 0.1;
}

// SBO 2.1: "message" (the sound) changed at run time. Taken only when the map has already precached that sound (a
// new precache would stop the server), a sentence ("!NAME") only when it exists, a play mode's sound only as a .wav
// whose length is known; an MP3 is never taken nor replaced (the music is a downloaded file). Refused: the old name
// comes back and the console says why. Taken while a looping sound plays: the old one stops (a stop must name the
// playing sound) and the new one starts at once.
void CAmbientGeneric :: SoundChanged( void )
{
	const char *szNew = FStringNull( pev->message ) ? "" : STRING( pev->message );
	const char *szOld = FStringNull( m_iszSound ) ? "" : STRING( m_iszSound );

	if ( !stricmp( szNew, szOld ) )
		return;

	BOOL fUsable;
	char sentence[ 32 ];
	if ( !szNew[0] || m_isGlobalMp3 || HasExtension( szNew, ".mp3" ) )
		fUsable = FALSE;
	else if ( szNew[0] == '!' )
		fUsable = !m_isWav && SENTENCEG_Lookup( szNew, sentence ) >= 0;
	else
		fUsable = Cheat_SoundPrecached( szNew ) && ( !m_isWav || HasExtension( szNew, ".wav" ) );

	wavinfo_t info = m_wavInfo;
	if ( fUsable && m_isWav )
	{
		info = GetWaveFileInfo( szNew );
		fUsable = info.durationMillis > 0;
	}

	if ( !fUsable )
	{
		KeyValue_RefuseNeedsPrecache( pev, "message" );
		pev->message = m_iszSound;
		return;
	}

	if ( m_isWav )
	{
		m_wavInfo = info;
		m_iSoundIndex = PRECACHE_SOUND( (char *)szNew );	// precached already: the engine returns its number
	}

	if ( m_fActive )
		EmitAmbient( szOld, 0, 0, SND_STOP, 0 );

	m_iszSound = pev->message;

	if ( m_fActive )
		PlayAgain();
}

// SevenKewp: a sound started by a play mode is not in the engine's list of spawn-time sounds, so a client that
// joins is told itself (CBasePlayer::PreThink, a second after it joined). Without a play mode nothing is sent:
// the engine does what it always did.
void CAmbientGeneric :: InitSoundForNewJoiner( edict_t *target )
{
	if ( m_isLinear )
	{
		// these are constantly updated and so don't need manual restarting. (SBO: but the volume last sent to
		// this client slot was sent to whoever had it before, so forget it.)
		int idx = ENTINDEX( target ) - 1;
		if ( idx >= 0 && idx < (int)sizeof( m_lastLinearVolume ) )
			m_lastLinearVolume[idx] = 0;
		return;
	}
	if ( !m_isWav || m_wavInfo.durationMillis <= 0 )
		return; // mp3 audio is initialized elsewhere, don't play here

	float playTime = ( g_engfuncs.pfnTime() - m_lastPlayTime ) / ( m_wavInfo.durationMillis / 1000.0f );
	BOOL shouldRestartOnceSound = !m_wavInfo.isLooped && m_lastPlayTime && playTime < 0.5f;

	BOOL isActuallyLooped = m_forceLoop || ( m_wavInfo.isLooped && !m_forceOnce );
	BOOL shouldRestartLoopSound = isActuallyLooped && m_fActive;

	if ( shouldRestartLoopSound || shouldRestartOnceSound )
	{
		AmbientSoundMsg( ENT(pev), pev->origin, STRING(pev->message), m_iSoundIndex,
			( m_dpv.vol * 0.01 ), m_flAttenuation, SND_CHANGE_VOL, m_dpv.pitch, target );
	}
}

static void AmbientGeneric_InitAllSoundsForNewJoiner( edict_t *target )
{
	CBaseEntity *ent = NULL;
	while ( ( ent = UTIL_FindEntityByClassname( ent, "ambient_generic" ) ) != NULL )
		( (CAmbientGeneric *)ent )->InitSoundForNewJoiner( target );

	ent = NULL;
	while ( ( ent = UTIL_FindEntityByClassname( ent, "ambient_music" ) ) != NULL )
		( (CAmbientGeneric *)ent )->InitSoundForNewJoiner( target );
}

// ---- the join state, on the shared per-client send queue (client_sendqueue.h). SevenKewp sends the music in
// ClientPutInServer and the play mode sounds a second later (CBasePlayer m_initSoundTime). On Valve's engine what
// ClientPutInServer writes to the client does not reach it (seen on the HL25 Linux client), so SBO sends both from
// the queue that the client's HUD init starts: the music at once (cursor 0), the play mode sounds one second later
// (cursor 1). The queue also runs at a "fullupdate" (a client's or a plugin's, the weather plugin: every player):
// the client ignores a repeat of the track it plays (the serial), and the play mode sounds go as volume changes
// (SND_CHANGE_VOL): a client already playing the sound only sets its volume again, one without it starts it.

#define MUSIC_QUEUE_DELAY		0.0f	// the music with the HUD init
#define MUSIC_QUEUE_INTERVAL	1.0f	// the play mode sounds a second later (SevenKewp)
#define MUSIC_QUEUE_BYTES		192

static int Music_SendJoinState( CBasePlayer *pPlayer, int &iCursor, int &iBudget )
{
	if ( iCursor == 0 )
	{
		GlobalMp3_InitClient( pPlayer->edict() );
		iCursor = 1;
		return FALSE;		// the sounds after the interval
	}

	AmbientGeneric_InitAllSoundsForNewJoiner( pPlayer->edict() );
	return TRUE;
}

static SendQueue_Sender s_MusicSender( SENDQUEUE_MUSIC, Music_SendJoinState, 0, MUSIC_QUEUE_DELAY,
	MUSIC_QUEUE_INTERVAL, MUSIC_QUEUE_BYTES );

// SevenKewp: music stops with the entity that plays it. (SevenKewp also stops a removed entity's looping sound;
// SBO keeps the SDK's behavior there, for the maps that have it.)
void CAmbientGeneric :: UpdateOnRemove( void )
{
	if ( m_fActive && m_isGlobalMp3 && g_hLastMp3PlayerEnt == this )
		UTIL_StopGlobalMp3();

	CBaseEntity::UpdateOnRemove();
}
// KeyValue - load keyvalue pairs into member data of the
// ambient generic. NOTE: called BEFORE spawn!

void CAmbientGeneric :: KeyValue( KeyValueData *pkvd )
{
	// NOTE: changing any of the modifiers in this code
	// NOTE: also requires changing InitModulationParms code.

	// preset
	if (FStrEq(pkvd->szKeyName, "preset"))
	{
		m_dpv.preset = atoi(pkvd->szValue);
		pkvd->fHandled = TRUE;
	}

	// pitchrun
	else if (FStrEq(pkvd->szKeyName, "pitch"))
	{
		m_dpv.pitchrun = atoi(pkvd->szValue);
		pkvd->fHandled = TRUE;
		
		if (m_dpv.pitchrun > 255) m_dpv.pitchrun = 255;
		if (m_dpv.pitchrun < 0) m_dpv.pitchrun = 0;
	}		

	// pitchstart
	else if (FStrEq(pkvd->szKeyName, "pitchstart"))
	{
		m_dpv.pitchstart = atoi(pkvd->szValue);
		pkvd->fHandled = TRUE;		
		
		if (m_dpv.pitchstart > 255) m_dpv.pitchstart = 255;
		if (m_dpv.pitchstart < 0) m_dpv.pitchstart = 0;
	}

	// spinup
	else if (FStrEq(pkvd->szKeyName, "spinup"))
	{
		m_dpv.spinup = atoi(pkvd->szValue);
		
		if (m_dpv.spinup > 100) m_dpv.spinup = 100;
		if (m_dpv.spinup < 0) m_dpv.spinup = 0;

		if (m_dpv.spinup > 0)
			m_dpv.spinup = (101 - m_dpv.spinup) * 64;
		m_dpv.spinupsav = m_dpv.spinup;
		pkvd->fHandled = TRUE;
	}		

	// spindown
	else if (FStrEq(pkvd->szKeyName, "spindown"))
	{
		m_dpv.spindown = atoi(pkvd->szValue);
		
		if (m_dpv.spindown > 100) m_dpv.spindown = 100;
		if (m_dpv.spindown < 0) m_dpv.spindown = 0;

		if (m_dpv.spindown > 0)
			m_dpv.spindown = (101 - m_dpv.spindown) * 64;
		m_dpv.spindownsav = m_dpv.spindown;
		pkvd->fHandled = TRUE;
	}

	// volstart
	else if (FStrEq(pkvd->szKeyName, "volstart"))
	{
		m_dpv.volstart = atoi(pkvd->szValue);

		if (m_dpv.volstart > 10) m_dpv.volstart = 10;
		if (m_dpv.volstart < 0) m_dpv.volstart = 0;
		
		m_dpv.volstart *= 10;	// 0 - 100

		pkvd->fHandled = TRUE;
	}

	// fadein
	else if (FStrEq(pkvd->szKeyName, "fadein"))
	{
		m_dpv.fadein = atoi(pkvd->szValue);
		
		if (m_dpv.fadein > 100) m_dpv.fadein = 100;
		if (m_dpv.fadein < 0) m_dpv.fadein = 0;

		if (m_dpv.fadein > 0)
			m_dpv.fadein = (101 - m_dpv.fadein) * 64;
		m_dpv.fadeinsav = m_dpv.fadein;
		pkvd->fHandled = TRUE;
	}

	// fadeout
	else if (FStrEq(pkvd->szKeyName, "fadeout"))
	{
		m_dpv.fadeout = atoi(pkvd->szValue);
		
		if (m_dpv.fadeout > 100) m_dpv.fadeout = 100;
		if (m_dpv.fadeout < 0) m_dpv.fadeout = 0;

		if (m_dpv.fadeout > 0)
			m_dpv.fadeout = (101 - m_dpv.fadeout) * 64;
		m_dpv.fadeoutsav = m_dpv.fadeout;
		pkvd->fHandled = TRUE;
	}

	// lfotype
	else if (FStrEq(pkvd->szKeyName, "lfotype"))
	{
		m_dpv.lfotype = atoi(pkvd->szValue);
		if (m_dpv.lfotype > 4) m_dpv.lfotype = LFO_TRIANGLE;
		pkvd->fHandled = TRUE;
	}

	// lforate
	else if (FStrEq(pkvd->szKeyName, "lforate"))
	{
		m_dpv.lforate = atoi(pkvd->szValue);
		
		if (m_dpv.lforate > 1000) m_dpv.lforate = 1000;
		if (m_dpv.lforate < 0) m_dpv.lforate = 0;

		m_dpv.lforate *= 256;

		pkvd->fHandled = TRUE;
	}
	// lfomodpitch
	else if (FStrEq(pkvd->szKeyName, "lfomodpitch"))
	{
		m_dpv.lfomodpitch = atoi(pkvd->szValue);
		if (m_dpv.lfomodpitch > 100) m_dpv.lfomodpitch = 100;
		if (m_dpv.lfomodpitch < 0) m_dpv.lfomodpitch = 0;
		

		pkvd->fHandled = TRUE;
	}

	// lfomodvol
	else if (FStrEq(pkvd->szKeyName, "lfomodvol"))
	{
		m_dpv.lfomodvol = atoi(pkvd->szValue);
		if (m_dpv.lfomodvol > 100) m_dpv.lfomodvol = 100;
		if (m_dpv.lfomodvol < 0) m_dpv.lfomodvol = 0;

		pkvd->fHandled = TRUE;
	}

	// cspinup
	else if (FStrEq(pkvd->szKeyName, "cspinup"))
	{
		m_dpv.cspinup = atoi(pkvd->szValue);
		if (m_dpv.cspinup > 100) m_dpv.cspinup = 100;
		if (m_dpv.cspinup < 0) m_dpv.cspinup = 0;

		pkvd->fHandled = TRUE;
	}

	// SevenKewp: play modes
	else if (FStrEq(pkvd->szKeyName, "playmode"))
	{
		m_playmode = atoi(pkvd->szValue);
		pkvd->fHandled = TRUE;
	}
	else if (FStrEq(pkvd->szKeyName, "linearmin"))
	{
		m_linearStart = atoi(pkvd->szValue)*256;
		pkvd->fHandled = TRUE;
	}
	else if (FStrEq(pkvd->szKeyName, "linearmax"))
	{
		m_linearEnd = atoi(pkvd->szValue)*256;
		pkvd->fHandled = TRUE;
	}
	else
		CBaseEntity::KeyValue( pkvd );
}


// SBO 2.0, from Featureful (halflife-featureful dlls/sound.cpp CAmbientRandom, Half-Life 1 SDK license;
// docs/FEATUREFUL_GUIDE_ENTITIES.md): ambient_random, an ambient_generic that plays a sound picked at random each
// time it is turned on: "message" and up to four more in noise, noise1, noise2, noise3 (.wav or "!sentence").
// Featureful swaps the picked one into "message". Without play modes or MP3 (the sounds differ in length and kind).
class CAmbientRandom : public CAmbientGeneric
{
public:
	void Spawn( void );
	void Precache( void );
	void NextSound( void );
};

LINK_ENTITY_TO_CLASS( ambient_random, CAmbientRandom );

void CAmbientRandom::Spawn( void )
{
	string_t *noises[4] = { &pev->noise, &pev->noise1, &pev->noise2, &pev->noise3 };
	for ( int i = 0; i < 4; i++ )
	{
		if ( !FStringNull( *noises[i] ) && ( !( STRING( *noises[i] ) )[0] || HasExtension( STRING( *noises[i] ), ".mp3" ) ) )
		{
			if ( ( STRING( *noises[i] ) )[0] )
				ALERT( at_console, "ambient_random \"%s\": \"%s\" left out (MP3 is not for ambient_random)\n", STRING( pev->targetname ), STRING( *noises[i] ) );
			*noises[i] = iStringNull;
		}
	}
	// no "message": the first sound set is the one to start with
	if ( FStringNull( pev->message ) || !( STRING( pev->message ) )[0] )
	{
		for ( int i = 0; i < 4; i++ )
		{
			if ( !FStringNull( *noises[i] ) )
			{
				pev->message = *noises[i];
				*noises[i] = iStringNull;
				break;
			}
		}
	}
	if ( !FStringNull( pev->message ) && HasExtension( STRING( pev->message ), ".mp3" ) )
	{
		ALERT( at_console, "ambient_random \"%s\": MP3 is not for ambient_random\n", STRING( pev->targetname ) );
		pev->message = iStringNull;
	}
	m_playmode = PLAYMODE_DEFAULT;
	CAmbientGeneric::Spawn();
}

void CAmbientRandom::Precache( void )
{
	string_t noises[4] = { pev->noise, pev->noise1, pev->noise2, pev->noise3 };
	for ( int i = 0; i < 4; i++ )
	{
		if ( !FStringNull( noises[i] ) && ( STRING( noises[i] ) )[0] != '!' )
			PRECACHE_SOUND( (char *)STRING( noises[i] ) );
	}
	CAmbientGeneric::Precache();
}

void CAmbientRandom::NextSound( void )
{
	string_t *noises[4];
	int count = 0;
	if ( !FStringNull( pev->noise ) )
		noises[count++] = &pev->noise;
	if ( !FStringNull( pev->noise1 ) )
		noises[count++] = &pev->noise1;
	if ( !FStringNull( pev->noise2 ) )
		noises[count++] = &pev->noise2;
	if ( !FStringNull( pev->noise3 ) )
		noises[count++] = &pev->noise3;
	if ( count > 0 )
	{
		string_t *chosen = noises[RANDOM_LONG( 0, count - 1 )];
		string_t tmp = pev->message;
		pev->message = *chosen;
		*chosen = tmp;
	}
}


// =================== ROOM SOUND FX ==========================================

class CEnvSound : public CPointEntity
{
public:
	void KeyValue( KeyValueData* pkvd);
	void Spawn( void );

	void Think( void );
	BOOL ThinkFast( void );

	virtual int		Save( CSave &save );
	virtual int		Restore( CRestore &restore );
	static	TYPEDESCRIPTION m_SaveData[];

	float m_flRadius;
	int m_Roomtype;	// halflife-updated: integer room type (was float)
};

LINK_ENTITY_TO_CLASS( env_sound, CEnvSound );
TYPEDESCRIPTION	CEnvSound::m_SaveData[] = 
{
	DEFINE_FIELD( CEnvSound, m_flRadius, FIELD_FLOAT ),
	DEFINE_FIELD( CEnvSound, m_Roomtype, FIELD_INTEGER ),
};

IMPLEMENT_SAVERESTORE( CEnvSound, CBaseEntity );


void CEnvSound :: KeyValue( KeyValueData *pkvd )
{
	
	if (FStrEq(pkvd->szKeyName, "radius"))
	{
		m_flRadius = atof(pkvd->szValue);
		pkvd->fHandled = TRUE;
	}
	else if (FStrEq(pkvd->szKeyName, "roomtype"))
	{
		m_Roomtype = atoi(pkvd->szValue);
		pkvd->fHandled = TRUE;
	}
	else
		CBaseEntity::KeyValue( pkvd );
}

// returns TRUE if the given sound entity (pev) is in range 
// and can see the given player entity (pevTarget)

BOOL FEnvSoundInRange(entvars_t *pev, entvars_t *pevTarget, float *pflRange) 
{
	CEnvSound *pSound = GetClassPtr( (CEnvSound *)pev );
	Vector vecSpot1 = pev->origin + pev->view_ofs;
	Vector vecSpot2 = pevTarget->origin + pevTarget->view_ofs;
	Vector vecRange;
	float flRange;
	TraceResult tr;

	UTIL_TraceLine(vecSpot1, vecSpot2, ignore_monsters, ENT(pev), &tr);
	
	// check if line of sight crosses water boundary, or is blocked

	if ((tr.fInOpen && tr.fInWater) || tr.flFraction != 1)
		return FALSE;

	// calc range from sound entity to player

	vecRange = tr.vecEndPos - vecSpot1;
	flRange = vecRange.Length();

	if (pSound->m_flRadius < flRange)		
		return FALSE;
	
	if (pflRange)
		*pflRange = flRange;

	return TRUE;
}

//
// A client that is visible and in range of a sound entity will
// have its room_type set by that sound entity.  If two or more
// sound entities are contending for a client, then the nearest
// sound entity to the client will set the client's room_type.
// A client's room_type will remain set to its prior value until
// a new in-range, visible sound entity resets a new room_type.
//
// halflife-updated (halflife #1144/#2936, HLU #164): the room type is no longer cleared when the player
// leaves the active env_sound's range, and it is sent from CBasePlayer::UpdateClientData whenever it
// differs from what the client has (so it is resent after spawn, fullupdate and level changes).
//

// CONSIDER: if player in water state, autoset roomtype to 14,15 or 16. 

void CEnvSound :: Think( void )
{
	pev->nextthink = gpGlobals->time + ( ThinkFast() ? 0.25 : 0.75 );
}

BOOL CEnvSound :: ThinkFast( void )
{
	// get pointer to client if visible; FIND_CLIENT_IN_PVS will
	// cycle through visible clients on consecutive calls.

	edict_t *pentPlayer = FIND_CLIENT_IN_PVS(edict());

	if (FNullEnt(pentPlayer))
		return FALSE; // no player in pvs of sound entity, slow it down
 
	CBasePlayer *pPlayer = GetClassPtr( (CBasePlayer *)VARS(pentPlayer));
	float flRange;

	// check to see if this is the sound entity that is 
	// currently affecting this player

	if ( pPlayer->m_SndLast != NULL && pPlayer->m_SndLast == this )
	{
		// this is the entity currently affecting player, check
		// for validity

		if (pPlayer->m_SndRoomtype != 0 && pPlayer->m_flSndRange != 0)
		{
			// we're looking at a valid sound entity affecting
			// player, make sure it's still valid, update range

			if (FEnvSoundInRange(pev, VARS(pentPlayer), &flRange))
			{
				pPlayer->m_flSndRange = flRange;
				return TRUE;
			}
			else
			{
				// current sound entity affecting player is no longer valid,
				// flag this state by clearing sound handle and range.
				// NOTE: we do not actually change the player's room_type
				// NOTE: until we have a new valid room_type to change it to.

				pPlayer->m_SndLast = NULL;
				pPlayer->m_flSndRange = 0;
			}
		}

		// entity is affecting player but is out of range,
		// wait passively for another entity to usurp it...
		return FALSE;
	}

	// if we got this far, we're looking at an entity that is contending
	// for current player sound. the closest entity to player wins.

	if (FEnvSoundInRange(pev, VARS(pentPlayer), &flRange)) 
	{
		if (flRange < pPlayer->m_flSndRange || pPlayer->m_flSndRange == 0) 
		{
			// new entity is closer to player, so it wins.
			pPlayer->m_SndLast = this;
			pPlayer->m_SndRoomtype = m_Roomtype;
			pPlayer->m_flSndRange = flRange;

			// New room type is sent to player in CBasePlayer::UpdateClientData.

			// crank up nextthink rate for new active sound entity
		}
		// player is not closer to the contending sound entity.
		// this effectively cranks up the think rate of env_sound entities near the player.
	} 

	// player is in pvs of sound entity, but either not visible or
	// not in range. do nothing.

	return TRUE;
}

//
// env_sound - spawn a sound entity that will set player roomtype
// when player moves in range and sight.
//
//
void CEnvSound :: Spawn( )
{
	// spread think times
	pev->nextthink = gpGlobals->time + RANDOM_FLOAT(0.0, 0.5); 
}

// ==================== SENTENCE GROUPS, UTILITY FUNCTIONS  ======================================

#define CSENTENCE_LRU_MAX	32		// max number of elements per sentence group

// group of related sentences

typedef struct sentenceg
{
	char szgroupname[CBSENTENCENAME_MAX];
	int count;
	unsigned char rgblru[CSENTENCE_LRU_MAX];

} SENTENCEG;

#define CSENTENCEG_MAX 200					// max number of sentence groups
// globals

SENTENCEG rgsentenceg[CSENTENCEG_MAX];
int fSentencesInit = FALSE;

char gszallsentencenames[CVOXFILESENTENCEMAX][CBSENTENCENAME_MAX];
int gcallsentences = 0;

// randomize list of sentence name indices

void USENTENCEG_InitLRU(unsigned char *plru, int count)
{
	int i, j, k;
	unsigned char temp;
	
	if (!fSentencesInit)
		return;

	if (count > CSENTENCE_LRU_MAX)
		count = CSENTENCE_LRU_MAX;

	for (i = 0; i < count; i++)
		plru[i] = (unsigned char) i;

	// randomize array
	for (i = 0; i < (count * 4); i++)
	{
		j = RANDOM_LONG(0,count-1);
		k = RANDOM_LONG(0,count-1);
		temp = plru[j];
		plru[j] = plru[k];
		plru[k] = temp;
	}
}

// ignore lru. pick next sentence from sentence group. Go in order until we hit the last sentence, 
// then repeat list if freset is true.  If freset is false, then repeat last sentence.
// ipick is passed in as the requested sentence ordinal.
// ipick 'next' is returned.  
// return of -1 indicates an error.

int USENTENCEG_PickSequential(int isentenceg, char *szfound, int ipick, int freset)
{
	char *szgroupname;
	unsigned char count;
	char sznum[8];
	
	if (!fSentencesInit)
		return -1;

	if (isentenceg < 0)
		return -1;

	szgroupname = rgsentenceg[isentenceg].szgroupname;
	count = rgsentenceg[isentenceg].count;
	
	if (count == 0)
		return -1;

	if (ipick >= count)
		ipick = count-1;

	strcpy(szfound, "!");
	strcat(szfound, szgroupname);
	sprintf(sznum, "%d", ipick);
	strcat(szfound, sznum);
	
	if (ipick >= count)
	{
		if (freset)
			// reset at end of list
			return 0;
		else
			return count;
	}

	return ipick + 1;
}



// pick a random sentence from rootname0 to rootnameX.
// picks from the rgsentenceg[isentenceg] least
// recently used, modifies lru array. returns the sentencename.
// note, lru must be seeded with 0-n randomized sentence numbers, with the
// rest of the lru filled with -1. The first integer in the lru is
// actually the size of the list.  Returns ipick, the ordinal
// of the picked sentence within the group.

int USENTENCEG_Pick(int isentenceg, char *szfound)
{
	char *szgroupname;
	unsigned char *plru;
	unsigned char i;
	unsigned char count;
	char sznum[8];
	unsigned char ipick;
	int ffound = FALSE;
	
	if (!fSentencesInit)
		return -1;

	if (isentenceg < 0)
		return -1;

	szgroupname = rgsentenceg[isentenceg].szgroupname;
	count = rgsentenceg[isentenceg].count;
	plru = rgsentenceg[isentenceg].rgblru;

	while (!ffound)
	{
		for (i = 0; i < count; i++)
			if (plru[i] != 0xFF)
			{
				ipick = plru[i];
				plru[i] = 0xFF;
				ffound = TRUE;
				break;
			}

		if (!ffound)
			USENTENCEG_InitLRU(plru, count);
		else
		{
			strcpy(szfound, "!");
			strcat(szfound, szgroupname);
			sprintf(sznum, "%d", ipick);
			strcat(szfound, sznum);
			return ipick;
		}
	}
	return -1;
}

// ===================== SENTENCE GROUPS, MAIN ROUTINES ========================

// Given sentence group rootname (name without number suffix),
// get sentence group index (isentenceg). Returns -1 if no such name.

int SENTENCEG_GetIndex(const char *szgroupname)
{
	int i;

	if (!fSentencesInit || !szgroupname)
		return -1;

	// search rgsentenceg for match on szgroupname

	i = 0;
	while (rgsentenceg[i].count)
	{
		if (!strcmp(szgroupname, rgsentenceg[i].szgroupname))
			return i;
	i++;
	}

	return -1;
}

// given sentence group index, play random sentence for given entity.
// returns ipick - which sentence was picked to 
// play from the group. Ipick is only needed if you plan on stopping
// the sound before playback is done (see SENTENCEG_Stop).

int SENTENCEG_PlayRndI(edict_t *entity, int isentenceg, 
					  float volume, float attenuation, int flags, int pitch)
{
	char name[64];
	int ipick;

	if (!fSentencesInit)
		return -1;

	name[0] = 0;

	ipick = USENTENCEG_Pick(isentenceg, name);
	if (ipick > 0 && name)
		EMIT_SOUND_DYN(entity, CHAN_VOICE, name, volume, attenuation, flags, pitch);
	return ipick;
}

// same as above, but takes sentence group name instead of index

int SENTENCEG_PlayRndSz(edict_t *entity, const char *szgroupname, 
					  float volume, float attenuation, int flags, int pitch)
{
	char name[64];
	int ipick;
	int isentenceg;

	if (!fSentencesInit)
		return -1;

	name[0] = 0;

	isentenceg = SENTENCEG_GetIndex(szgroupname);
	if (isentenceg < 0)
	{
		ALERT( at_console, "No such sentence group %s\n", szgroupname );
		return -1;
	}

	ipick = USENTENCEG_Pick(isentenceg, name);
	if (ipick >= 0 && name[0])
		EMIT_SOUND_DYN(entity, CHAN_VOICE, name, volume, attenuation, flags, pitch);

	return ipick;
}

// play sentences in sequential order from sentence group.  Reset after last sentence.

int SENTENCEG_PlaySequentialSz(edict_t *entity, const char *szgroupname, 
					  float volume, float attenuation, int flags, int pitch, int ipick, int freset)
{
	char name[64];
	int ipicknext;
	int isentenceg;

	if (!fSentencesInit)
		return -1;

	name[0] = 0;

	isentenceg = SENTENCEG_GetIndex(szgroupname);
	if (isentenceg < 0)
		return -1;

	ipicknext = USENTENCEG_PickSequential(isentenceg, name, ipick, freset);
	if (ipicknext >= 0 && name[0])
		EMIT_SOUND_DYN(entity, CHAN_VOICE, name, volume, attenuation, flags, pitch);
	return ipicknext;
}


// for this entity, for the given sentence within the sentence group, stop
// the sentence.

void SENTENCEG_Stop(edict_t *entity, int isentenceg, int ipick)
{
	char buffer[64];
	char sznum[8];
	
	if (!fSentencesInit)
		return;

	if (isentenceg < 0 || ipick < 0)
		return;
	
	strcpy(buffer, "!");
	strcat(buffer, rgsentenceg[isentenceg].szgroupname);
	sprintf(sznum, "%d", ipick);
	strcat(buffer, sznum);

	STOP_SOUND(entity, CHAN_VOICE, buffer);
}

// open sentences.txt, scan for groups, build rgsentenceg
// Should be called from world spawn, only works on the
// first call and is ignored subsequently.

void SENTENCEG_Init()
{
	char buffer[512];
	char szgroup[64];
	int i, j;
	int isentencegs;

	if (fSentencesInit)
		return;

	memset(gszallsentencenames, 0, CVOXFILESENTENCEMAX * CBSENTENCENAME_MAX);
	gcallsentences = 0;

	memset(rgsentenceg, 0, CSENTENCEG_MAX * sizeof(SENTENCEG));
	memset(buffer, 0, 512);
	memset(szgroup, 0, 64);
	isentencegs = -1;

	
	int filePos = 0, fileSize;
	byte *pMemFile = g_engfuncs.pfnLoadFileForMe( "sound/sentences.txt", &fileSize );
	if ( !pMemFile )
		return;

	// for each line in the file...
	while ( memfgets(pMemFile, fileSize, filePos, buffer, 511) != NULL )
	{
		// skip whitespace
		i = 0;
		while(buffer[i] && buffer[i] == ' ')
			i++;
		
		if (!buffer[i])
			continue;

		if (buffer[i] == '/' || !isalpha(buffer[i]))
			continue;

		// get sentence name
		j = i;
		while (buffer[j] && buffer[j] != ' ')
			j++;

		if (!buffer[j])
			continue;

		if (gcallsentences >= CVOXFILESENTENCEMAX)	// halflife-updated: off-by-one overflow of gszallsentencenames
		{
			ALERT (at_error, "Too many sentences in sentences.txt!\n");
			break;
		}

		// null-terminate name and save in sentences array
		buffer[j] = 0;
		const char *pString = buffer + i;

		if ( strlen( pString ) >= CBSENTENCENAME_MAX )
			ALERT( at_warning, "Sentence %s longer than %d letters\n", pString, CBSENTENCENAME_MAX-1 );

		strcpy( gszallsentencenames[gcallsentences++], pString );

		j--;
		if (j <= i)
			continue;
		if (!isdigit(buffer[j]))
			continue;

		// cut out suffix numbers
		while (j > i && isdigit(buffer[j]))
			j--;

		if (j <= i)
			continue;

		buffer[j+1] = 0;
		
		// if new name doesn't match previous group name, 
		// make a new group.

		if (strcmp(szgroup, &(buffer[i])))
		{
			// name doesn't match with prev name,
			// copy name into group, init count to 1
			isentencegs++;
			if (isentencegs >= CSENTENCEG_MAX)
			{
				ALERT (at_error, "Too many sentence groups in sentences.txt!\n");
				break;
			}

			strcpy(rgsentenceg[isentencegs].szgroupname, &(buffer[i]));
			rgsentenceg[isentencegs].count = 1;

			strcpy(szgroup, &(buffer[i]));

			continue;
		}
		else
		{
			//name matches with previous, increment group count
			if (isentencegs >= 0)
				rgsentenceg[isentencegs].count++;
		}
	}

	g_engfuncs.pfnFreeFile( pMemFile );
	
	fSentencesInit = TRUE;

	// init lru lists

	i = 0;

	while (i < CSENTENCEG_MAX && rgsentenceg[i].count)	// check the bound before reading the entry
	{
		USENTENCEG_InitLRU(&(rgsentenceg[i].rgblru[0]), rgsentenceg[i].count);
		i++;
	}

}

// convert sentence (sample) name to !sentencenum, return !sentencenum

int SENTENCEG_Lookup(const char *sample, char *sentencenum)
{
	char sznum[32];	// halflife-updated: was 8

	int i;
	// this is a sentence name; lookup sentence number
	// and give to engine as string.
	for (i = 0; i < gcallsentences; i++)
		if (!stricmp(gszallsentencenames[i], sample+1))
		{
			if (sentencenum)
			{
				strcpy(sentencenum, "!");
				sprintf(sznum, "%d", i);
				strcat(sentencenum, sznum);
			}
			return i;
		}
	// sentence name not found!
	return -1;
}

void EMIT_SOUND_DYN(edict_t *entity, int channel, const char *sample, float volume, float attenuation,
						   int flags, int pitch)
{
	if (sample && *sample == '!')
	{
		char name[32];
		if (SENTENCEG_Lookup(sample, name) >= 0)
				EMIT_SOUND_DYN2(entity, channel, name, volume, attenuation, flags, pitch);
		else
			ALERT( at_aiconsole, "Unable to find %s in sentences.txt\n", sample );
	}
	else
		EMIT_SOUND_DYN2(entity, channel, sample, volume, attenuation, flags, pitch);
}

// play a specific sentence over the HEV suit speaker - just pass player entity, and !sentencename

void EMIT_SOUND_SUIT(edict_t *entity, const char *sample)
{
	float fvol;
	int pitch = PITCH_NORM;

	fvol = CVAR_GET_FLOAT("suitvolume");
	if (RANDOM_LONG(0,1))
		pitch = RANDOM_LONG(0,6) + 98;

	if (fvol > 0.05)
		EMIT_SOUND_DYN(entity, CHAN_STATIC, sample, fvol, ATTN_NORM, 0, pitch);
}

// play a sentence, randomly selected from the passed in group id, over the HEV suit speaker

void EMIT_GROUPID_SUIT(edict_t *entity, int isentenceg)
{
	float fvol;
	int pitch = PITCH_NORM;

	fvol = CVAR_GET_FLOAT("suitvolume");
	if (RANDOM_LONG(0,1))
		pitch = RANDOM_LONG(0,6) + 98;

	if (fvol > 0.05)
		SENTENCEG_PlayRndI(entity, isentenceg, fvol, ATTN_NORM, 0, pitch);
}

// play a sentence, randomly selected from the passed in groupname

void EMIT_GROUPNAME_SUIT(edict_t *entity, const char *groupname)
{
	float fvol;
	int pitch = PITCH_NORM;

	fvol = CVAR_GET_FLOAT("suitvolume");
	if (RANDOM_LONG(0,1))
		pitch = RANDOM_LONG(0,6) + 98;

	if (fvol > 0.05)
		SENTENCEG_PlayRndSz(entity, groupname, fvol, ATTN_NORM, 0, pitch);
}

// ===================== MATERIAL TYPE DETECTION, MAIN ROUTINES ========================
// 
// Used to detect the texture the player is standing on, map the
// texture name to a material type.  Play footstep sound based
// on material type.

// SBO 2.0: the material registry (pm_materials.h / .c, docs/MATERIALS.md), shared with the player movement. HL's
// own table here (512 names of 12 characters, read once) is gone (in 1.38 the server's copy never loaded the
// file: filePos was uninitialized).

// line reader of the sentences file (SENTENCEG_Init)
static char *memfgets( byte *pMemFile, int fileSize, int &filePos, char *pBuffer, int bufferSize )
{
	// Bullet-proofing
	if ( !pMemFile || !pBuffer )
		return NULL;

	if ( filePos >= fileSize )
		return NULL;

	int i = filePos;
	int last = fileSize;

	// fgets always NULL terminates, so only read bufferSize-1 characters
	if ( last - filePos > (bufferSize-1) )
		last = filePos + (bufferSize-1);

	int stop = 0;

	// Stop at the next newline (inclusive) or end of buffer
	while ( i < last && !stop )
	{
		if ( pMemFile[i] == '\n' )
			stop = 1;
		i++;
	}


	// If we actually advanced the pointer, copy it over
	if ( i != filePos )
	{
		// We read in size bytes
		int size = i - filePos;
		// copy it out
		memcpy( pBuffer, pMemFile + filePos, sizeof(byte)*size );
		
		// If the buffer isn't full, terminate (this is always true)
		if ( size < bufferSize )
			pBuffer[size] = 0;

		// Update file pointer
		filePos = i;
		return pBuffer;
	}

	// No data read, bail
	return NULL;
}

static unsigned char *TEXTURETYPE_Load( const char *path, int *length )
{
	return LOAD_FILE_FOR_ME( (char *)path, length );
}

static void TEXTURETYPE_Free( unsigned char *data )
{
	FREE_FILE( data );
}

static void TEXTURETYPE_Log( const char *text )
{
	ALERT( at_console, "%s", text );
}

// CS:CZ Deleted Scenes' worldspawn grass keys (CWorld::KeyValue), and the map's in use (sent with "GrassInfo")
typedef struct
{
	char	sprite[ MAT_SOUND_LEN ];	// "" the default pair, sprites/grass_01.spr and grass_03.spr
	float	fadeDist;
	float	minHeight;
	float	maxHeight;
	int		density;					// 0: no grass
} grass_keys_t;

static grass_keys_t s_grassKeys;		// the map being loaded
static grass_keys_t s_grass;			// the map in use

void TEXTURETYPE_SetGrassKey( const char *key, const char *value )
{
	if ( FStrEq( key, "grassSprite" ) )
		snprintf( s_grassKeys.sprite, sizeof( s_grassKeys.sprite ), "%s", value );
	else if ( FStrEq( key, "grassFadeDist" ) )
		s_grassKeys.fadeDist = atof( value );
	else if ( FStrEq( key, "grassMinHeight" ) )
		s_grassKeys.minHeight = atof( value );
	else if ( FStrEq( key, "grassMaxHeight" ) )
		s_grassKeys.maxHeight = atof( value );
	else if ( FStrEq( key, "grassDensity" ) )
		s_grassKeys.density = atoi( value );
}

// the map's grass for the client: CS:CZ DS's GrassInfo (string sprite, coord fade distance, coord minimum height,
// coord maximum height, long density). The client checks and bounds the values (environment.cpp).
void TEXTURETYPE_SendGrassInfo( edict_t *client )
{
	extern int gmsgGrassInfo;

	MESSAGE_BEGIN( MSG_ONE, gmsgGrassInfo, NULL, client );
		WRITE_STRING( s_grass.sprite );
		WRITE_COORD( s_grass.fadeDist );
		WRITE_COORD( s_grass.minHeight );
		WRITE_COORD( s_grass.maxHeight );
		WRITE_LONG( s_grass.density );
	MESSAGE_END();
}

// the worldspawn keys of the new map become the map's; a custom sprite goes to the download list
static void TEXTURETYPE_GrassLevelInit()
{
	s_grass = s_grassKeys;
	memset( &s_grassKeys, 0, sizeof( s_grassKeys ) );		// the keys belong to this map only

	if ( s_grass.sprite[ 0 ] )
	{
		if ( MAT_IsSafeAssetPath( s_grass.sprite, ".spr" ) )
			PRECACHE_GENERIC( (char *)STRING( ALLOC_STRING( s_grass.sprite ) ) );
		else
		{
			ALERT( at_console, "materials: worldspawn grassSprite \"%s\" refused (a relative .spr path)\n", s_grass.sprite );
			s_grass.sprite[ 0 ] = 0;
		}
	}
}

static char s_materialsKey[ MAT_PATH_LEN ];		// worldspawn "materials_file" of the map being loaded
static char s_materialsFile[ MAT_PATH_LEN ];	// the map's materials file in use ("": none), sent to the clients

// CWorld::KeyValue: worldspawn "materials_file" (SevenKewp / Sven Co-op). Used by the next TEXTURETYPE_Init.
void TEXTURETYPE_SetMapFile( const char *path )
{
	snprintf( s_materialsKey, sizeof( s_materialsKey ), "%s", path ? path : "" );
}

const char *TEXTURETYPE_MapFile()
{
	return s_materialsFile;
}

// The download list (docs/MATERIALS.md "Download list"): a map's material files and the effect files they name go
// in it with the map, so servers without FastDL send them, as sequences/<map>.seq (trigger_sequence.cpp). The global
// files are in every install: never listed, nor the effect files they name.
#define MAT_DOWNLOADS_MAX	64		// generic resources the material files of one map may add

static const char *const s_sboMaterialFiles[] = { MAT_TEXTURE_LIST, MAT_TEXTURES_FILE, MAT_TYPES_FILE };

static char s_downloads[ MAT_DOWNLOADS_MAX ][ MAT_PATH_LEN ];
static int s_downloadCount;
static qboolean s_mapOwnFiles;			// the map's files include one that is not SBO's: it may name its own effects

// the effect files of the global data (sprites, "sound/<ricochet>"), gathered at every map start before the map's
// own file is read
static char s_sboFxFiles[ MAT_DOWNLOADS_MAX ][ MAT_PATH_LEN ];
static int s_sboFxCount;

static qboolean TEXTURETYPE_IsSboFile( const char *path )
{
	for ( int i = 0; i < (int)ARRAYSIZE( s_sboMaterialFiles ); i++ )
	{
		if ( !stricmp( path, s_sboMaterialFiles[ i ] ) )
			return TRUE;
	}
	return FALSE;
}

static qboolean TEXTURETYPE_InList( char list[][ MAT_PATH_LEN ], int count, const char *path )
{
	for ( int i = 0; i < count; i++ )
	{
		if ( !stricmp( list[ i ], path ) )
			return TRUE;
	}
	return FALSE;
}

// adds a file to the download list once; only called at map start (CWorld::Precache)
static void TEXTURETYPE_AddDownload( const char *path )
{
	if ( TEXTURETYPE_InList( s_downloads, s_downloadCount, path ) )
		return;
	if ( s_downloadCount >= MAT_DOWNLOADS_MAX )
	{
		ALERT( at_console, "materials: more than %d material files for the download list, %s left out\n", MAT_DOWNLOADS_MAX, path );
		return;
	}
	snprintf( s_downloads[ s_downloadCount++ ], MAT_PATH_LEN, "%s", path );
	PRECACHE_GENERIC( (char *)STRING( ALLOC_STRING( path ) ) );		// the engine keeps the pointer
}

// MAT_LoadMapFile: every file the map's file pulls in (itself, #include, #types)
static void TEXTURETYPE_DownloadFile( const char *path, void *ctx )
{
	if ( TEXTURETYPE_IsSboFile( path ) )
		return;
	s_mapOwnFiles = TRUE;
	TEXTURETYPE_AddDownload( path );
}

static void TEXTURETYPE_SboFxFile( const char *path, void *ctx )
{
	if ( s_sboFxCount < MAT_DOWNLOADS_MAX && !TEXTURETYPE_InList( s_sboFxFiles, s_sboFxCount, path ) )
		snprintf( s_sboFxFiles[ s_sboFxCount++ ], MAT_PATH_LEN, "%s", path );
}

static void TEXTURETYPE_SboFx( const mat_fx_t *fx, void *ctx )
{
	MAT_ForEachFxFile( fx, TEXTURETYPE_SboFxFile, NULL );
}

// an effect file of a texture of the map: listed unless the global data names it
static void TEXTURETYPE_DownloadFxFile( const char *path, void *ctx )
{
	if ( !TEXTURETYPE_InList( s_sboFxFiles, s_sboFxCount, path ) )
		TEXTURETYPE_AddDownload( path );
}

// load the registry for this map: sound/materials.txt (Half-Life's, from valve/: SBO ships none),
// materials/textures.txt (SBO's WAD textures), materials/types.txt, then the map's own file: the worldspawn key
// "materials_file", else materials/maps/<map>.txt if there is one (docs/MATERIALS.md). Every file is read through
// the engine's file system (LOAD_FILE_FOR_ME: the game folder, its _addon / _downloads / _hd folders, valve/).
// Called at every map start (CWorld::Precache, after the worldspawn keys), before any player moves.
void TEXTURETYPE_Init()
{
	char path[ MAT_PATH_LEN + 32 ];
	qboolean fromKey = s_materialsKey[ 0 ] != 0;

	MAT_SetLog( TEXTURETYPE_Log );
	MAT_LoadGlobal( TEXTURETYPE_Load, TEXTURETYPE_Free );
	s_sboFxCount = 0;
	MAT_ForEachFx( TEXTURETYPE_SboFx, NULL );
	TEXTURETYPE_GrassLevelInit();

	s_downloadCount = 0;
	s_mapOwnFiles = FALSE;
	s_materialsFile[ 0 ] = 0;
	if ( fromKey )
		snprintf( path, sizeof( path ), "%s", s_materialsKey );
	else
		snprintf( path, sizeof( path ), MAT_MAP_FILE, STRING( gpGlobals->mapname ) );
	s_materialsKey[ 0 ] = 0;		// the key belongs to this map only

	if ( !MAT_IsSafeDataPath( path ) )
	{
		if ( fromKey )
			ALERT( at_console, "materials: worldspawn materials_file \"%s\" refused (a relative .txt path: letters, digits, _ - /, one dot, under 64 characters)\n", path );
		return;
	}

	if ( MAT_LoadMapFile( TEXTURETYPE_Load, TEXTURETYPE_Free, path, TEXTURETYPE_DownloadFile, NULL ) < 0 )
	{
		if ( fromKey )
			ALERT( at_console, "materials: worldspawn materials_file %s not found\n", path );
		return;
	}
	snprintf( s_materialsFile, sizeof( s_materialsFile ), "%s", path );
}

static void TEXTURETYPE_MarkUsed( const char *name, void *ctx )
{
	char stripped[ CBTEXTURENAMEMAX ];
	char *used = (char *)ctx;
	char letter;

	MAT_StripTextureName( name, stripped );
	letter = MAT_FindTextureType( stripped );
	if ( letter >= 'A' && letter <= 'Z' )
		used[ letter - 'A' ] = 1;

	// the impact effect files of this texture (its texture block's, else its letter's), if the map's own files
	// may have named them
	if ( s_mapOwnFiles )
		MAT_ForEachFxFile( MAT_GetFx( letter, stripped ), TEXTURETYPE_DownloadFxFile, NULL );
}

static void TEXTURETYPE_PrecacheList( const mat_sounds_t *list )
{
	for ( int i = 0; i < list->count; i++ )
		PRECACHE_SOUND( (char *)STRING( ALLOC_STRING( list->name[ i ] ) ) );	// the engine keeps the pointer
}

static void TEXTURETYPE_PrecacheStep( const mat_step_t *step )
{
	TEXTURETYPE_PrecacheList( &step->right );
	TEXTURETYPE_PrecacheList( &step->left );
}

// Precaches the step and hit sounds of the materials this map's textures have (its BSP texture lump: every
// texture of the world and the brush entities), plus the default, flesh and slosh materials, ladder and wade.
// Other materials are marked unusable: if one is met anyway, the default material's sounds play.
// Returns the number of materials precached.
int TEXTURETYPE_PrecacheLevel()
{
	char used[ 26 ];
	char path[ 128 ];
	int length = 0, count = 0, textures = -1;

	memset( used, 0, sizeof( used ) );
	used[ MAT_DefaultType() - 'A' ] = 1;
	used[ MAT_FleshType() - 'A' ] = 1;
	used[ MAT_SloshType() - 'A' ] = 1;

	snprintf( path, sizeof( path ), "maps/%s.bsp", STRING( gpGlobals->mapname ) );
	path[ sizeof( path ) - 1 ] = 0;

	byte *data = LOAD_FILE_FOR_ME( path, &length );
	EntityLeafs_MapLoaded( data, length );	// SBO 2.3: the map's BSP tree (entity_leafs.cpp)
	if ( data )
	{
		textures = MAT_ForEachBspTexture( data, length, TEXTURETYPE_MarkUsed, used );
		FREE_FILE( data );
	}

	if ( textures < 0 )
	{
		// no readable BSP: every material
		ALERT( at_console, "materials: could not read the textures of %s, precaching every material\n", path );
		memset( used, 1, sizeof( used ) );
	}

	for ( int i = 0; i < 26; i++ )
	{
		const char letter = (char)( 'A' + i );
		const mat_type_t *type = MAT_GetType( letter );

		MAT_SetUsable( letter, used[ i ] );
		if ( !type || !used[ i ] )
			continue;

		if ( type->has_step )
			TEXTURETYPE_PrecacheStep( &type->step );
		if ( type->has_hit )
		{
			TEXTURETYPE_PrecacheList( &type->hit.sounds );
			if ( type->hit.sparks )
			{
				PRECACHE_SOUND( "buttons/spark5.wav" );
				PRECACHE_SOUND( "buttons/spark6.wav" );
			}
		}
		count++;
	}

	TEXTURETYPE_PrecacheStep( MAT_GetLadderStep() );
	TEXTURETYPE_PrecacheStep( MAT_GetWadeStep() );

	return count;
}

// SBO 2.0: a material a map entity uses besides the map's textures (env_model "Material"): its hit sounds, and the
// letter usable on this map. During the map's precache only (an entity's Precache)
void TEXTURETYPE_PrecacheMaterial( char letter )
{
	const mat_type_t *type = MAT_GetType( letter );

	if ( !type )
		return;

	MAT_SetUsable( letter, 1 );
	if ( type->has_hit )
	{
		TEXTURETYPE_PrecacheList( &type->hit.sounds );
		if ( type->hit.sparks )
		{
			PRECACHE_SOUND( "buttons/spark5.wav" );
			PRECACHE_SOUND( "buttons/spark6.wav" );
		}
	}
}

// SBO 2.x: the brush entity classes with a "material" key of the material letters (docs/MATERIALS.md "Brush
// entities"; func_breakable and func_pushable have their own "material" list). Always brush models.
static const char *const s_brushMaterialClasses[] =
{
	"button_target", "func_button", "func_conveyor", "func_door", "func_door_rotating", "func_guntarget",
	"func_pendulum", "func_plat", "func_platrot", "func_rot_button", "func_rotating", "func_trackautochange",
	"func_trackchange", "func_tracktrain", "func_train", "func_vehicle", "func_wall", "func_wall_toggle",
	"momentary_door", "momentary_rot_button",
};

static BOOL TEXTURETYPE_IsBrushMaterialClass( const char *classname )
{
	if ( !classname )
		return FALSE;
	for ( int i = 0; i < (int)ARRAYSIZE( s_brushMaterialClasses ); i++ )
	{
		if ( !strcmp( classname, s_brushMaterialClasses[ i ] ) )
			return TRUE;
	}
	return FALSE;
}

// SBO 2.x: "material" on one of those classes (cbase.cpp DispatchKeyValue, after the class's own KeyValue): a material
// letter ("M") goes in the entity's body (MAT_BRUSH_BODY), which the clients receive. Anything else (the numbers
// func_breakable uses, which custom maps leave on walls and doors) is not a material: the key does nothing, as in
// 1.38. After the spawn (trigger_changevalue), only a material the map precached is taken.
BOOL BrushMaterial_KeyValue( CBaseEntity *pEntity, const char *szKeyName, const char *value )
{
	if ( !pEntity || !szKeyName || !value || stricmp( szKeyName, "material" ) != 0 )
		return FALSE;

	edict_t *pent = pEntity->edict();
	if ( !TEXTURETYPE_IsBrushMaterialClass( STRING( pent->v.classname ) ) )
		return FALSE;

	if ( !value[0] )
	{
		if ( MAT_BrushBodyLetter( pent->v.body ) )
			pent->v.body = 0;	// no material: the textures'
		return TRUE;
	}

	const char letter = (char)toupper( (unsigned char)value[0] );
	if ( value[1] || !MAT_GetType( letter ) )
		return FALSE;

	if ( pent->v.modelindex && !MAT_IsUsable( letter ) )
	{
		ALERT( at_console, "%s \"%s\": material %c is not used on this map, so its sounds are not loaded: ignored\n",
			STRING( pent->v.classname ), STRING( pent->v.targetname ), letter );
		return TRUE;
	}

	pent->v.body = MAT_BRUSH_BODY( letter );
	return TRUE;
}

// SBO 2.x: after a brush entity's spawn (cbase.cpp DispatchSpawn): the step and hit sounds of its "material", and the
// letter usable on this map. During the map's precache only.
void BrushMaterial_Spawn( edict_t *pent )
{
	const char letter = MAT_BrushBodyLetter( pent->v.body );

	if ( !letter || !TEXTURETYPE_IsBrushMaterialClass( STRING( pent->v.classname ) ) )
		return;

	const mat_type_t *type = MAT_GetType( letter );
	if ( type && type->has_step )
		TEXTURETYPE_PrecacheStep( &type->step );
	TEXTURETYPE_PrecacheMaterial( letter );
}

// SBO 2.x (pm_materials.h): footsteps (pm_shared.c) and hit sounds on a brush entity with a "material" key
char MAT_EntityMaterial( int entindex )
{
	if ( entindex <= gpGlobals->maxClients || entindex >= gpGlobals->maxEntities )
		return 0;

	edict_t *pent = INDEXENT( entindex );
	if ( !pent || pent->free || FStringNull( pent->v.model ) )
		return 0;
	const char *model = STRING( pent->v.model );
	if ( model[0] != '*' )
		return 0;
	return MAT_BrushBodyLetter( pent->v.body );
}

// given texture name, find texture type
// if not found, return type 'concrete'

// NOTE: this routine should ONLY be called if the 
// current texture under the player changes!

char TEXTURETYPE_Find(char *name)
{
	return MAT_FindTextureType( name );
}

// play a strike sound based on the texture that was hit by the attack traceline.  VecSrc/VecEnd are the
// original traceline endpoints used by the attacker, iBulletType is the type of bullet that hit the texture.
// returns volume of strike instrument (crowbar) to play

float TEXTURETYPE_PlaySound(TraceResult *ptr,  Vector vecSrc, Vector vecEnd, int iBulletType)
{
// hit the world, try to play sound based on texture material type
	
	char chTextureType;
	float fvol;
	float fvolbar;
	char szbuffer[CBTEXTURENAMEMAX];
	const char *pTextureName;
	float rgfl1[3];
	float rgfl2[3];
	float fattn;

	if ( !g_pGameRules->PlayTextureSounds() )
		return 0.0;

	CBaseEntity *pEntity = CBaseEntity::Instance(ptr->pHit);

	chTextureType = 0;

	if (pEntity && pEntity->Classify() != CLASS_NONE && pEntity->Classify() != CLASS_MACHINE)
		// hit body
		chTextureType = CHAR_TEX_FLESH;
	else if ( pEntity && MAT_EntityMaterial( pEntity->entindex() ) )
		chTextureType = MAT_EntityMaterial( pEntity->entindex() );	// SBO 2.x: a brush entity's "material" key
	else
	{
		// hit world

		// find texture under strike, get material type

		// copy trace vector into array for trace_texture

		vecSrc.CopyToArray(rgfl1);
		vecEnd.CopyToArray(rgfl2);

		// get texture from entity or world (world is ent(0))
		if (pEntity)
			pTextureName = TRACE_TEXTURE( ENT(pEntity->pev), rgfl1, rgfl2 );
		else
			pTextureName = TRACE_TEXTURE( ENT(0), rgfl1, rgfl2 );
			
		if ( pTextureName )
		{
			// strip leading '-0' or '+0~' or '{' or '!'
			MAT_StripTextureName( pTextureName, szbuffer );
				
			// ALERT ( at_console, "texture hit: %s\n", szbuffer);

			// get texture type
			chTextureType = TEXTURETYPE_Find(szbuffer);	
		}
	}

	if ( chTextureType == MAT_FleshType() && iBulletType == BULLET_PLAYER_CROWBAR )
		return 0.0; // crowbar already makes this sound

	// SBO 2.0: sounds and volumes of the material (HL's values are the registry's built-in types)
	const mat_hit_t *hit = MAT_GetHit( chTextureType );

	fvol = hit->volume;
	fvolbar = hit->volume_bar;
	fattn = hit->attenuation;

	// did we hit a breakable?

	if (pEntity && FClassnameIs(pEntity->pev, "func_breakable"))
	{
		// drop volumes, the object will already play a damaged sound
		fvol /= 1.5;
		fvolbar /= 2.0;	
	}
	else if ( hit->sparks )
	{
		// play random spark if computer

		if ( ptr->flFraction != 1.0 && RANDOM_LONG(0,1))
		{
			UTIL_Sparks( ptr->vecEndPos );

			float flVolume = RANDOM_FLOAT ( 0.7 , 1.0 );//random volume range
			switch ( RANDOM_LONG(0,1) )
			{
				case 0: UTIL_EmitAmbientSound(ENT(0), ptr->vecEndPos, "buttons/spark5.wav", flVolume, ATTN_NORM, 0, 100); break;
				case 1: UTIL_EmitAmbientSound(ENT(0), ptr->vecEndPos, "buttons/spark6.wav", flVolume, ATTN_NORM, 0, 100); break;
				// case 0: EMIT_SOUND(ENT(pev), CHAN_VOICE, "buttons/spark5.wav", flVolume, ATTN_NORM);	break;
				// case 1: EMIT_SOUND(ENT(pev), CHAN_VOICE, "buttons/spark6.wav", flVolume, ATTN_NORM);	break;
			}
		}
	}

	// play material hit sound
	if ( hit->sounds.count > 0 )
		UTIL_EmitAmbientSound(ENT(0), ptr->vecEndPos, hit->sounds.name[RANDOM_LONG(0,hit->sounds.count-1)], fvol, fattn, 0, 96 + RANDOM_LONG(0,0xf));
	//EMIT_SOUND_DYN( ENT(m_pPlayer->pev), CHAN_WEAPON, rgsz[RANDOM_LONG(0,cnt-1)], fvol, ATTN_NORM, 0, 96 + RANDOM_LONG(0,0xf));
			
	return fvolbar;
}

// ===================================================================================
//
// Speaker class. Used for announcements per level, for door lock/unlock spoken voice. 
//

class CSpeaker : public CBaseEntity
{
public:
	void KeyValue( KeyValueData* pkvd);
	void Spawn( void );
	void Precache( void );
	void EXPORT ToggleUse ( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value );
	void EXPORT SpeakerThink( void );
	
	virtual int		Save( CSave &save );
	virtual int		Restore( CRestore &restore );
	static	TYPEDESCRIPTION m_SaveData[];

	virtual int	ObjectCaps( void ) { return (CBaseEntity :: ObjectCaps() & ~FCAP_ACROSS_TRANSITION); }
	
	int	m_preset;			// preset number
};

LINK_ENTITY_TO_CLASS( speaker, CSpeaker );
TYPEDESCRIPTION	CSpeaker::m_SaveData[] = 
{
	DEFINE_FIELD( CSpeaker, m_preset, FIELD_INTEGER ),
};

IMPLEMENT_SAVERESTORE( CSpeaker, CBaseEntity );

//
// ambient_generic - general-purpose user-defined static sound
//
void CSpeaker :: Spawn( void )
{
	char* szSoundFile = (char*) STRING(pev->message);

	if ( !m_preset && (FStringNull( pev->message ) || strlen( szSoundFile ) < 1 ))
	{
		ALERT( at_error, "SPEAKER with no Level/Sentence! at: %f, %f, %f\n", pev->origin.x, pev->origin.y, pev->origin.z );
		pev->nextthink = gpGlobals->time + 0.1;
		SetThink( &CSpeaker::SUB_Remove );
		return;
	}
    pev->solid		= SOLID_NOT;
    pev->movetype	= MOVETYPE_NONE;

	
	SetThink(&CSpeaker::SpeakerThink);
	pev->nextthink = 0.0;

	// allow on/off switching via 'use' function.

	SetUse ( &CSpeaker::ToggleUse );

	Precache( );
}

#define ANNOUNCE_MINUTES_MIN	0.25	 
#define ANNOUNCE_MINUTES_MAX	2.25

void CSpeaker :: Precache( void )
{
	if ( !FBitSet (pev->spawnflags, SPEAKER_START_SILENT ) )
		// set first announcement time for random n second
		pev->nextthink = gpGlobals->time + RANDOM_FLOAT(5.0, 15.0);
}
void CSpeaker :: SpeakerThink( void )
{
	char* szSoundFile;
	float flvolume = pev->health * 0.1;
	float flattenuation = 0.3;
	int flags = 0;
	int pitch = 100;


	// Wait for the talkmonster to finish first.
	if (gpGlobals->time <= CTalkMonster::g_talkWaitTime)
	{
		pev->nextthink = CTalkMonster::g_talkWaitTime + RANDOM_FLOAT( 5, 10 );
		return;
	}
	
	if (m_preset)
	{
		// go lookup preset text, assign szSoundFile
		switch (m_preset)
		{
		case 1: szSoundFile =  "C1A0_"; break;
		case 2: szSoundFile =  "C1A1_"; break;
		case 3: szSoundFile =  "C1A2_"; break;
		case 4: szSoundFile =  "C1A3_"; break;
		case 5: szSoundFile =  "C1A4_"; break; 
		case 6: szSoundFile =  "C2A1_"; break;
		case 7: szSoundFile =  "C2A2_"; break;
		case 8: szSoundFile =  "C2A3_"; break;
		case 9: szSoundFile =  "C2A4_"; break;
		case 10: szSoundFile = "C2A5_"; break;
		case 11: szSoundFile = "C3A1_"; break;
		case 12: szSoundFile = "C3A2_"; break;
		// halflife-updated (VS#3178): an invalid preset left szSoundFile uninitialized
		default: szSoundFile = ""; break;
		}
	} else
		szSoundFile = (char*) STRING(pev->message);
	
	if (szSoundFile[0] == '!')
	{
		// play single sentence, one shot
		UTIL_EmitAmbientSound ( ENT(pev), pev->origin, szSoundFile, 
			flvolume, flattenuation, flags, pitch);

		// shut off and reset
		pev->nextthink = 0.0;
	}
	else
	{
		// make random announcement from sentence group

		if (SENTENCEG_PlayRndSz(ENT(pev), szSoundFile, flvolume, flattenuation, flags, pitch) < 0)
			ALERT(at_console, "Level Design Error!\nSPEAKER has bad sentence group name: %s\n",szSoundFile); 

		// set next announcement time for random 5 to 10 minute delay
		pev->nextthink = gpGlobals->time + 
						RANDOM_FLOAT(ANNOUNCE_MINUTES_MIN * 60.0, ANNOUNCE_MINUTES_MAX * 60.0);

		CTalkMonster::g_talkWaitTime = gpGlobals->time + 5;		// time delay until it's ok to speak: used so that two NPCs don't talk at once
	}

	return;
}


//
// ToggleUse - if an announcement is pending, cancel it.  If no announcement is pending, start one.
//
void CSpeaker :: ToggleUse ( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value )
{
	int fActive = (pev->nextthink > 0.0);

	// fActive is TRUE only if an announcement is pending
	
	if ( useType != USE_TOGGLE )
	{
		// ignore if we're just turning something on that's already on, or
		// turning something off that's already off.
		if ( (fActive && useType == USE_ON) || (!fActive && useType == USE_OFF) )
			return;
	}

	if ( useType == USE_ON )
	{
		// turn on announcements
		pev->nextthink = gpGlobals->time + 0.1;
		return;
	}

	if ( useType == USE_OFF )
	{
		// turn off announcements
		pev->nextthink = 0.0;
		return;
	
	}

	// Toggle announcements

	
	if ( fActive )
	{
		// turn off announcements
		pev->nextthink = 0.0;
	}
	else 
	{
		// turn on announcements
		pev->nextthink = gpGlobals->time + 0.1;
	} 
}

// KeyValue - load keyvalue pairs into member data
// NOTE: called BEFORE spawn!

void CSpeaker :: KeyValue( KeyValueData *pkvd )
{
	
	// preset
	if (FStrEq(pkvd->szKeyName, "preset"))
	{
		m_preset = atoi(pkvd->szValue);
		pkvd->fHandled = TRUE;
	}
	else
		CBaseEntity::KeyValue( pkvd );
}