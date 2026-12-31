// The pace of the env_static props to a joining player, built by run_test.sh. A stock engine drops a player whose
// reliable buffer (3990 bytes) is full, and with a slow line it is emptied only a few times a second. So a player on the
// network gets one round of at most 600 bytes every 0.1 s, the first after 0.5 s, whatever his settings are; only the
// player who hosts the game gets one every 0.05 s.
#include <vector>
#include "env_static.cpp"

static int s_iFailures;
#define CHECK( x, ... ) do { if ( !( x ) ) { printf( "FAIL %s:%d: %s: ", __FILE__, __LINE__, #x ); printf( __VA_ARGS__ ); printf( "\n" ); s_iFailures++; } } while ( 0 )

//--------------------------------------------------------- the engine: messages are counted

enginefuncs_t g_engfuncs;
static globalvars_t s_Globals;
globalvars_t *gpGlobals = &s_Globals;
DLL_GLOBAL ULONG g_ulFrameCount;
int gmsgStaticProp = 100;

static edict_t s_Edicts[ MAX_CLIENTS + 1 ];
static char s_Strings[ 65536 ];
static int s_iStrings = 1;
static BOOL s_bDedicated;
static int s_iBytes;		// in this frame
static int s_iClears;

static void Eng_MessageBegin( int dest, int type, const float *, edict_t * )
{
	CHECK( dest == MSG_ONE && type == gmsgStaticProp, "dest %d type %d", dest, type );
	s_iBytes += STATICPROP_HEADER_BYTES;
}
static void Eng_MessageEnd( void ) {}
static void Eng_WriteByte( int ) { s_iBytes++; }
static void Eng_WriteShort( int ) { s_iBytes += 2; }
static void Eng_WriteString( const char *sz ) { s_iBytes += strlen( sz ) + 1; }
static int Eng_IndexOfEdict( const edict_t *p ) { return p - s_Edicts; }
static int Eng_IsDedicatedServer( void ) { return s_bDedicated; }
static void Eng_Alert( ALERT_TYPE, char *, ... ) {}
// a client that asks for much, on a server without a limit
static char *Eng_GetInfoKeyBuffer( edict_t * ) { return (char *)"\\rate\\100000"; }
static char *Eng_InfoKeyValue( char *, char * ) { return (char *)"100000"; }
static float Eng_CVarGetFloat( const char * ) { return 0; }

static string_t String( const char *sz )
{
	const int at = s_iStrings;
	strcpy( s_Strings + at, sz );
	s_iStrings += strlen( sz ) + 1;
	return at;
}

//--------------------------------------------------------- a map with many props, some in zones

static void MakeMap( int props )
{
	EnvStatic_Reset();
	s_iStrings = 1;
	string_t names[4];
	for ( int z = 0; z < 40; z++ )
	{
		char name[16];
		sprintf( name, "zone%d", z % 4 );
		const string_t s = String( name );
		if ( z < 4 )
			names[z] = s;
		s_Zones[ s_iZones ].name = names[ z % 4 ];
		s_Zones[ s_iZones ].mins = Vector( z * 100, 0, 0 );
		s_Zones[ s_iZones ].maxs = Vector( z * 100 + 100, 100, 100 );
		s_Zones[ s_iZones++ ].partial = FALSE;
	}
	for ( int m = 0; m < 100; m++ )
	{
		char name[48];
		sprintf( name, "models/a_folder/a_model_of_the_map_%d.mdl", m );
		s_Models[ s_iModels ].name = String( name );
		s_Models[ s_iModels++ ].valid = TRUE;
	}
	for ( int i = 0; i < props; i++ )
	{
		static_prop_t *p = &s_Props[ s_iProps++ ];
		memset( (void *)p, 0, sizeof( *p ) );
		p->model = i % s_iModels;
		p->origin = Vector( i, -i, i * 0.5f );
		p->angles = Vector( 0, i, 0 );
		p->visible = TRUE;
		p->framerate = 1;
		p->scale = 1;
		p->light = -1;
		p->zoneList = -1;
		p->zones = i % 3 ? names[ i % 4 ] : iStringNull;
	}
}

//--------------------------------------------------------- one player joins

struct round_t { double time; int bytes; };

