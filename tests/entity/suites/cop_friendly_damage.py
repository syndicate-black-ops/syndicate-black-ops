"""monster_barney "Ff" (Ignore Friendly Damage; src/dlls/barney.cpp CBarney::TakeDamage), the check of the Feds
(CHGrunt::TakeDamage): with 1 no damage from an attacker its IRelationship calls an ally, every other attacker hurts it.
"""

from etest import Suite

SUITE = Suite('cop_friendly_damage', 'monster_barney: Ignore Friendly Damage')
S = SUITE

DOC = 'docs-site/entity-text/monster_barney.md (Ignore Friendly Damage); src/dlls/barney.cpp CBarney::TakeDamage'
SF_PRISONER = 16
BULLET, CLUB, BLAST = 2, 128, 64


def cop(t, name, x, y, **kv):
    t.point('monster_barney', targetname=name, at=(x, y, 0), angles='0 270 0', spawnflags=str(SF_PRISONER), **kv)


@S.test('"Ff" 1: a hit from a Cop, a Fed and a turret takes nothing, bullet, blow or blast; a zombie and a player hurt '
        'it; "Ff" 0 and no key: a Cop hurts it too', players=1, doc=DOC,
        covers=('monster_barney.ff=0', 'monster_barney.ff=1'))
def sides(t):
    cop(t, 'ff', -100, 100, Ff='1')
    cop(t, 'no', 0, 100, Ff='0')
    cop(t, 'none', 100, 100)
    cop(t, 'ally', 0, -100)
    t.point('monster_human_grunt', targetname='fed', at=(100, -100, 0), spawnflags=str(SF_PRISONER))
    t.point('monster_sentry', targetname='tur', at=(200, -100, 0))
    t.point('monster_zombie', targetname='zom', at=(-100, -100, 0), spawnflags=str(SF_PRISONER))
    t.point('trigger_relay', targetname='rm', killtarget='fed')
    t.flags('player1', '+FL_NOTARGET')
    t.wait(0.5)
    for n in ('ff', 'no', 'none'):
        t.kv(n, 'health', '100')
    for who in ('ally', 'fed', 'tur'):
        for kind in (BULLET, CLUB, BLAST):
            t.damage('ff', 10, kind, who)
    t.wait(0.1)
    t.snap('allies', 'ff', 'health')
    t.damage('ff', 10, CLUB, 'zom')
    t.wait(0.1)
    t.snap('zombie', 'ff', 'health')
    t.damage('ff', 10, BULLET, 'player1')
    t.wait(0.1)
    t.snap('player', 'ff', 'health')
    for n in ('no', 'none'):
        t.damage(n, 10, BULLET, 'ally')
        t.wait(0.1)
        t.snap('allies', n, 'health')
    t.fire('rm')
    t.flags('player1', '-FL_NOTARGET')
    t.expect.value('allies', 'ff', 'health', 100)
    t.expect.value('zombie', 'ff', 'health', 90)
    t.expect.value('player', 'ff', 'health', 80)
    for n in ('no', 'none'):
        t.expect.value('allies', n, 'health', 90)


@S.test('monstermaker "Ff" 1: the Cop it makes takes nothing from a Cop; without the key it does', players=1, doc=DOC,
        covers=('monstermaker.ff=1',))
def made(t):
    t.flags('player1', '+FL_NOTARGET')
    for n, y, kv in (('a', 100, {'Ff': '1'}), ('b', -100, {})):
        t.point('monstermaker', targetname='mk' + n, at=(-100, y, 0), angles='0 270 0', monstertype='monster_barney',
                monstercount='1', netname='kid' + n, names=('netname',), **kv)
    cop(t, 'ally', 150, 0)
    t.fire('mka')
    t.fire('mkb')
    t.wait(0.5)
    for n in 'ab':
        t.kv('kid' + n, 'health', '100')
        t.damage('kid' + n, 10, BULLET, 'ally')
        t.wait(0.1)
        t.snap('end', 'kid' + n, 'health')
    t.flags('player1', '-FL_NOTARGET')
    t.expect.value('end', 'kida', 'health', 100)
    t.expect.value('end', 'kidb', 'health', 90)
