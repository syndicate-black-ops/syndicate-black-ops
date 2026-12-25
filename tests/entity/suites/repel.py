"""monster_grunt_repel and monster_grunt_hunter_repel: Repeatable (8), "Spawn position" (spawnorigin), and the monster
under the rope that is asked to move away (Featureful 523652d0, ce06f1a0; hgrunt.cpp, grunt_hunter.cpp,
guide_monsters.cpp). The players are notarget, so the Feds stay calm. A Fed slides 128 to 196 units a second."""

from etest import Suite

SUITE = Suite('repel', 'Rappelling Feds: Repeatable, Spawn position, the monster under the rope', players=1)
SUITE.server_args = ('+developer', '1')     # the console line without a spot is a developer message
S = SUITE
DOC = 'FEATUREFUL_OPTIONS.md'
ROOM = (512, 512, 400)
FED, HUNTER = 'monster_human_grunt', 'monster_grunt_hunter'
DMG_ALWAYSGIB = 8192
MOVETYPE_STEP = 4
MONSTERSTATE_SCRIPT = 6


def calm(t):
    t.flags('player1', '+FL_NOTARGET')
    t.teleport('player1', (-220, -220, 0))


def clean(t):
    """The test's Feds are gone at its end (gibbed), so @class names only the next test's."""
    for cls in (FED, HUNTER):
        t.damage('@' + cls, 5000, DMG_ALWAYSGIB)
    t.wait(0.5)


@S.test('monster_grunt_repel Repeatable (8): it stays and sends a Fed every time it is triggered; both come down',
        players=1, size=ROOM, doc=DOC, covers=('monster_grunt_repel', 'monster_grunt_repel:8'))
def repeatable(t):
    calm(t)
    t.point('monster_grunt_repel', targetname='rep', at=(0, 100, 300), angles='0 270 0', spawnflags='8')
    t.wait(0.3)
    t.mark('go')
    t.fire('rep')
    t.wait(3.5)
    t.fire('rep')
    t.wait(3.5)
    t.snap('end', '@' + FED, 'origin', 'movetype')
    clean(t)
    t.expect.spawned('@' + FED, count=2, after='go')
    t.expect.spawned('@beam', count=2, after='go')
    t.expect.not_removed('rep')
    t.expect.value('end', '@' + FED, 'movetype', MOVETYPE_STEP)


@S.test('monster_grunt_hunter_repel Repeatable (8): the same with Fed Hunters', players=1, size=ROOM, doc=DOC,
        covers=('monster_grunt_hunter_repel', 'monster_grunt_hunter_repel:8'))
def repeatable_hunter(t):
    calm(t)
    t.point('monster_grunt_hunter_repel', targetname='rep', at=(0, 100, 300), angles='0 270 0', spawnflags='8')
    t.wait(0.3)
    t.mark('go')
    t.fire('rep')
    t.wait(3.5)
    t.fire('rep')
    t.wait(3.5)
    clean(t)
    t.expect.spawned('@' + HUNTER, count=2, after='go')
    t.expect.not_removed('rep')


def spot_case(t, repel, fed):
    """spawnorigin names an entity 200 units from the repel entity: the Fed comes down there, turned as the repel
    entity, and the repel entity is gone."""
    calm(t)
    t.point('info_target', targetname='spot', at=(-100, 100, 300), angles='0 90 0')
    t.point(repel, targetname='rep', at=(100, 100, 300), angles='0 270 0', spawnorigin='spot', names=('spawnorigin',))
    t.wait(0.3)
    t.mark('go')
    t.fire('rep')
    t.wait(0.3)
    t.snap('air', '@' + fed, 'origin', 'angles')
    t.snap('air', 'spot', 'origin')
    clean(t)
    t.expect.spawned('@' + fed, count=1, after='go')
    t.expect.removed('rep', after='go')
    t.expect.distance('air', '@' + fed, 'spot', 0, 4)
    t.expect.value('air', '@' + fed, 'angles.y', 270, tol=1)


