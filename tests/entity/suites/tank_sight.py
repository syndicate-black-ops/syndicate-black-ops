"""func_tank "m_iClass": the enemy choice prefers what the tank sees (Featureful f59d4bed, CFuncTank::BestVisibleEnemy;
docs/FEATUREFUL_OPTIONS.md). Its own suite: the class search has no wall limit, so the monsters of other tests' rooms
would be candidates too."""

from etest import Suite

SUITE = Suite('tank_sight', 'func_tank: a class tank takes an enemy it sees over a hidden one', players=1)
S = SUITE
OPT = 'FEATUREFUL_OPTIONS.md#func_tank-keys-and-gib-scale-batch-8'
TANK_KEYS = dict(angles='0 90 0', yawrate='60', yawrange='60', pitchrate='30', pitchrange='30', barrel='24',
                 firerate='4', yawtolerance='15', pitchtolerance='5', persistence='1', bullet='1', bullet_damage='1',
                 maxRange='1000')


def shoots_seen(t, order, maxrange, **hidden):
    # the search goes by entity index: `order` is the order the tank meets the two in. The wall (-160..-40, 0..16,
    # 0..128) stands on the line from the tank (0, -120, 56) to the hidden one. `hidden`: more keys of the hidden one
    for name in order:
        t.point('monster_zombie', at={'hidden': (-100, 60, 0), 'seen': (100, 200, 0)}[name], targetname=name,
                angles='0 270 0', spawnflags='16', **(hidden if name == 'hidden' else {}))
    t.brush('func_wall', size=(120, 16, 128), at=(-100, 8, 0))
    t.brush('func_tank', size=(32, 32, 32), at=(0, -120, 40), origin=True, targetname='tk', spawnflags='0',
            m_iClass='11', **dict(TANK_KEYS, maxRange=maxrange))
    t.console('test_round restart')
    t.console('wait_for alive player1 20')
    t.wait(2.5)
    t.kv('player1', 'health', '100000')
    t.kv('player1', 'max_health', '100000')
    t.teleport('player1', (200, -200, 0), yaw=270)
    for name in ('hidden', 'seen'):
        t.kv(name, 'health', '100000')
        t.kv(name, 'max_health', '100000')
    t.mark('fire')
    t.fire('tk', use='on')     # Active from here (TankActivate)
    t.wait(3.0)
    t.fire('tk', use='off')
    t.expect.damaged('seen', attacker='tk', after='fire')
    t.expect.not_damaged('hidden', attacker='tk', after='fire')


@S.test('func_tank "m_iClass" 11: a zombie behind a wall 206 units away and one in view 340 units away: it shoots '
        'the one in view, never the hidden one (before: the nearest, behind the wall, and no shot)', players=1,
        covers=('func_tank', 'func_tank:1', 'func_tank.m_iClass=11'))
def class_prefers_visible(t):
    shoots_seen(t, ('hidden', 'seen'), '1000')


@S.test('func_tank "m_iClass" 11: the same two, the search meets the one in view first: the nearer hidden one after '
        'it does not take its place (before: it did, and no shot)', players=1, covers=('func_tank.m_iClass=11',))
def class_keeps_visible(t):
    # Maximum range 450: not to the zombies of the room beside this one
    shoots_seen(t, ('seen', 'hidden'), '450')


@S.test('func_tank "m_iClass" 11: the hidden one is hated (an insect), the one in view only disliked, the search meets '
        'the hidden one first: it shoots the one in view', players=1, covers=('func_tank.m_iClass=11',))
def class_visible_before_hated(t):
    shoots_seen(t, ('hidden', 'seen'), '450', classify='10')


@S.test('func_tank "m_iClass" 11: the same two, the search meets the one in view first: the more hated hidden one '
        'after it does not take its place (before: it did, and no shot)', players=1, covers=('func_tank.m_iClass=11',))
def class_visible_kept_before_hated(t):
    shoots_seen(t, ('seen', 'hidden'), '450', classify='10')
