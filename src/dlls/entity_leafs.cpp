//=========================================================
// SBO 2.3: whether a player can see an entity that is in many BSP leaves (entity_leafs.h)
//=========================================================

#include	<map>
#include	<vector>

#include	"extdll.h"
#include	"util.h"
#include	"entity_leafs.h"
#include	"bsp_leafs.h"

// A brush that moved gets its list when it has stood still this long. Until then its node answers: a list for every
// place on its way would cost more than it saves, and a client draws a mover a moment behind the server.
#define ENTLEAFS_REST	1.0f

// a row of leaves, as in a PVS set, without its empty ends
struct leafrow_t
{
	leafrow_t() : first( 0 ) {}

	void Set( const std::vector<byte> &all )
	{
		size_t end = all.size();
		for ( first = 0; first < end && !all[first]; )
			first++;
		while ( end > first && !all[ end - 1 ] )
			end--;
		bits.assign( all.begin() + first, all.begin() + end );
	}

	bool Seen( const byte *pSet ) const
	{
		for ( size_t i = 0; i < bits.size(); i++ )
		{
			if ( bits[i] & pSet[ first + i ] )
				return true;
		}
		return false;
	}

	size_t				first;	// the byte of a PVS set that bits[0] belongs to
	std::vector<byte>	bits;
};

struct entleafs_t
{
	entleafs_t() : mins( 0, 0, 0 ), maxs( 0, 0, 0 ), since( 0 ), listed( false ) {}

	Vector		mins, maxs;	// the box
	float		since;		// when it was first seen there
	bool		listed;		// leafs are this box's
	leafrow_t	leafs;
};

static CBspLeafs s_Tree;
static std::map<int, entleafs_t> s_Lists;	// by entity index: the big brushes
static std::map<int, leafrow_t> s_Nodes;	// by BSP node: all leaves under it

void EntityLeafs_MapLoaded( const byte *data, int length )
{
	s_Lists.clear();
	s_Nodes.clear();
	s_Tree.Load( data, length );
}

// the engine's answer for an entity in more leaves than it keeps: is any leaf under its node in the set?
static int EntityLeafs_NodeVisible( const edict_t *ent, byte *pSet )
{
	std::map<int, leafrow_t>::iterator i = s_Nodes.find( ent->headnode );
	if ( i == s_Nodes.end() )
	{
		std::vector<byte> bits;
		if ( !s_Tree.Under( ent->headnode, bits ) )
			return ENGINE_CHECK_VISIBILITY( ent, pSet );
		i = s_Nodes.insert( std::make_pair( ent->headnode, leafrow_t() ) ).first;
		i->second.Set( bits );
	}
	return i->second.Seen( pSet );
}

int EntityLeafs_CheckVisibility( int e, const edict_t *ent, byte *pSet )
{
	// the engine knows all leaves of a smaller entity (headnode below 0), and with no set everything is visible
	if ( !pSet || ent->headnode < 0 || !s_Tree.Loaded() )
		return ENGINE_CHECK_VISIBILITY( ent, pSet );

	// Its box has to hold all that is drawn of it: not a model's, nor a turned brush's. An entity that follows another
	// has the leaves of that one.
	if ( *STRING( ent->v.model ) != '*' || ent->v.movetype == MOVETYPE_FOLLOW || ent->v.angles != g_vecZero
		|| ent->v.avelocity != g_vecZero )
		return EntityLeafs_NodeVisible( ent, pSet );

	entleafs_t &list = s_Lists[e];
	if ( list.mins != ent->v.absmin || list.maxs != ent->v.absmax )
	{
		list.mins = ent->v.absmin;
		list.maxs = ent->v.absmax;
		list.since = gpGlobals->time;
		list.listed = false;
	}
	if ( !list.listed )
	{
		std::vector<byte> bits;
		if ( gpGlobals->time - list.since < ENTLEAFS_REST || !s_Tree.Touched( list.mins, list.maxs, bits ) )
			return EntityLeafs_NodeVisible( ent, pSet );
		list.leafs.Set( bits );
		list.listed = true;
	}
	return list.leafs.Seen( pSet );
}

bool EntityLeafs_Box( const Vector &mins, const Vector &maxs, byte *pSet )
{
	std::vector<byte> bits;
	if ( !s_Tree.Loaded() || !s_Tree.Touched( mins, maxs, bits ) )
		return false;
	memcpy( pSet, &bits[0], bits.size() );
	return true;
}

int EntityLeafs_SetBytes( void )
{
	return s_Tree.Loaded() ? s_Tree.SetBytes() : 0;
}

#ifdef SBO_TEST_COMMANDS
int EntityLeafs_TestCompare( const edict_t *ent )
{
	std::vector<byte> bits;

	if ( ent->headnode >= 0 )
	{
		if ( !s_Tree.Under( ent->headnode, bits ) )
			return 0;
		std::vector<byte> set( bits.size(), 0 );
		for ( size_t leaf = 0; leaf < bits.size() * 8; leaf += 1 + bits.size() / 64 )
		{
			set[ leaf >> 3 ] = 1 << ( leaf & 7 );
			if ( !ENGINE_CHECK_VISIBILITY( ent, &set[0] ) != !EntityLeafs_NodeVisible( ent, &set[0] ) )
				return 0;
			set[ leaf >> 3 ] = 0;
		}
		return 1;
	}

	if ( ent->num_leafs <= 0 || ent->v.movetype == MOVETYPE_FOLLOW )
		return -1;
	if ( !s_Tree.Touched( ent->v.absmin, ent->v.absmax, bits ) )
		return 0;

	std::vector<byte> engine( bits.size(), 0 );
	for ( int i = 0; i < ent->num_leafs; i++ )
	{
		const size_t leaf = ent->leafnums[i];
		if ( ( leaf >> 3 ) >= engine.size() )
			return 0;
		engine[ leaf >> 3 ] |= 1 << ( leaf & 7 );
	}
	return engine == bits;
}
#endif