def calculated_case(t, spawnorigin):
    """The calc_position stands in one corner and works out a point 200 units from it (the origin of an entity there
    and an offset of 40 units)."""
    calm(t)
    t.point('info_target', targetname='base', at=(-140, 100, 300))
    t.point('info_target', targetname='point', at=(-100, 100, 300))
    t.point('calc_position', targetname='calc', at=(150, -150, 300), netname='base', impulse='0', message='40 0 0',
            names=('netname',))
    t.point('monster_grunt_repel', targetname='rep', at=(100, 100, 300), angles='0 270 0',
            spawnorigin=spawnorigin)
    t.wait(0.3)
    t.mark('go')
    t.fire('rep')
    t.wait(0.3)
    t.snap('air', '@' + FED, 'origin')
    t.snap('air', 'point', 'origin')
    clean(t)
    t.expect.spawned('@' + FED, count=1, after='go')
    t.expect.distance('air', '@' + FED, 'point', 0, 4)


@S.test('monster_grunt_repel "Spawn position" with the name of an entity: the Fed comes down there', players=1,
        size=ROOM, doc=DOC, covers=('monster_grunt_repel', 'monster_grunt_repel.spawnorigin'))
def spot(t):
    spot_case(t, 'monster_grunt_repel', FED)


@S.test('monster_grunt_hunter_repel "Spawn position" with the name of an entity: the Fed Hunter comes down there',
        players=1, size=ROOM, doc=DOC, covers=('monster_grunt_hunter_repel', 'monster_grunt_hunter_repel.spawnorigin'))
def spot_hunter(t):
    spot_case(t, 'monster_grunt_hunter_repel', HUNTER)


@S.test('monster_grunt_repel "Spawn position" @name with three entities of that name, two of them blocked by a '
        'monster: the Fed comes down at the free one, turned as that entity', players=1, size=ROOM, doc=DOC,
        covers=('monster_grunt_repel', 'monster_grunt_repel.spawnorigin'))
def random_spot(t):
    calm(t)
    for x, y, yaw in ((-150, 0, 0), (-150, 150, 90), (150, 150, 180)):
        t.point('info_target', targetname='spots', at=(x, y, 300), angles='0 %d 0' % yaw)
    t.point('info_target', targetname='free', at=(-150, 150, 300))
    for x, y in ((-150, 0), (150, 150)):
        t.point('monster_target', at=(x, y, 330))       # a monster for the free-spot test, not solid
    t.point('monster_grunt_repel', targetname='rep', at=(0, -100, 300), angles='0 270 0',
            spawnorigin='@' + t.name('spots'))
    t.wait(0.3)
    t.fire('rep')
    t.wait(0.3)
    t.snap('air', '@' + FED, 'origin', 'angles')
    t.snap('air', 'free', 'origin')
    clean(t)
    t.expect.distance('air', '@' + FED, 'free', 0, 4)
    t.expect.value('air', '@' + FED, 'angles.y', 90, tol=20)     # he looks round on the rope


@S.test('monster_grunt_repel "Spawn position" with the name of a calc_position: the Fed comes down at the point that it '
        'works out, not at the calc_position', players=1, size=ROOM, doc=DOC,
        covers=('monster_grunt_repel', 'monster_grunt_repel.spawnorigin'))
def calculated(t):
    calculated_case(t, 'calc')


@S.test('monster_grunt_repel "Spawn position" @name with the name of a calc_position: the same point', players=1,
        size=ROOM, doc=DOC, covers=('monster_grunt_repel', 'monster_grunt_repel.spawnorigin'))
def calculated_random(t):
    calculated_case(t, '@' + t.name('calc'))


@S.test('monster_grunt_repel "Spawn position" with a range, x y z .. x y z: every Fed comes down inside the box',
        players=1, size=ROOM, doc=DOC, covers=('monster_grunt_repel', 'monster_grunt_repel.spawnorigin'))
def spot_range(t):
    calm(t)
    low, high = t._abs((-200, 60, 280)), t._abs((-60, 200, 300))
    t.point('monster_grunt_repel', targetname='rep', at=(150, -100, 300), angles='0 270 0', spawnflags='8',
            spawnorigin='%g %g %g .. %g %g %g' % (low + high))
    t.point('info_target', targetname='middle', at=(-130, 130, 290))
    t.wait(0.3)
    t.mark('go')
    for i in range(3):
        t.fire('rep')
        t.wait(0.2)
        t.snap('air%d' % i, '@' + FED, 'origin')
        t.snap('air%d' % i, 'middle', 'origin')
        clean(t)
    t.expect.spawned('@' + FED, count=3, after='go')
    for i in range(3):          # half the diagonal of the box, and the way down the rope in 0.2 seconds
        t.expect.distance('air%d' % i, '@' + FED, 'middle', 0, 100, flat=True)


