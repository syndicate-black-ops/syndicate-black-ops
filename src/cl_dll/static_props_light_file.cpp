//=========================================================
// SBO 2.0 env_static baked vertex light: the maps/<map>.vlt reader (see static_props_light_file.h). Every read is
// checked against the data's length; counts, lengths and entries come from the file and are never trusted.
//=========================================================

#include "static_props_light_file.h"

#include <string.h>

unsigned int VLT_Crc32( const unsigned char *p, int len )
{
	static unsigned int table[256];
	static bool init = false;
	if ( !init )
	{
		for ( unsigned int i = 0; i < 256; i++ )
		{
			unsigned int c = i;
			for ( int k = 0; k < 8; k++ )
				c = ( c & 1 ) ? 0xEDB88320u ^ ( c >> 1 ) : c >> 1;
			table[i] = c;
		}
		init = true;
	}
	unsigned int crc = 0xFFFFFFFFu;
	for ( int i = 0; i < len; i++ )
		crc = table[ ( crc ^ p[i] ) & 0xFF ] ^ ( crc >> 8 );
	return crc ^ 0xFFFFFFFFu;
}

static unsigned int ReadU32( const unsigned char *p )
{
	return (unsigned int)p[0] | ( (unsigned int)p[1] << 8 ) | ( (unsigned int)p[2] << 16 ) | ( (unsigned int)p[3] << 24 );
}

static int ReadS16( const unsigned char *p )
{
	return (short)(unsigned short)( p[0] | ( p[1] << 8 ) );
}

int VLT_Parse( const unsigned char *data, int len, unsigned int bspCrc, int bspSize, vlt_record_t *out, int max, int *status )
{
	*status = VLT_BAD_HEADER;
	if ( !data || len < 20 || memcmp( data, "SVLT", 4 ) || ReadU32( data + 4 ) != 1 )
		return 0;
	if ( ReadU32( data + 8 ) != bspCrc || (int)ReadU32( data + 12 ) != bspSize )
	{
		*status = VLT_OTHER_MAP;
		return 0;
	}
	*status = VLT_OK;

	const unsigned int count = ReadU32( data + 16 );
	int o = 20, used = 0;
	for ( unsigned int i = 0; i < count && used < max; i++ )
	{
		if ( len - o < 3 )
			break;
		const int id = ReadS16( data + o );
		const int nameLen = data[ o + 2 ];
		o += 3;
		if ( nameLen > 63 || len - o < nameLen + 18 )
			break;
		vlt_record_t *r = &out[ used ];
		r->id = id;
		memcpy( r->model, data + o, nameLen );
		r->model[ nameLen ] = '\0';
		o += nameLen;
		for ( int k = 0; k < 3; k++ )
		{
			unsigned int bits = ReadU32( data + o + k * 4 );
			memcpy( &r->origin[k], &bits, 4 );
		}
		r->body = ReadS16( data + o + 12 );
		const unsigned int entries = ReadU32( data + o + 14 );
		o += 18;
		if ( entries > (unsigned int)( len - o ) / 3 )
			break;
		r->entries = (int)entries;
		r->rgb = data + o;
		o += (int)entries * 3;
		used++;
	}
	return used;
}
