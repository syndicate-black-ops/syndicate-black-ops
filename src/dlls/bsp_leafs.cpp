//=========================================================
// SBO 2.3: the BSP leaves a box touches, from the map file (bsp_leafs.h)
//=========================================================

#include <string.h>
#include "bsp_leafs.h"

// the map file: a version number, then 15 lumps (offset, length)
static const int BSPFILE_VERSION = 30;
static const int BSPFILE_HEADER = 4 + 15 * 8;
static const int BSPFILE_PLANES = 1;
static const int BSPFILE_NODES = 5;
static const int BSPFILE_LEAFS = 10;
static const int BSPFILE_MODELS = 14;

static const int BSPFILE_PLANE_SIZE = 20;		// float normal[3], dist; int type
static const int BSPFILE_NODE_SIZE = 24;		// int plane; short children[2]; the rest is not needed here
static const int BSPFILE_LEAF_SIZE = 28;		// int contents; ...
static const int BSPFILE_MODEL_SIZE = 64;		// ...; int visleafs at 52; ...
static const int BSPFILE_MODEL_VISLEAFS = 52;

static const int BSPFILE_SOLID = -2;			// CONTENTS_SOLID

static int ReadInt( const unsigned char *p )
{
	int i;
	memcpy( &i, p, sizeof( i ) );
	return i;
}

// a lump of whole entries inside the file; the number of entries, 0: none or damaged
static int FindLump( const unsigned char *data, int length, int lump, int size, const unsigned char **start )
{
	const int ofs = ReadInt( data + 4 + lump * 8 );
	const int len = ReadInt( data + 4 + lump * 8 + 4 );

	if ( ofs < 0 || len <= 0 || ofs > length || len > length - ofs || len % size )
		return 0;

	*start = data + ofs;
	return len / size;
}

void CBspLeafs::Clear()
{
	std::vector<node_t>().swap( m_nodes );
	std::vector<char>().swap( m_solid );
	m_visleafs = 0;
}

bool CBspLeafs::Load( const unsigned char *data, int length )
{
	Clear();

	if ( !data || length < BSPFILE_HEADER || ReadInt( data ) != BSPFILE_VERSION )
		return false;

	const unsigned char *planes, *nodes, *leafs, *models;
	const int numplanes = FindLump( data, length, BSPFILE_PLANES, BSPFILE_PLANE_SIZE, &planes );
	const int numnodes = FindLump( data, length, BSPFILE_NODES, BSPFILE_NODE_SIZE, &nodes );
	const int numleafs = FindLump( data, length, BSPFILE_LEAFS, BSPFILE_LEAF_SIZE, &leafs );
	if ( !numplanes || !numnodes || !numleafs || !FindLump( data, length, BSPFILE_MODELS, BSPFILE_MODEL_SIZE, &models ) )
		return false;

	const int visleafs = ReadInt( models + BSPFILE_MODEL_VISLEAFS );
	if ( visleafs < 1 || visleafs >= numleafs )
		return false;

	m_nodes.resize( numnodes );
	for ( int i = 0; i < numnodes; i++ )
	{
		const unsigned char *p = nodes + i * BSPFILE_NODE_SIZE;
		const int plane = ReadInt( p );
		short children[2];
		memcpy( children, p + 4, sizeof( children ) );

		if ( plane < 0 || plane >= numplanes || children[0] >= numnodes || children[1] >= numnodes
			|| -1 - children[0] >= numleafs || -1 - children[1] >= numleafs )
		{
			Clear();
			return false;
		}

		node_t &n = m_nodes[i];
		const unsigned char *pl = planes + plane * BSPFILE_PLANE_SIZE;
		memcpy( n.normal, pl, sizeof( n.normal ) );
		memcpy( &n.dist, pl + 12, sizeof( n.dist ) );
		n.type = ReadInt( pl + 16 );
		n.children[0] = children[0];
		n.children[1] = children[1];
	}

	m_solid.resize( numleafs );
	for ( int i = 0; i < numleafs; i++ )
		m_solid[i] = ReadInt( leafs + i * BSPFILE_LEAF_SIZE ) == BSPFILE_SOLID;

	m_visleafs = visleafs;
	return true;
}

// the sides of the plane the box is on: 1 front, 2 back, 3 both (BOX_ON_PLANE_SIDE)
static int BoxSides( const float *mins, const float *maxs, const float *normal, float dist, int type )
{
	if ( type >= 0 && type < 3 )
	{
		if ( dist <= mins[type] )
			return 1;
		return dist >= maxs[type] ? 2 : 3;
	}

	float front = 0, back = 0;		// the corners farthest along the normal and against it
	for ( int i = 0; i < 3; i++ )
	{
		front += normal[i] * ( normal[i] < 0 ? mins[i] : maxs[i] );
		back += normal[i] * ( normal[i] < 0 ? maxs[i] : mins[i] );
	}
	return ( front >= dist ? 1 : 0 ) | ( back < dist ? 2 : 0 );
}

// the leaves under the node that the box touches, or all of them without a box
bool CBspLeafs::Walk( int node, const float *mins, const float *maxs, std::vector<unsigned char> &bits ) const
{
	bits.assign( ( m_visleafs + 7 ) >> 3, 0 );
	if ( node < 0 || node >= (int)m_nodes.size() )
		return false;

	std::vector<int> todo( 1, node );
	size_t visited = 0;

	while ( !todo.empty() )
	{
		const int i = todo.back();
		todo.pop_back();

		if ( i < 0 )
		{
			const int leaf = -1 - i;
			if ( leaf >= 1 && leaf <= m_visleafs && !m_solid[leaf] )
				bits[ ( leaf - 1 ) >> 3 ] |= 1 << ( ( leaf - 1 ) & 7 );
			continue;
		}

		// a tree has every node once
		if ( ++visited > m_nodes.size() )
			return false;

		const node_t &n = m_nodes[i];
		const int sides = mins ? BoxSides( mins, maxs, n.normal, n.dist, n.type ) : 3;
		if ( sides & 1 )
			todo.push_back( n.children[0] );
		if ( sides & 2 )
			todo.push_back( n.children[1] );
	}

	return true;
}

bool CBspLeafs::Touched( const float *mins, const float *maxs, std::vector<unsigned char> &bits ) const
{
	return Walk( 0, mins, maxs, bits );
}

bool CBspLeafs::Under( int node, std::vector<unsigned char> &bits ) const
{
	return Walk( node, NULL, NULL, bits );
}
