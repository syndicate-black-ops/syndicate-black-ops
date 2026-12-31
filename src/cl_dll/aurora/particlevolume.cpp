// The inside of a brush model, for random spots in it (particlevolume.h).

#include <math.h>	// before cl_util.h (its fabs, min and max macros)
#include <string.h>
#include <vector>

#include "hud.h"
#include "cl_util.h"
#include "const.h"
#include "com_model.h"
#include "particlevolume.h"

#define VOLUME_MAX_DEPTH	1024	// of the brush's node tree

// what a box touches (BoxContents)
#define VOLUME_INSIDE		1
#define VOLUME_OUTSIDE		2

#define VOLUME_MIN_CELL		2.0f	// a cell that small isn't cut any more
#define VOLUME_CUT_EPSILON	0.05f

static float Volume_Size( const float *mins, const float *maxs )
{
	return ( maxs[0] - mins[0] ) * ( maxs[1] - mins[1] ) * ( maxs[2] - mins[2] );
}

bool AuroraVolume::Inside( const float *point ) const
{
	int num = m_pHull->firstclipnode;
	for ( int i = 0; num >= 0; i++ )
	{
		if ( i > VOLUME_MAX_DEPTH || num > m_pHull->lastclipnode )
			return false;
		const dclipnode_t *node = &m_pHull->clipnodes[num];
		const mplane_t *plane = &m_pHull->planes[node->planenum];
		float d;
		if ( plane->type < 3 )
			d = point[plane->type] - plane->dist;
		else
			d = plane->normal[0] * point[0] + plane->normal[1] * point[1] + plane->normal[2] * point[2] - plane->dist;
		num = node->children[d < 0 ? 1 : 0];
	}
	return num != CONTENTS_EMPTY;
}

// what the box of a cell touches below a node, and the first side along an axis that cuts it
int AuroraVolume::BoxContents( int num, Cell &cell, int iDepth )
{
	while ( num >= 0 )
	{
		if ( m_iStepsLeft <= 0 || iDepth > VOLUME_MAX_DEPTH || num > m_pHull->lastclipnode )
			return VOLUME_INSIDE | VOLUME_OUTSIDE;	// not known: its spots are tested
		m_iStepsLeft--;
		iDepth++;

		const dclipnode_t *node = &m_pHull->clipnodes[num];
		const mplane_t *plane = &m_pHull->planes[node->planenum];
		if ( plane->type < 3 )
		{
			const int axis = plane->type;
			if ( cell.mins[axis] >= plane->dist - VOLUME_CUT_EPSILON )
			{
				num = node->children[0];
				continue;
			}
			if ( cell.maxs[axis] <= plane->dist + VOLUME_CUT_EPSILON )
			{
				num = node->children[1];
				continue;
			}
			if ( cell.iCutAxis < 0 )
			{
				cell.iCutAxis = axis;
				cell.flCut = plane->dist;
			}
		}
		else
		{
			float d = -plane->dist, r = 0;
			for ( int i = 0; i < 3; i++ )
			{
				d += plane->normal[i] * ( cell.mins[i] + cell.maxs[i] ) * 0.5f;
				r += (float)fabs( plane->normal[i] ) * ( cell.maxs[i] - cell.mins[i] ) * 0.5f;
			}
			if ( d >= r )
			{
				num = node->children[0];
				continue;
			}
			if ( d <= -r )
			{
				num = node->children[1];
				continue;
			}
		}

		return BoxContents( node->children[0], cell, iDepth ) | BoxContents( node->children[1], cell, iDepth );
	}
	return num == CONTENTS_EMPTY ? VOLUME_OUTSIDE : VOLUME_INSIDE;
}

// false: nothing of the cell is inside
bool AuroraVolume::Classify( Cell &cell )
{
	cell.iCutAxis = -1;
	const int iContents = BoxContents( m_pHull->firstclipnode, cell, 0 );
	cell.bWhole = iContents == VOLUME_INSIDE;
	return ( iContents & VOLUME_INSIDE ) != 0;
}