@S.test('monster_grunt_repel "Spawn position" @name without an entity of that name: a console line, no Fed, and the '
        'repel entity can still be used', players=1, size=ROOM, doc=DOC,
        covers=('monster_grunt_repel', 'monster_grunt_repel.spawnorigin'))
def no_spot(t):
    calm(t)
    t.point('monster_grunt_repel', targetname='rep', at=(0, 100, 300), angles='0 270 0', spawnorigin='@et_nowhere')
    t.wait(0.3)
    t.mark('go')
    t.fire('rep')
    t.wait(0.5)
    clean(t)
    t.expect.console('no entity is named "et_nowhere"')
    t.expect.spawned('@' + FED, count=0, after='go')
    t.expect.not_removed('rep')


def under_rope(t, repel, fed):
    """A calm Cop (Prisoner) stands where the Fed lands, 264 units under the repel entity."""
    calm(t)
    t.point('monster_barney', targetname='under', at=(0, 60, 0), angles='0 270 0', spawnflags='16')
    t.point('info_target', targetname='floor', at=(0, 60, 0))
    t.point(repel, targetname='rep', at=(0, 60, 264), angles='0 270 0')
    t.wait(0.5)
    t.snap('before', 'under', 'origin')
    t.fire('rep')
    t.wait(4.0)
    t.snap('end', 'under', 'origin')
    t.snap('end', 'floor', 'origin')
    t.snap('end', '@' + fed, 'origin', 'movetype')
    clean(t)
    t.expect.moved('before', 'end', 'under', flat=True, min_dist=40)
    t.expect.distance('end', '@' + fed, 'floor', 0, 48, flat=False)
    t.expect.value('end', '@' + fed, 'movetype', MOVETYPE_STEP)


@S.test('monster_grunt_repel above a Cop: he runs aside while the Fed is on the rope, who lands on the floor and not '
        'on him (Featureful ce06f1a0)', players=1, size=ROOM, doc=DOC, covers=('monster_grunt_repel',))
def under_moves(t):
    under_rope(t, 'monster_grunt_repel', FED)


@S.test('monster_grunt_hunter_repel above a Cop: the same (Featureful ce06f1a0)', players=1, size=ROOM, doc=DOC,
        covers=('monster_grunt_hunter_repel',))
def under_moves_hunter(t):
    under_rope(t, 'monster_grunt_hunter_repel', HUNTER)


@S.test('monster_grunt_repel above a Cop who waits in a scripted_sequence: he is not asked and stays in it', players=1,
        size=ROOM, doc=DOC, covers=('monster_grunt_repel',))
def under_scripted(t):
    calm(t)
    t.point('monster_barney', targetname='under', at=(0, 60, 0), angles='0 270 0', spawnflags='16')
    t.point('scripted_sequence', targetname='scr', at=(0, 60, 0), angles='0 270 0', m_iszEntity='under',
            m_iszIdle='idle1', m_iszPlay='idle1', m_fMoveTo='4', spawnflags='32', names=('m_iszEntity',))
    t.point('monster_grunt_repel', targetname='rep', at=(0, 60, 264), angles='0 270 0')
    t.wait(0.5)
    t.snap('before', 'under', 'origin', 'state')
    t.fire('rep')
    t.wait(1.0)
    t.snap('after', 'under', 'origin', 'state')
    clean(t)
    t.expect.value('before', 'under', 'state', MONSTERSTATE_SCRIPT)
    t.expect.value('after', 'under', 'state', MONSTERSTATE_SCRIPT)
    t.expect.moved('before', 'after', 'under', delta=(0, 0, 0), tol=2)


@S.test('monster_grunt_repel above a player: he is not moved, and the Fed comes down', players=1, size=ROOM, doc=DOC,
        covers=('monster_grunt_repel',))
def under_player(t):
    t.flags('player1', '+FL_NOTARGET')
    t.teleport('player1', (0, 60, 0))
    t.point('monster_grunt_repel', targetname='rep', at=(0, 60, 264), angles='0 270 0')
    t.wait(1.0)
    t.snap('before', 'player1', 'origin')
    t.mark('go')
    t.fire('rep')
    t.wait(0.8)
    t.snap('after', 'player1', 'origin')
    clean(t)
    t.expect.spawned('@' + FED, count=1, after='go')
    t.expect.moved('before', 'after', 'player1', delta=(0, 0, 0), tol=2)
