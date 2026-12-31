"""Spectator start, Bounty Killer (the co-op side: suite spectator_start). Nobody waits after the loadout there: the
player spawns at once, also before the first bounty round, and the death camera reads the info_intermission points as
it always did."""

from etest import Suite

SUITE = Suite('spectator_start_dm', 'Bounty Killer: info_intermission after the loadout', players=0,
              requires=('SpectatorStart_LoadoutAccepted',))
# The suite's clock runs fast (timescale): the engine's once-a-second check of a player's command time (clockwindow, 0.5 s)
# would now and then drop a test player's commands for a moment, and with them a single button press or a walk.
SUITE.server_args = ('+clockwindow', '1000')
S = SUITE
S.map_prefix = 'dm_'
DOC = 'SPECTATOR.md#spectator-start'
EYE = 28
FAR = (300, 100000)     # at the spawn points, not in this room


@S.test('a joining player sees from the point, and spawns at a spawn point right after the loadout; dead for 6 s, they '
        'watch the living player; then they respawn', doc=DOC, covers=('info_intermission',))
def spawns_at_once(t):
    t.console('mp_forcerespawn 0')
    t.point('info_target', targetname='spot', at=(0, 0, 200))
    p = t._abs((0, 0, 200))
    t.console('test_create info_intermission %g %g %g targetname %s angles "20 90 0"'
              % (p[0], p[1], p[2], t.name('pf')))
    t.wait(0.3)

    def where(label, player):
        t.snap(label, '=' + player, 'origin', 'iuser1', 'iuser2', 'deadflag')
        t.snap(label, 'spot', 'origin')

    def alive(label, player):
        t.expect.distance(label, '=' + player, 'spot', *FAR)
        t.expect.value(label, '=' + player, 'iuser1', 0)
        t.expect.value(label, '=' + player, 'deadflag', 0)

    t.console('test_player add one fresh')
    t.wait(0.5)
    where('menus', 'player1')
    for n in (1, 2):
        if n == 2:
            t.console('test_player add two fresh')
            t.wait(0.5)
        t.console('test_join player%d' % n)
        t.wait(1.0)
        where('join%d' % n, 'player%d' % n)
        alive('join%d' % n, 'player%d' % n)
    t.wait(2.0)
    t.damage('=player2', 5000, 0)       # not the hunted: the round goes on
    t.wait(8.0)                         # the death animation, then the death camera 6 s later
    where('dead', 'player2')
    t.console('mp_forcerespawn 1')
    t.console('test_spawn player2')
    t.console('wait_for alive player2 20')
    t.duration += 20
    t.wait(0.3)
    where('again', 'player2')
    t.expect.distance('menus', '=player1', 'spot', EYE - 1, EYE + 1, flat=False)
    t.expect.value('dead', '=player2', 'iuser2', 1)
    t.expect.distance('dead', '=player2', 'spot', *FAR)
    alive('again', 'player2')


@S.test('a joining player without a loadout asks for free roam and flies from the point; the bounty round goes on without '
        'them; the loadout spawns them at once', doc=DOC, covers=('info_intermission',))
def noload_roams(t):
    t.point('info_target', targetname='spot', at=(0, 0, 200))
    p = t._abs((0, 0, 200))
    t.console('test_create info_intermission %g %g %g targetname %s angles "20 90 0"'
              % (p[0], p[1], p[2], t.name('pg')))
    t.wait(0.3)
    t.console('test_player add three fresh')
    t.wait(0.5)

    def where(label):
        t.snap(label, '=player3', 'origin', 'iuser1', 'iuser2', 'deadflag', 'spawn_mode')
        t.snap(label, 'spot', 'origin')

    where('menus')
    t.cmd('=player3', 'specmode', '3')
    t.wait(0.3)
    where('roam')
    t.walk('=player3', 300, 0, 0.5)
    t.wait(6.0)                         # a bounty round starts every 5 s when there is none
    where('flown')
    t.console('test_join player3')
    t.wait(1.0)
    where('plays')
    t.expect.value('menus', '=player3', 'iuser1', 0)
    t.expect.moved('menus', 'roam', '=player3', delta=(0, 0, EYE), tol=0.5)
    for lab in ('roam', 'flown'):
        t.expect.value(lab, '=player3', 'iuser1', 3)
        t.expect.value(lab, '=player3', 'spawn_mode', 0)
    t.expect.moved('roam', 'flown', '=player3', min_dist=40)
    t.expect.distance('plays', '=player3', 'spot', *FAR)
    t.expect.value('plays', '=player3', 'iuser1', 0)
    t.expect.value('plays', '=player3', 'deadflag', 0)
    t.expect.value('plays', '=player3', 'spawn_mode', 2)