bool AuroraVolume::Build( struct model_s *pModel )
{
	m_Cells.clear();
	m_flTotal = 0;
	m_pHull = NULL;

	if ( !pModel || pModel->type != mod_brush )
		return false;
	hull_t *pHull = &pModel->hulls[0];
	if ( !pHull->clipnodes || !pHull->planes || pHull->firstclipnode < 0 )
		return false;
	m_pHull = pHull;
	m_iStepsLeft = AURORA_VOLUME_STEPS;

	Cell cell;
	for ( int i = 0; i < 3; i++ )
	{
		cell.mins[i] = pModel->mins[i];
		cell.maxs[i] = pModel->maxs[i];
		if ( !( cell.maxs[i] > cell.mins[i] ) )
			return false;
	}
	if ( Classify( cell ) )
		m_Cells.push_back( cell );

	// the largest cell with an outside part is cut first: at a side of the brush, else in half
	while ( !m_Cells.empty() && m_Cells.size() < AURORA_VOLUME_CELLS && m_iStepsLeft > 0 )
	{
		int iBest = -1;
		float flBest = 0;
		for ( size_t i = 0; i < m_Cells.size(); i++ )
		{
			const Cell &c = m_Cells[i];
			const float flSize = Volume_Size( c.mins, c.maxs );
			if ( c.bWhole || flSize <= flBest )
				continue;
			if ( c.iCutAxis < 0 && c.maxs[0] - c.mins[0] <= VOLUME_MIN_CELL && c.maxs[1] - c.mins[1] <= VOLUME_MIN_CELL
				&& c.maxs[2] - c.mins[2] <= VOLUME_MIN_CELL )
				continue;
			iBest = (int)i;
			flBest = flSize;
		}
		if ( iBest < 0 )
			break;

		Cell a = m_Cells[iBest];
		int axis = a.iCutAxis;
		float flCut = a.flCut;
		if ( axis < 0 )
		{
			axis = 0;
			for ( int i = 1; i < 3; i++ )
				if ( a.maxs[i] - a.mins[i] > a.maxs[axis] - a.mins[axis] )
					axis = i;
			flCut = ( a.mins[axis] + a.maxs[axis] ) * 0.5f;
		}
		Cell b = a;
		a.maxs[axis] = b.mins[axis] = flCut;

		const bool bA = Classify( a ), bB = Classify( b );
		if ( bA )
			m_Cells[iBest] = a;
		else
			m_Cells.erase( m_Cells.begin() + iBest );
		if ( bB )
			m_Cells.push_back( b );
	}

	bool bWhole = false;
	for ( size_t i = 0; i < m_Cells.size(); i++ )
	{
		Cell &c = m_Cells[i];
		m_flTotal += Volume_Size( c.mins, c.maxs );
		c.flEnd = m_flTotal;
		bWhole = bWhole || c.bWhole;
		for ( int j = 0; j < 3; j++ )
		{
			if ( i == 0 || c.mins[j] < m_vecMins[j] ) m_vecMins[j] = c.mins[j];
			if ( i == 0 || c.maxs[j] > m_vecMaxs[j] ) m_vecMaxs[j] = c.maxs[j];
		}
	}
	if ( !( m_flTotal > 0 ) )
		return false;
	if ( bWhole )
		return true;

	// only cells it partly fills: is there a spot inside at all?
	float spot[3];
	for ( int i = 0; i < 32; i++ )
		if ( RandomSpot( spot ) )
			return true;
	return false;
}

bool AuroraVolume::RandomSpot( float *spot ) const
{
	if ( m_Cells.empty() )
		return false;

	for ( int i = 0; i < AURORA_VOLUME_TRIES; i++ )
	{
		// a cell by its size, then a place in it. A place outside starts over with the cell, so that all of the brush
		// gets the same
		const float flPick = gEngfuncs.pfnRandomFloat( 0, m_flTotal );
		size_t lo = 0, hi = m_Cells.size() - 1;
		while ( lo < hi )
		{
			const size_t mid = ( lo + hi ) / 2;
			if ( flPick < m_Cells[mid].flEnd )
				hi = mid;
			else
				lo = mid + 1;
		}
		const Cell &c = m_Cells[lo];
		for ( int j = 0; j < 3; j++ )
			spot[j] = gEngfuncs.pfnRandomFloat( c.mins[j], c.maxs[j] );
		if ( c.bWhole || Inside( spot ) )
			return true;
	}
	return false;
}