// frames of 1 / fps s, moves: how many times a frame the player's code runs, each a moment later
static std::vector<round_t> Join( int slot, BOOL dedicated, double fps, int moves = 1 )
{
	std::vector<round_t> rounds;
	s_bDedicated = dedicated;
	CBasePlayer *pPlayer = (CBasePlayer *)calloc( 1, sizeof( CBasePlayer ) );
	pPlayer->pev = &s_Edicts[ slot ].v;
	pPlayer->pev->pContainingEntity = &s_Edicts[ slot ];

	const double start = 20;
	gpGlobals->time = start;
	SendQueue_Start( pPlayer, SENDQUEUE_STATIC );
	for ( int frame = 1; pPlayer->m_SendQueue[ SENDQUEUE_STATIC ].sending && frame < fps * 120; frame++ )
	{
		s_iBytes = 0;
		g_ulFrameCount++;
		for ( int move = 0; move < moves; move++ )
		{
			gpGlobals->time = start + frame / fps + move * 0.2;	// a pause: the moves of a second in one frame
			SendQueue_Run( pPlayer );
		}
		if ( s_iBytes )
			rounds.push_back( { frame / fps, s_iBytes } );
	}
	CHECK( !pPlayer->m_SendQueue[ SENDQUEUE_STATIC ].sending, "slot %d at %.0f fps: not finished", slot, fps );
	for ( int i = 0; i < s_iProps; i++ )
		CHECK( HasBit( s_Sent[ slot ].props, i ), "slot %d at %.0f fps: prop %d not sent", slot, fps, i );
	free( pPlayer );
	return rounds;
}

static void CheckPace( const char *who, int slot, BOOL dedicated, double interval )
{
	for ( double fps : { 1000.0, 100.0, 87.0, 60.0, 30.0, 15.0 } )
	{
		const std::vector<round_t> r = Join( slot, dedicated, fps );
		const double eps = 0.0002, frame = 1 / fps;	// gpGlobals->time is a float
		CHECK( r.size() > 20, "%s: %d rounds", who, (int)r.size() );
		CHECK( r[0].time >= 0.5 - eps && r[0].time <= 0.5 + frame + eps, "%s at %.0f fps: first round after %.4f s", who, fps, r[0].time );
		for ( size_t i = 0; i < r.size(); i++ )
		{
			CHECK( r[i].bytes <= ENVSTATIC_QUEUE_BYTES, "%s at %.0f fps: round %d has %d bytes", who, fps, (int)i, r[i].bytes );
			if ( !i )
				continue;
			const double gap = r[i].time - r[ i - 1 ].time;
			CHECK( gap >= interval - eps, "%s at %.0f fps: round %d only %.4f s after the one before", who, fps, (int)i, gap );
			CHECK( gap <= interval + frame + eps, "%s at %.0f fps: round %d not before %.4f s", who, fps, (int)i, gap );
		}
		printf( "%-34s %4.0f frames/s: %3d rounds, the first after %.3f s, all props after %.2f s\n", who, fps, (int)r.size(),
			r[0].time, r.back().time );
	}
}

int main( void )
{
	setvbuf( stdout, NULL, _IONBF, 0 );
	g_engfuncs.pfnMessageBegin = Eng_MessageBegin;
	g_engfuncs.pfnMessageEnd = Eng_MessageEnd;
	g_engfuncs.pfnWriteByte = Eng_WriteByte;
	g_engfuncs.pfnWriteShort = Eng_WriteShort;
	g_engfuncs.pfnWriteString = Eng_WriteString;
	g_engfuncs.pfnIndexOfEdict = Eng_IndexOfEdict;
	g_engfuncs.pfnIsDedicatedServer = Eng_IsDedicatedServer;
	g_engfuncs.pfnAlertMessage = Eng_Alert;
	g_engfuncs.pfnGetInfoKeyBuffer = Eng_GetInfoKeyBuffer;
	g_engfuncs.pfnInfoKeyValue = Eng_InfoKeyValue;
	g_engfuncs.pfnCVarGetFloat = Eng_CVarGetFloat;
	gpGlobals->pStringBase = s_Strings;
	gpGlobals->maxClients = MAX_CLIENTS;
	MakeMap( STATICPROP_MAX_PROPS );

	CheckPace( "dedicated server, player 1", 1, TRUE, 0.1 );
	CheckPace( "dedicated server, player 32", 32, TRUE, 0.1 );
	CheckPace( "listen server, player 2", 2, FALSE, 0.1 );
	CheckPace( "listen server, the host", 1, FALSE, 0.05 );

	// after a pause the moves of a second come in one frame: still one round a frame
	for ( const round_t &r : Join( 2, TRUE, 30, 5 ) )
		CHECK( r.bytes <= ENVSTATIC_QUEUE_BYTES, "%d bytes in one frame", r.bytes );

	printf( s_iFailures ? "static_props_pace: %d FAILED\n" : "static_props_pace: all passed\n", s_iFailures );
	return s_iFailures != 0;
}
