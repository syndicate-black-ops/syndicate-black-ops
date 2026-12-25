//=========================================================
// SBO 2.0 env_static (docs/ENV_STATIC.md): the "StaticProp" user message, server dlls/env_static.cpp, client
// cl_dll/static_props.cpp.
//
//   BYTE  STATICPROP_* type, then:
//   CLEAR    -                         the client forgets all props (first message of every send to a client)
//   MODEL    BYTE model id, STRING model file name
//   PROP     as many props as fit, each as StaticProp_Pack writes it (below)
//   VISIBLE  SHORT prop id, BYTE visible
//   LIGHTORIGIN  SHORT number, 3 x 3 BYTE origin (1/8 unit): SBO 2.0 info_light_origin, a point props are lit from
//   ZONE     BYTE zone id, then as many boxes as fit, each 3 SHORT mins, 3 SHORT maxs (units), of this and the next ids:
//            SBO 2.3 func_prop_zone, area boxes
//
// After CLEAR and the zone boxes come the props. What many of them share (a model's name, a light origin) goes to the
// client once, before the first prop with it.
//=========================================================

#ifndef STATIC_PROPS_SHARED_H
#define STATIC_PROPS_SHARED_H

// 2, 4 and 6 stay free: older demos have messages of another form with these numbers, and the client leaves them out
#define STATICPROP_CLEAR	0
#define STATICPROP_MODEL	1
#define STATICPROP_VISIBLE	3
#define STATICPROP_ZONE		5	// SBO 2.3: func_prop_zone box
#define STATICPROP_PROP		7
#define STATICPROP_LIGHTORIGIN	8	// SBO 2.0: info_light_origin

#define STATICPROP_MAX_PROPS	1024	// props per map
#define STATICPROP_MAX_MODELS	256		// distinct model files per map
#define STATICPROP_MAX_ZONES		256	// SBO 2.3: func_prop_zone boxes per map (ids fit a BYTE)
#define STATICPROP_MAX_PROP_ZONES	64	// SBO 2.3: boxes one prop (or env_model) can belong to

// message sizes, for the send budget: the header (message id, length), and a message with it
#define STATICPROP_HEADER_BYTES			2
#define STATICPROP_MODEL_BYTES( name )	( 5 + (int)strlen( name ) )
#define STATICPROP_LIGHTORIGIN_BYTES	14
#define STATICPROP_ZONE_BYTES( boxes )	( 4 + 12 * ( boxes ) )
#define STATICPROP_MAX_MESSAGE			192	// the engine's limit for a user message, without the header
#define STATICPROP_MESSAGE_ZONES		15	// boxes that fit into a ZONE message

//--------------------------------------------------------- SBO 2.3: a set of zones, a bit for each id

struct static_zones_t
{
	unsigned int	bits[ STATICPROP_MAX_ZONES / 32 ];

	void Clear( void )
	{
		for ( int i = 0; i < STATICPROP_MAX_ZONES / 32; i++ )
			bits[i] = 0;
	}
	void Add( int id )			{ bits[ id >> 5 ] |= 1u << ( id & 31 ); }
	bool Has( int id ) const	{ return ( bits[ id >> 5 ] & ( 1u << ( id & 31 ) ) ) != 0; }
	bool Empty( void ) const	{ return !Meets( *this ); }

	// is a zone in both sets?
	bool Meets( const static_zones_t &other ) const
	{
		unsigned int both = 0;
		for ( int i = 0; i < STATICPROP_MAX_ZONES / 32; i++ )
			both |= bits[i] & other.bits[i];
		return both != 0;
	}
};

//--------------------------------------------------------- a prop in a PROP message

struct static_prop_msg_t
{
	int		id, model;
	bool	visible;		// shown (VISIBLE changes it)
	bool	sky;			// SBO 2.1: "In the 3D sky": drawn only in the env_sky pass, from the sky camera
	int		origin[3];		// 1/8 unit, 24 bits
	int		angles[3];		// 1/256 turn, 0 - 255
	int		render[6];		// rendermode, renderfx, rendercolor (3), renderamt: 0 - 255
	int		body, skin;		// 0 - 255
	int		sequence, framerate, scale;	// 16 bits; framerate and scale in 1/256
	int		light;			// number of a LIGHTORIGIN, -1: none
	static_zones_t	zones;	// SBO 2.3 "zones": the boxes it is drawn in, empty: everywhere
	int		fade;			// SBO 2.3 "fademaxdist" (units, 24 bits): drawn only with the view at most this far from it, 0: always
};

