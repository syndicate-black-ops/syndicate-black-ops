//=========================================================
// SBO 2.3: whether a player can see an entity that is in many BSP leaves.
//
// The engine keeps at most 48 leaves of an entity (edict_t leafnums, MAX_ENT_LEAFS). A bigger one counts as visible as
// soon as anything under the BSP node around it is, however far from the entity: the client then gets and draws
// brushes that nothing of the map lets it see, and to find out that nothing is visible the engine walks that whole
// part of the tree, for every player and update.
//   - A brush that stands still is tested with the list of all its leaves (one list, made once): the same rule every
//     smaller entity has.
//   - Models, and brushes that move or are turned, keep the engine's answer, from a list of the leaves under their node.
//=========================================================

#ifndef ENTITY_LEAFS_H
#define ENTITY_LEAFS_H

// a new map: its file, or NULL if it can't be read (then the engine's test answers for every entity)
void EntityLeafs_MapLoaded( const byte *data, int length );

// ENGINE_CHECK_VISIBILITY( ent, pSet ) for the entity with index e: not 0 if a player with this PVS / PAS sees a leaf it
// is in
int EntityLeafs_CheckVisibility( int e, const edict_t *ent, byte *pSet );

// the size of a PVS set in bytes, and the leaves this box touches as such a set; 0, false: the map's file can't be read
int EntityLeafs_SetBytes( void );
bool EntityLeafs_Box( const Vector &mins, const Vector &maxs, byte *pSet );

#ifdef SBO_TEST_COMMANDS
// test_leafs (sbo_test.cpp): 1 as the engine, 0 not: the leaves found for the entity against the engine's own list of
// them; for one in more leaves than that holds, the answer for its node against the engine's, leaf by leaf (on a big
// map for some of them). -1 the entity is in no leaf
int EntityLeafs_TestCompare( const edict_t *ent );
#endif

#endif // ENTITY_LEAFS_H
