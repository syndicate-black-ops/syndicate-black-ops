//========= SBO world screens: shared by the server (vgui_screen.cpp) and the client (worldscreen.cpp) =========//
//
// The WScreen user message and the client commands vgui_screen_command and vgui_screen_click (docs/WORLD_SCREENS.md,
// "Server and network").
// Plain C, no includes.
//=============================================================================================================//

#ifndef VGUI_SCREEN_SHARED_H
#define VGUI_SCREEN_SHARED_H

// WScreen: the first byte is the operation
#define WSCREEN_OP_DEFINE		0	// short entindex, coord origin[3], short angles[3] (360/65536 deg), coord width,
									// coord height, short inputdistance, byte flags, string panelname;
									// with WSCREEN_FLAG_BOUND also: short carrier entindex, short carrier submodel
									// (the N of its model "*N");
									// with WSCREEN_FLAG_MOVIE also: string moviefilename (a name in video/, VIDEO_MAX_PATH),
									// long milliseconds since the movie started, byte volume (0..10), short radius;
									// then long updatedist (0: the client's worldscreen_update_dist, > 0: units,
									// -1: no limit), byte WSCREEN_DEFINE_*; with WSCREEN_DEFINE_FAR also: long x3
									// origin (float bits); of a screen that shows a camera (the key "camera") also:
									// byte camera number (0: none)
#define WSCREEN_OP_STATE		1	// short entindex, byte flags
#define WSCREEN_OP_PARENT		3	// SBO 2.1, after a DEFINE of a screen with a parent (movewith, not "surface"):
									// short entindex, short parent (entity_state_t::iuser4 form: index, attachment
									// << 11), long x3 local origin (float bits), short x3 local angles: drawn at
									// parent x local on the parent's drawn pose each frame
#define WSCREEN_OP_CONTROL		2	// short entindex, byte control op, string control name, string value
									// (WSCREEN_CONTROL_ANIMATION: string state group, may be "", string sequence;
									// sent to a player who joined later also: short age)
#define WSCREEN_OP_CLICK		4	// a player clicked a button: short entindex, byte player (0: kept, sent to a player who
									// joined later), byte click number (that player's own count), string button name; kept
									// also: short age. Every client plays the button's "anim:" commands
#define WSCREEN_OP_RESET		5	// short entindex, byte click number (the last of this player's clicks the server has dealt
									// with, 0: none): the panel as the layout has it, then the kept state follows. After a
									// click the server refused, and when a round starts
#define WSCREEN_OP_CAMERA		6	// a point_camera, and each change of it: byte number (1 .. WSCREEN_MAX_CAMERAS), byte
									// WSCREEN_CAMERA_*, coord origin[3], short angles[3], byte field of view (degrees
									// across a 4:3 picture); with a parent also: short parent, long x3 local origin,
									// short x3 local angles (as WSCREEN_OP_PARENT); then byte pictures a second; with
									// WSCREEN_CAMERA_FAR also: long x3 origin (float bits)
#define WSCREEN_OP_SHOW			7	// a screen changes to another camera: short entindex, byte camera number (0: none)

// "age": how long ago it was played, 1/10 s (0 .. 65535), so that it is as far as it is for the other players
#define WSCREEN_AGE_PER_SECOND	10
#define WSCREEN_MAX_AGE			65535

#define WSCREEN_MAX_CAMERAS		8			// the cameras of a map that screens show
#define WSCREEN_CAMERA_ON		(1 << 0)
#define WSCREEN_CAMERA_PARENT	(1 << 1)
#define WSCREEN_CAMERA_FAR		(1 << 2)	// WScreen_IsFar: the exact place follows

// DEFINE, the byte after the update distance
#define WSCREEN_DEFINE_CLICKS	(1 << 0)	// the server knows the layout's buttons and shares the clicks on them
#define WSCREEN_DEFINE_FAR		(1 << 1)	// WScreen_IsFar: the exact place follows

// A coord of a message goes from -4096 to 4095.875 and starts over beyond that
static inline int WScreen_IsFar( const float *origin )
{
	int i;
	for ( i = 0; i < 3; i++ )
	{
		if ( origin[i] < -4096.0f || origin[i] >= 4096.0f )
			return 1;
	}
	return 0;
}

// flags
#define WSCREEN_FLAG_ACTIVE		(1 << 0)	// drawn and usable
#define WSCREEN_FLAG_NOCURSOR	(1 << 1)	// "showcursor" 0: no cursor while aimed at it
#define WSCREEN_FLAG_BOUND		(1 << 2)	// "surface": shown on the carrier brush entity's WSCREEN_TOOL_TEXTURE faces
											// (origin / angles / width / height unused)
#define WSCREEN_FLAG_NOINPUT	(1 << 3)	// spawnflag "Input Disabled": display only (no aim, cursor or clicks; fire
											// and secondary fire work as usual; the server refuses its commands)
