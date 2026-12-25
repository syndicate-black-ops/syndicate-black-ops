"""func_tank "m_iClass" without "maxRange" (docs/FEATUREFUL_OPTIONS.md): the enemy search reaches 2048 units
(Featureful 17d74bcd; 512 before). Its own suite: a class tank picks the most hated, then the nearest target in
that box without a sight check, so the monsters of the other tests' rooms would be candidates too."""

from etest import Suite

SUITE = Suite('tank_range', 'func_tank: the enemy search distance of a class tank without a maximum range',
              players=1)
S = SUITE
OPT = 'FEATUREFUL_OPTIONS.md#func_tank-keys-and-gib-scale-batch-8'
TANK_KEYS = dict(angles='0 90 0', yawrate='60', yawrange='60', pitchrate='30', pitchrange='70', barrel='24',
                 firerate='4', yawtolerance='15', pitchtolerance='5', persistence='1', bullet='1', bullet_damage='1')


@S.test('func_tank "m_iClass" 11 without "maxRange": it shoots a zombie 460 units north and 564 above it (beyond '
        'the old 512 search box, inside 2048)', players=1, size=(512, 512, 1024), doc=OPT,
        covers=('func_tank', 'func_tank:1', 'func_tank.m_iClass=11'))
def class_default_range(t):
    # tank (0, -230, 40..72) facing north; the zombie (a Prisoner: the monsters leave it alone) on a thin ledge
    t.brush('func_wall', size=(48, 48, 8), at=(0, 230, 612))
    t.point('monster_zombie', at=(0, 230, 620), targetname='z', angles='0 270 0', spawnflags='16')
    t.brush('func_tank', size=(32, 32, 32), at=(0, -230, 40), origin=True, targetname='tk', spawnflags='0',
            m_iClass='11', **TANK_KEYS)
    t.console('test_round restart')
    t.console('wait_for alive player1 20')
    t.wait(2.5)
    t.kv('player1', 'health', '100000')
    t.kv('player1', 'max_health', '100000')
    t.teleport('player1', (200, -200, 0), yaw=270)
    t.kv('z', 'health', '100000')
    t.kv('z', 'max_health', '100000')
    t.mark('fire')
    t.fire('tk', use='on')     # Active from here (TankActivate)
    t.wait(3.0)
    t.fire('tk', use='off')
    t.expect.damaged('z', attacker='tk', after='fire')
    t.expect.not_damaged('player1', attacker='tk', after='fire')
