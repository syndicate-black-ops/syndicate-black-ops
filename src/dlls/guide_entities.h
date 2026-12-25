//=========================================================
// SBO 2.0: entities from the Featureful entity guide (docs/FEATUREFUL_GUIDE_ENTITIES.md): what other files call.
//=========================================================

#ifndef GUIDE_ENTITIES_H
#define GUIDE_ENTITIES_H

// guide_effects.cpp: the env_warpball named szName plays its effect at vecOrigin, its sound on pSoundEnt
// (monstermaker "warpball"). FALSE: no such env_warpball.
BOOL GuideWarpball_Play( const char *szName, const Vector &vecOrigin, edict_t *pSoundEnt );

// guide_monsters.cpp: the next active monster_target an automatic func_tank shoots at (it counts as a player or a
// player ally), from iCursor (start at 0; it moves past the one returned). NULL: no more
CBaseEntity *GuideMonsterTargets_NextForTank( int &iCursor );

// guide_monsters.cpp: empties the monster_target list (worldspawn: the new map's ones add themselves at spawn)
void GuideMonsterTargets_Reset( void );

// guide_monsters.cpp: asks a free monster (alive, not in a script, not fighting) to walk / run at least flMinDist
// away from vecSpot (Featureful CBaseMonster::AskMoveAwayFromSpot; monstermaker "make_blocker_move_away"). FALSE: it
// is busy, or found no spot
BOOL GuideMonster_MoveAwayFromSpot( CBaseMonster *pMonster, const Vector &vecSpot, float flMinDist, BOOL fRun );

// guide_monsters.cpp: where a repel entity (monster_grunt_repel, monster_grunt_hunter_repel) lets its Fed down:
// "spawnorigin" [LP], or "@name", a random entity of that name with its angles (Featureful 523652d0). vecPosition and
// vecAngles are the repel entity's own before the call. FALSE: there is no such place now
#define SF_REPEL_REPEATABLE		8	// works every time it is triggered, not only the first time
BOOL GuideRepel_Place( CBaseEntity *pRepel, string_t iszPlace, CBaseEntity *pActivator, Vector &vecPosition, Vector &vecAngles );

// guide_monsters.cpp: asks the monster under a Fed on a rope, down to 384 units, to run away from there (Featureful
// ce06f1a0). The Fed asks when he starts to slide and again at the end of each round of his rope animation
void GuideRepel_MakeSpace( CBaseMonster *pGrunt );

#endif // GUIDE_ENTITIES_H
