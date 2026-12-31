"""Spectator start, Battle Royale (the co-op side: suite spectator_start). The go menu is Battle Royale's loadout menu:
until the map's first round starts, a player who pressed go keeps the camera where it is while the round still waits
for somebody else; later they wait where they always did. A player alone on the map is spawned right away and runs
around until a second player presses go, so somebody can be alive before round 1. The players are added by the tests
(test_round and test_join are co-op only) and answer the go menu themselves. The order counts: the tests before
first_round run before round 1 of the map."""

from etest import Suite

SUITE = Suite('spectator_start_br', 'Battle Royale: info_intermission after the go menu', players=0,
              requires=('SpectatorStart_LoadoutAccepted',))
# The suite's clock runs fast (timescale): the engine's once-a-second check of a player's command time (clockwindow, 0.5 s)
# would now and then drop a test player's commands for a moment, and with them a single button press or a walk.
SUITE.server_args = ('+clockwindow', '1000')
S = SUITE
S.map_prefix = 'br_'
DOC = 'SPECTATOR.md#spectator-start'
OBS_CHASE_LOCKED, OBS_ROAMING = 1, 3
EYE = 28
FAR = (300, 100000)     # at the spawn points, not in this room


def point(t):
    t.point('info_target', targetname='spot', at=(0, 0, 200))
    p = t._abs((0, 0, 200))
    t.console('test_create info_intermission %g %g %g targetname %s angles "20 90 0"'
              % (p[0], p[1], p[2], t.name('pf')))
    t.point('trigger_relay', targetname='rm', killtarget='pf')
    t.wait(0.3)


def add(t, *names):
    for n in names:
        t.console('test_player add %s fresh' % n)
        t.wait(0.3)


def end(t, *players):
    t.fire('rm')
    for p in players:
        t.console('test_player remove %s' % p)
        t.wait(0.3)


def go(t, player):
    t.cmd('=' + player, 'menuselect', '1')


def where(t, label, *players):
    for p in players:
        t.snap(label, '=' + p, 'origin', 'v_angle', 'iuser1', 'iuser2', 'deadflag')
    t.snap(label, 'spot', 'origin')


def alive(t, *players):
    for p in players:
        t.console('wait_for alive %s 25' % p)
    t.duration += 25
    t.wait(0.3)


def alive_at_a_spawn_point(t, label, *players):
    for p in players:
        t.expect.distance(label, '=' + p, 'spot', *FAR)
        t.expect.value(label, '=' + p, 'iuser1', 0)
        t.expect.value(label, '=' + p, 'deadflag', 0)


@S.test('before round 1, no info_intermission on the map: who pressed go waits at a spawn point, as before', doc=DOC)
def go_no_point(t):
    t.point('info_target', targetname='spot', at=(0, 0, 200))
    add(t, 'br1', 'br2')
    go(t, 'player1')
    t.wait(1.0)
    where(t, 'wait', 'player1')
    t.expect.distance('wait', '=player1', 'spot', *FAR)
    t.expect.value('wait', '=player1', 'iuser1', OBS_ROAMING)
    for p in ('player1', 'player2'):
        t.console('test_player remove %s' % p)
        t.wait(0.3)


@S.test('before round 1: who pressed go keeps the point and the view of the menus while the other player is at the go '
        'menu', doc=DOC, covers=('info_intermission',))
def go_at_the_point(t):
    point(t)
    add(t, 'br1', 'br2')
    where(t, 'menus', 'player1')
    go(t, 'player1')
    t.wait(1.0)
    where(t, 'wait', 'player1')
    t.expect.distance('menus', '=player1', 'spot', EYE - 1, EYE + 1, flat=False)
    t.expect.distance('wait', '=player1', 'spot', 0, 1, flat=False)
    t.expect.moved('menus', 'wait', '=player1', delta=(0, 0, EYE), tol=0.5)
    t.expect.value('wait', '=player1', 'iuser1', OBS_ROAMING)
    t.expect.value('wait', '=player1', 'v_angle', [20, 90, 0], tol=0.5)
    end(t, 'player1', 'player2')


@S.test('before round 1: a player at the go menu asks for free roam and flies from the point; go joins as from the menu',
        doc=DOC, covers=('info_intermission',))
def noload_roams(t):
    point(t)
    add(t, 'br1', 'br2')
    where(t, 'menus', 'player1')
    t.cmd('=player1', 'specmode', '3')
    t.wait(0.3)
    where(t, 'roam', 'player1')
    t.walk('=player1', 300, 0, 0.5)
    where(t, 'flown', 'player1')
    go(t, 'player1')
    t.wait(1.0)
    where(t, 'wait', 'player1')
    t.expect.moved('menus', 'roam', '=player1', delta=(0, 0, EYE), tol=0.5)
    t.expect.value('roam', '=player1', 'iuser1', OBS_ROAMING)
    t.expect.moved('roam', 'flown', '=player1', min_dist=40)
    t.expect.moved('flown', 'wait', '=player1', delta=(0, 0, 0), tol=1.0)
    t.expect.value('wait', '=player1', 'iuser1', OBS_ROAMING)
    end(t, 'player1', 'player2')


