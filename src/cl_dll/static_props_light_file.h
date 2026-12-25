//=========================================================
// SBO 2.0 env_static baked vertex light: the maps/<map>.vlt reader (static_props_light_file.cpp), with no engine or
// SDK dependency so tests/static_props_light runs it alone with AddressSanitizer / UBSan.
//
// File (little endian; written by scripts/bake_prop_lighting.py): "SVLT", int version 1, uint CRC-32 of the .bsp
// (zlib.crc32), int .bsp size, int count; per prop: short prop index, byte name length (< 64), name, 3 float origin,
// short body, int entries, entries x 3 bytes RGB.
//=========================================================

#if !defined( STATIC_PROPS_LIGHT_FILE_H )
#define STATIC_PROPS_LIGHT_FILE_H

struct vlt_record_t
{
	int			id;			// the env_static's prop index (not checked here)
	char		model[64];
	float		origin[3];
	int			body;
	int			entries;
	const unsigned char *rgb;	// entries x 3 bytes, inside the parsed buffer
};

enum
{
	VLT_OK = 0,
	VLT_BAD_HEADER,		// not "SVLT" version 1, or shorter than its header
	VLT_OTHER_MAP,		// made for another .bsp (CRC-32 or size)
};

unsigned int VLT_Crc32( const unsigned char *p, int len );	// zlib.crc32

// Reads the header and the records, at most max of them, into out. Stops at the first record that runs past the
// end of the data. Returns the number of records read; *status says why there are none.
int VLT_Parse( const unsigned char *data, int len, unsigned int bspCrc, int bspSize, vlt_record_t *out, int max, int *status );

#endif // STATIC_PROPS_LIGHT_FILE_H