// The message has 3 BYTE with the prop id (10 bits) and these flags, BYTE model id, 3 x 3 BYTE origin, then what the
// flags say, in their order. Without its flag framerate and scale are 1.0, the light is -1, the zones are those of the
// prop before it in the message (none for the first one), all others 0.
#define STATICPROP_F_VISIBLE	( 1 << 10 )
#define STATICPROP_F_SKY		( 1 << 11 )
#define STATICPROP_F_YAW		( 1 << 12 )	// BYTE angles[1], the other two are 0
#define STATICPROP_F_ANGLES		( 1 << 13 )	// 3 BYTE
#define STATICPROP_F_RENDER		( 1 << 14 )	// 6 BYTE
#define STATICPROP_F_BODY		( 1 << 15 )	// BYTE
#define STATICPROP_F_SKIN		( 1 << 16 )	// BYTE
#define STATICPROP_F_SEQUENCE	( 1 << 17 )	// SHORT
#define STATICPROP_F_FRAMERATE	( 1 << 18 )	// SHORT
#define STATICPROP_F_SCALE		( 1 << 19 )	// SHORT
#define STATICPROP_F_LIGHT		( 1 << 20 )	// a number: BYTE, from 255 on BYTE 255 and SHORT
#define STATICPROP_F_ZONES		( 1 << 21 )	// the zones that only one of the two has, this prop or the one before it: LONG
											// (a bit for each of the set's 32 bytes that is not 0), then these bytes
#define STATICPROP_F_FADE		( 1 << 22 )	// 3 BYTE

#define STATICPROP_ONE		256		// 1.0 for framerate and scale

#define STATICPROP_PROP_MAX_BYTES	72	// a prop with everything

// a little endian number of so many bytes; returns the place after it
inline int StaticProp_Put( unsigned char *out, int at, int value, int bytes )
{
	for ( int i = 0; i < bytes; i++ )
		out[ at++ ] = (unsigned char)( ( (unsigned int)value >> ( 8 * i ) ) & 255 );
	return at;
}

inline int StaticProp_PutNumber( unsigned char *out, int at, int number )
{
	if ( number < 255 )
		return StaticProp_Put( out, at, number, 1 );
	return StaticProp_Put( out, StaticProp_Put( out, at, 255, 1 ), number, 2 );
}

// Writes a prop and returns its size in bytes; before: the zones of the prop before it in the message (none: empty)
inline int StaticProp_Pack( const static_prop_msg_t &p, const static_zones_t &before, unsigned char out[ STATICPROP_PROP_MAX_BYTES ] )
{
	unsigned char zones[ STATICPROP_MAX_ZONES / 8 ];
	unsigned int changed = 0;
	for ( int i = 0; i < STATICPROP_MAX_ZONES / 8; i++ )
	{
		zones[i] = (unsigned char)( ( p.zones.bits[ i >> 2 ] ^ before.bits[ i >> 2 ] ) >> ( 8 * ( i & 3 ) ) );
		changed |= zones[i] ? 1u << i : 0;
	}

	int flags = ( p.visible ? STATICPROP_F_VISIBLE : 0 ) | ( p.sky ? STATICPROP_F_SKY : 0 );
	if ( p.angles[0] || p.angles[2] )
		flags |= STATICPROP_F_ANGLES;
	else if ( p.angles[1] )
		flags |= STATICPROP_F_YAW;
	for ( int i = 0; i < 6; i++ )
		flags |= p.render[i] ? STATICPROP_F_RENDER : 0;
	flags |= p.body ? STATICPROP_F_BODY : 0;
	flags |= p.skin ? STATICPROP_F_SKIN : 0;
	flags |= p.sequence ? STATICPROP_F_SEQUENCE : 0;
	flags |= p.framerate != STATICPROP_ONE ? STATICPROP_F_FRAMERATE : 0;
	flags |= p.scale != STATICPROP_ONE ? STATICPROP_F_SCALE : 0;
	flags |= p.light >= 0 ? STATICPROP_F_LIGHT : 0;
	flags |= changed ? STATICPROP_F_ZONES : 0;
	flags |= p.fade ? STATICPROP_F_FADE : 0;

	int at = StaticProp_Put( out, 0, p.id | flags, 3 );
	at = StaticProp_Put( out, at, p.model, 1 );
	for ( int i = 0; i < 3; i++ )
		at = StaticProp_Put( out, at, p.origin[i], 3 );
	if ( flags & STATICPROP_F_YAW )
		at = StaticProp_Put( out, at, p.angles[1], 1 );
	for ( int i = 0; ( flags & STATICPROP_F_ANGLES ) && i < 3; i++ )
		at = StaticProp_Put( out, at, p.angles[i], 1 );
	for ( int i = 0; ( flags & STATICPROP_F_RENDER ) && i < 6; i++ )
		at = StaticProp_Put( out, at, p.render[i], 1 );
	if ( flags & STATICPROP_F_BODY )
		at = StaticProp_Put( out, at, p.body, 1 );
	if ( flags & STATICPROP_F_SKIN )
		at = StaticProp_Put( out, at, p.skin, 1 );
	if ( flags & STATICPROP_F_SEQUENCE )
		at = StaticProp_Put( out, at, p.sequence, 2 );
	if ( flags & STATICPROP_F_FRAMERATE )
		at = StaticProp_Put( out, at, p.framerate, 2 );
	if ( flags & STATICPROP_F_SCALE )
		at = StaticProp_Put( out, at, p.scale, 2 );
	if ( flags & STATICPROP_F_LIGHT )
		at = StaticProp_PutNumber( out, at, p.light );
	if ( flags & STATICPROP_F_ZONES )
		at = StaticProp_Put( out, at, (int)changed, 4 );
	for ( int i = 0; i < STATICPROP_MAX_ZONES / 8; i++ )
	{
		if ( zones[i] )
			at = StaticProp_Put( out, at, zones[i], 1 );
	}
	if ( flags & STATICPROP_F_FADE )
		at = StaticProp_Put( out, at, p.fade, 3 );
	return at;
}

