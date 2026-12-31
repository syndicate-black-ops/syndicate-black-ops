// The inside of a brush model, for random spots in it (func_particlevolume, docs/AURORA.md "Particles in a brush").
//
// The map's own clipping data (hull 0) says what is inside. The brush's box is cut into cells: a cell wholly inside
// needs no test, one the brush only partly fills gets a test for each spot. So an L shape, several brushes in one
// entity and slanted sides all count as they are.
#pragma once

#include <vector>

struct model_s;
struct hull_s;

#define AURORA_VOLUME_CELLS		256		// cells a brush is cut into at most
#define AURORA_VOLUME_STEPS		500000	// node visits while the cells are made, at most (a broken map can't stall the game)
#define AURORA_VOLUME_TRIES		128		// spots tried for one particle; none inside: no particle

class AuroraVolume
{
public:
	AuroraVolume( void ) : m_vecMins(), m_vecMaxs(), m_pHull( nullptr ), m_flTotal( 0 ), m_iStepsLeft( 0 ) {}

	// false: nothing of the model is inside (not a brush model, or a brush without a solid inside)
	bool Build( struct model_s *pModel );

	// a random spot inside the brush, every place alike, in the model's own space. False: no luck in all tries
	bool RandomSpot( float *spot ) const;

	bool Inside( const float *point ) const;

	int Cells( void ) const { return (int)m_Cells.size(); }

	float m_vecMins[3], m_vecMaxs[3];	// around the cells, in the model's own space

private:
	struct Cell
	{
		float mins[3], maxs[3];
		bool bWhole;		// all of it is inside
		int iCutAxis;		// a side of the brush along an axis that cuts it, -1 = none
		float flCut;
		float flEnd;		// its volume and that of the cells before it
	};

	int BoxContents( int num, Cell &cell, int iDepth );
	bool Classify( Cell &cell );

	struct hull_s *m_pHull;
	std::vector<Cell> m_Cells;
	float m_flTotal;
	int m_iStepsLeft;
};
