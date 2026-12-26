"""Entity numbers the clients are never sent (suite entity_numbers) on a server with 32 slots and 24 players: the
server's table is bigger there (15 entities more for each slot), the limit of 2048 is the same."""

from etest import Suite

SUITE = Suite('entity_numbers_32', '32 slots, 24 players: no monster with an entity number of 2048 or more', players=24,
              requires=('UTIL_RoomForSentEntity',))
SUITE.server_args = ('+maxplayers', '32')     # the lobby holds the spawn points of about 25 players
S = SUITE
DOC = 'FEATUREFUL_OPTIONS.md'


@S.test('24 players, ten makers and no room: no monster; ten numbers free: ten monsters, all below 2048', players=24,
        size=(512, 512, 256), doc=DOC, covers=('monstermaker',))
def many(t):
    for p in range(1, 25):
        t.flags('player%d' % p, '+FL_NOTARGET')
        t.flags('player%d' % p, '+FL_GODMODE')
    for i in range(10):
        t.point('monstermaker', targetname='mk%d' % i, at=(-180 + 90 * (i % 5), 60 + 100 * (i // 5), 0),
                angles='0 0 0', names=('netname',), monstertype='monster_scientist', monstercount='1',
                m_imaxlivechildren='1', delay='0.5', netname='kid')
    t.wait(0.5)
    t.console('test_fill -1')
    t.wait(0.7)
    t.console('test_fill -1')   # numbers freed just before the first
    t.wait(0.1)
    t.mark('on')
    for i in range(10):
        t.fire('mk%d' % i, use='on')
    t.wait(3.0)
    t.mark('room')
    t.console('test_fill free 10')
    t.wait(2.0)
    t.console('test_fill free 5000')
    t.wait(0.7)
    t.expect.no_console('test_fill WRONG')
    t.expect.spawned('@monster_scientist', count=10, after='on')
    t.expect.spawned('@monster_scientist', count=10, after='room', index=(33, 2047))