struct static_prop_reader_t
{
	const unsigned char	*in;
	int					size, at;	// at > size: the message ended too early

	int Get( int bytes )
	{
		unsigned int v = 0;
		for ( int i = 0; i < bytes; i++, at++ )
			v |= at < size ? (unsigned int)in[ at ] << ( 8 * i ) : 0;
		return (int)v;
	}
	int GetSigned( int bytes )
	{
		const int sign = 1 << ( 8 * bytes - 1 );
		return ( Get( bytes ) ^ sign ) - sign;
	}
	int GetNumber( void )
	{
		const int n = Get( 1 );
		return n < 255 ? n : Get( 2 );
	}
};

// Reads a prop from size bytes of a message; returns its bytes, 0 when it is cut off. p has the zones of the prop before
// it in the message (none: empty)
inline int StaticProp_Unpack( const unsigned char *in, int size, static_prop_msg_t *p )
{
	static_prop_reader_t r = { in, size, 0 };
	const int flags = r.Get( 3 );
	p->id = flags & ( STATICPROP_MAX_PROPS - 1 );
	p->visible = ( flags & STATICPROP_F_VISIBLE ) != 0;
	p->sky = ( flags & STATICPROP_F_SKY ) != 0;
	p->model = r.Get( 1 );
	for ( int i = 0; i < 3; i++ )
		p->origin[i] = r.GetSigned( 3 );
	p->angles[0] = p->angles[1] = p->angles[2] = 0;
	if ( flags & STATICPROP_F_YAW )
		p->angles[1] = r.Get( 1 );
	for ( int i = 0; ( flags & STATICPROP_F_ANGLES ) && i < 3; i++ )
		p->angles[i] = r.Get( 1 );
	for ( int i = 0; i < 6; i++ )
		p->render[i] = ( flags & STATICPROP_F_RENDER ) ? r.Get( 1 ) : 0;
	p->body = ( flags & STATICPROP_F_BODY ) ? r.Get( 1 ) : 0;
	p->skin = ( flags & STATICPROP_F_SKIN ) ? r.Get( 1 ) : 0;
	p->sequence = ( flags & STATICPROP_F_SEQUENCE ) ? r.GetSigned( 2 ) : 0;
	p->framerate = ( flags & STATICPROP_F_FRAMERATE ) ? r.GetSigned( 2 ) : STATICPROP_ONE;
	p->scale = ( flags & STATICPROP_F_SCALE ) ? r.GetSigned( 2 ) : STATICPROP_ONE;
	p->light = ( flags & STATICPROP_F_LIGHT ) ? r.GetNumber() : -1;
	const unsigned int changed = ( flags & STATICPROP_F_ZONES ) ? (unsigned int)r.Get( 4 ) : 0;
	for ( int i = 0; i < STATICPROP_MAX_ZONES / 8; i++ )
	{
		if ( changed & ( 1u << i ) )
			p->zones.bits[ i >> 2 ] ^= (unsigned int)r.Get( 1 ) << ( 8 * ( i & 3 ) );
	}
	p->fade = ( flags & STATICPROP_F_FADE ) ? r.Get( 3 ) : 0;
	return r.at <= size ? r.at : 0;
}

#ifdef SBO_TEST_COMMANDS
// test_staticlist and test_cl_staticlist: a prop as a line of text, the same on the server and on a client that has got
// everything. light: the point it is lit from (1/8 unit), NULL: none
inline void StaticProp_Describe( const static_prop_msg_t &m, const char *model, const int *light, char *out, int size )
{
	int n = snprintf( out, size, "staticprop %d %s visible %d sky %d origin %d %d %d angles %d %d %d render %d %d %d %d %d %d "
		"body %d skin %d sequence %d framerate %d scale %d fade %d light", m.id, model, m.visible, m.sky, m.origin[0], m.origin[1],
		m.origin[2], m.angles[0], m.angles[1], m.angles[2], m.render[0], m.render[1], m.render[2], m.render[3], m.render[4],
		m.render[5], m.body, m.skin, m.sequence, m.framerate, m.scale, m.fade );
	if ( light && n < size )
		n += snprintf( out + n, size - n, " %d %d %d", light[0], light[1], light[2] );
	if ( n < size )
		n += snprintf( out + n, size - n, " zones" );
	for ( int i = 0; i < STATICPROP_MAX_ZONES && n < size; i++ )
	{
		if ( m.zones.Has( i ) )
			n += snprintf( out + n, size - n, " %d", i );
	}
}
#endif

#endif // STATIC_PROPS_SHARED_H
