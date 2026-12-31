//=========================================================
// SBO 2.3: the BSP leaves a box touches, from the map file (entity_leafs.cpp). No engine headers: the offline test
// (tests/bsp_leafs) builds this file alone.
//=========================================================

#ifndef BSP_LEAFS_H
#define BSP_LEAFS_H

#include <vector>

class CBspLeafs
{
public:
	CBspLeafs() : m_visleafs( 0 ) {}

	// reads the world's tree from a map file (BSP version 30); false and empty: not one, or a damaged file
	bool Load( const unsigned char *data, int length );
	void Clear();
	bool Loaded() const { return !m_nodes.empty(); }
	int SetBytes() const { return ( m_visleafs + 7 ) >> 3; }	// of a PVS set

	// The leaves the box touches, as the engine finds them when it links an entity (SV_FindTouchedLeafs): a row of
	// bits like the engine's PVS sets, one bit for each leaf. false: the tree is damaged
	bool Touched( const float *mins, const float *maxs, std::vector<unsigned char> &bits ) const;

	// all leaves under a node of the tree (edict_t headnode), as such a row. false: no such node, or a damaged tree
	bool Under( int node, std::vector<unsigned char> &bits ) const;

private:
	bool Walk( int node, const float *mins, const float *maxs, std::vector<unsigned char> &bits ) const;

	struct node_t
	{
		float	normal[3];
		float	dist;
		int		type;			// below 3: the plane is square to that axis
		int		children[2];	// below 0: leaf number -1 - child
	};

	std::vector<node_t>	m_nodes;	// 0: the top of the world's tree
	std::vector<char>	m_solid;	// by leaf: nothing is in it (CONTENTS_SOLID)
	int					m_visleafs;	// the leaves 1 to this one are bits 0 and up of a PVS set
};

#endif // BSP_LEAFS_H