#define WSCREEN_FLAG_MOVIE		(1 << 4)	// "moviefilename": an Ogg Theora video from video/ instead of a panel (no input)
#define WSCREEN_FLAG_LOOP		(1 << 5)	// "looping" 1: the movie starts over at its end
#define WSCREEN_FLAG_SOUND2D	(1 << 6)	// spawnflag "Movie sound everywhere": same volume everywhere (no falloff)
#define WSCREEN_FLAG_NOSOUND	(1 << 7)	// spawnflag "Movie without sound"

// The tool texture that marks a carrier's screen faces (gamedir/syndicate/sbo_tools.wad; all palette index 255, so
// the faces are invisible with the carrier's render mode Solid). Compared case-insensitively.
#define WSCREEN_TOOL_TEXTURE	"{screen"

// control ops (vgui_control_proxy "mode")
#define WSCREEN_CONTROL_TEXT	0	// value = the new text of a Label / Button
#define WSCREEN_CONTROL_ENABLED	1	// value "1" / "0"
#define WSCREEN_CONTROL_VISIBLE	2	// value "1" / "0"
#define WSCREEN_CONTROL_ANIMATION	3	// value = a sequence of the layout's animation script (<panelname>_anims.txt);
										// the "control" is the state group it is kept under for players who join later
										// ("" = not kept)
// A text sent to a control that has a value (ProgressBar, ContinuousProgressBar, AnalogBar, ContinuousAnalogBar,
// Slider) is that value in percent: a number, 0 .. 100 (clamped).

// A button "command" may list several commands separated by ','. "anim:<sequence>" starts a sequence of the
// layout's animation script: at once on the screen of the player who clicks, and through the server (the button's
// name: vgui_screen_click, WSCREEN_OP_CLICK) on every other player's. The others go to the server.
#define WSCREEN_ANIM_PREFIX	"anim:"

// limits (bytes with the terminator); a panel DEFINE is at most 1 + 2 + 6 + 6 + 4 + 2 + 1 + 32 + 4 + 4 + 1 + 12 = 75 bytes, a
// CONTROL 1 + 2 + 1 + 32 + 128 + 2 = 166, a CLICK 1 + 2 + 1 + 1 + 32 + 2 = 39 (under the engine's 192)
#define WSCREEN_MAX_PANELNAME	32
#define WSCREEN_MAX_CONTROLNAME	32
#define WSCREEN_MAX_VALUE		128
#define WSCREEN_MAX_COMMAND		64

// Clicks a player can make: this many a second, and this many at once. The client keeps to its own limit, so that a
// click it shows is one the server takes: the server's is larger, because clicks made over a time may arrive together.
#define WSCREEN_CLICK_RATE			5.0f
#define WSCREEN_CLICK_BURST			10.0f
#define WSCREEN_CLICK_BURST_SERVER	14.0f

#define WSCREEN_DEFAULT_INPUT_DISTANCE	128
#define WSCREEN_MAX_INPUT_DISTANCE		4096

// A panel name or a button command may only have these characters (no quotes, ';', spaces at the ends...):
// letters, digits, '_', '-'; a command may also have '.', ':' (Source's "submit:<entry>") and single inner spaces.
// A panel name becomes a file name (ui/scripts/screens/<name>.res): no '.', so no "..".
static inline int WScreen_ValidName( const char *s, int maxLen, int isCommand )
{
	int n = 0;
	if ( !s || !s[0] )
		return 0;
	for ( ; s[n]; n++ )
	{
		const char c = s[n];
		if ( n >= maxLen - 1 )
			return 0;
		if ( ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' ) || c == '_' || c == '-' )
			continue;
		if ( isCommand && ( c == '.' || c == ':' || ( c == ' ' && n > 0 && s[n + 1] && s[n + 1] != ' ' ) ) )
			continue;
		return 0;
	}
	return 1;
}

// A button's command starts at least one animation sequence
static inline int WScreen_HasAnim( const char *command )
{
	const char *s = command;
	while ( s && *s )
	{
		const char *prefix = WSCREEN_ANIM_PREFIX;
		while ( *s == ' ' || *s == ',' )
			s++;
		while ( *prefix && *s == *prefix )
		{
			s++;
			prefix++;
		}
		if ( !*prefix )
			return 1;
		while ( *s && *s != ',' )
			s++;
	}
	return 0;
}

// A limit of so much a second and so much at once. All zero: nothing used yet.
typedef struct
{
	float used;
	float last;		// the time of the last call
} wscreen_limit_t;

static inline int WScreen_Allow( wscreen_limit_t *limit, float now, float cost, float perSecond, float atOnce )
{
	limit->used -= ( now - limit->last ) * perSecond;
	if ( limit->used < 0 || now < limit->last )	// a new map starts the clock again
		limit->used = 0;
	limit->last = now;
	if ( limit->used + cost > atOnce )
		return 0;
	limit->used += cost;
	return 1;
}

#endif // VGUI_SCREEN_SHARED_H