@S.test('before round 1, a player alone presses go: alive at a spawn point right away, as before. Two more join and '
        'look from spawn points; the first of them to press go keeps that camera; round 1: everybody alive on spawn '
        'points', doc=DOC, covers=('info_intermission',))
def first_round(t):
    point(t)
    t.wait(11.0)    # the round's own 10 s check
    add(t, 'br1')
    go(t, 'player1')
    t.wait(1.0)
    where(t, 'alone', 'player1')
    add(t, 'br2', 'br3')
    where(t, 'menus', 'player2')
    go(t, 'player2')
    t.wait(1.0)
    where(t, 'wait', 'player1', 'player2')
    go(t, 'player3')
    t.wait(1.0)
    alive(t, 'player1', 'player2', 'player3')
    where(t, 'round', 'player1', 'player2', 'player3')
    alive_at_a_spawn_point(t, 'alone', 'player1')
    t.expect.distance('menus', '=player2', 'spot', *FAR)
    t.expect.value('menus', '=player2', 'iuser1', 0)
    t.expect.moved('menus', 'wait', '=player2', delta=(0, 0, EYE), tol=0.5)
    t.expect.value('wait', '=player2', 'iuser1', OBS_ROAMING)
    alive_at_a_spawn_point(t, 'wait', 'player1')
    alive_at_a_spawn_point(t, 'round', 'player1', 'player2', 'player3')
    # a player who joins the running round follows somebody after go
    add(t, 'br4')
    go(t, 'player4')
    t.wait(1.0)
    where(t, 'late', 'player4')
    t.expect.distance('late', '=player4', 'spot', *FAR)
    t.expect.value('late', '=player4', 'iuser1', OBS_CHASE_LOCKED)
    t.expect.value('late', '=player4', 'iuser2', 0, op='>')
    end(t, 'player1', 'player2', 'player3', 'player4')


@S.test('after round 1, nobody alive: a joining player sees the point from the go menu and waits at a spawn point '
        'after it, as before', doc=DOC, covers=('info_intermission',))
def go_later(t):
    point(t)
    t.wait(11.0)    # the pause after the last test's round (10 s: its players left)
    add(t, 'br1', 'br2')
    where(t, 'menus', 'player1')
    go(t, 'player1')
    t.wait(1.0)
    where(t, 'wait', 'player1')
    t.expect.distance('menus', '=player1', 'spot', EYE - 1, EYE + 1, flat=False)
    t.expect.distance('wait', '=player1', 'spot', *FAR)
    t.expect.value('wait', '=player1', 'iuser1', OBS_ROAMING)
    end(t, 'player1', 'player2')


@S.test('two players play a round while a third without go flies in free roam: the round started without them '
        '(mp_loadouttime), they stay out of it, and the next round after their go has them in the game',
        doc='ROUNDS.md', covers=('info_intermission',))
def noload_round(t):
    point(t)
    t.wait(11.0)    # the pause after the last test's round
    add(t, 'br1', 'br2', 'br3')
    t.cmd('=player3', 'specmode', '3')
    t.wait(0.3)
    go(t, 'player1')
    go(t, 'player2')
    t.wait(1.0)
    where(t, 'waits', 'player1', 'player3')
    t.console('mp_loadouttime 1')
    alive(t, 'player1', 'player2')
    t.console('mp_loadouttime 45')
    where(t, 'round', 'player1', 'player2', 'player3')
    t.walk('=player3', 300, 0, 0.5)
    where(t, 'flown', 'player3')
    go(t, 'player3')
    t.wait(1.0)
    where(t, 'picked', 'player3')
    t.wait(2.0)     # past the 2 s spawn protection
    t.damage('=player2', 5000, 0)
    t.console('wait_for alive player3 25')
    t.duration += 25
    t.wait(0.3)
    where(t, 'next', 'player3')
    t.expect.value('waits', '=player1', 'iuser1', OBS_ROAMING)
    alive_at_a_spawn_point(t, 'round', 'player1', 'player2')
    for lab in ('waits', 'round', 'flown'):
        t.expect.value(lab, '=player3', 'iuser1', OBS_ROAMING)
    t.expect.moved('round', 'flown', '=player3', min_dist=40)
    t.expect.value('picked', '=player3', 'iuser2', 0, op='>')
    alive_at_a_spawn_point(t, 'next', 'player3')
    end(t, 'player1', 'player2', 'player3')
