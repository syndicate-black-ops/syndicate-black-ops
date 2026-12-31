"""Spectator start (docs/SPECTATOR.md "Spectator start"): with nobody to watch, a joining player and a player who
starts spectating from the menus start at one of the map's info_intermission points, picked at random, looking at
its target or along its angles. With a player to watch, or on a map without a point, the start stays as it was.
Until the map's first round starts, a player who accepts the loadout keeps the camera where it is; later they wait
where they always did. Battle Royale and Bounty Killer: suites spectator_start_br and spectator_start_dm.
Its own suite: the points are global to the map, so each test makes its own (test_create) and removes them and its
players at its end. The order counts: the tests before first_round run before round 1 of the map, which nothing can
bring back, the others after it; the last test ends the mission."""

from etest import Suite

SUITE = Suite('spectator_start', 'Spectator start: info_intermission points', players=0,
              requires=('SpectatorStart_LoadoutAccepted',))
# The suite's clock runs fast (timescale): the engine's once-a-second check of a player's command time (clockwindow, 0.5 s)
# would now and then drop a test player's commands for a moment, and with them a single button press or a walk.
SUITE.server_args = ('+clockwindow', '1000')
S = SUITE
DOC = 'SPECTATOR.md#spectator-start'
OBS_CHASE_LOCKED, OBS_ROAMING = 1, 3
OBS_MAP_FREE = 5
EYE = 28    # VEC_VIEW: a waiting player's view is origin + view_ofs
FL_FROZEN, FL_PROXY = 4096, 1 << 20
MOVETYPE_WALK = 3
OBSERVES, IN_PLAY = 1, 2            # m_iSpawnMode
DEAD_OPS, NO_LOADOUT, SPECTATORS = 2, 3, 5     # the scoreboard's categories (ScoreInfo team)
RC28, K444 = 1 << 12, 1 << 13       # pev->weapons bits (weapons.h)
FAR = (300, 100000)                 # in the lobby (the spawn points), not in this room


def view_after_join(t, label):
    """The joiner's view angles right after its HUD init (InitHUD runs in its first move, the frame after test_player
    add). A test player's next move sets v_angle from its own command again: the engine's svc_setangle (fixangle),
    which turns a real client's view, never reaches a fake client."""
    t.wait_frames(1)
    t.snap(label, '=player1', 'v_angle')


def make_point(t, name, at, **keys):
    """An info_intermission made during the test (test_create), at `at` relative to the room's floor center, with a
    local targetname."""
    p = t._abs(at)
    words = ['test_create', 'info_intermission', '%g' % p[0], '%g' % p[1], '%g' % p[2], 'targetname', t.name(name)]
    for k, v in keys.items():
        words += [k, '"%s"' % v]
    t.console(' '.join(words))


def remove_points(t, *names):
    t.point('trigger_relay', targetname='rm', killtarget=names[0])
    for i, n in enumerate(names[1:]):
        t.point('trigger_relay', targetname='rm%d' % i, killtarget=n)
    t.fire('rm')
    for i in range(len(names) - 1):
        t.fire('rm%d' % i)


@S.test('no info_intermission on the map: a joining player starts at a spawn point, as before', doc=DOC)
def no_point(t):
    t.point('info_target', targetname='mid', at=(0, 0, 100))
    t.console('test_player add late')
    t.wait(1.0)
    t.snap('s', '=player1', 'origin')
    t.snap('s', 'mid', 'origin')
    t.expect.distance('s', '=player1', 'mid', 400, 100000)     # in the lobby, not in this room
    t.console('test_player remove player1')
    t.wait(0.3)


@S.test('nobody to watch, one point with a target: the joiner\'s eyes on it, looking at the target (45 down); '
        '"spectate" from the menus: a roaming observer at the point', doc=DOC,
        covers=('info_intermission', 'info_intermission.target'))
def point_target(t):
    # the target 128 east and 128 below the point: yaw 0, pitch 45 down
    t.point('info_target', targetname='look', at=(0, 0, 72))
    t.point('info_target', targetname='spot', at=(-128, 0, 200))
    make_point(t, 'pa', (-128, 0, 200), target=t.name('look'))
    t.wait(0.3)
    t.console('test_player add late')
    view_after_join(t, 'first')
    t.wait(1.0)
    t.snap('join', '=player1', 'origin', 'iuser1')
    t.snap('join', 'spot', 'origin')
    t.cmd('=player1', 'spectate')
    t.snap('spec0', '=player1', 'v_angle')          # set by StartSpectating, before the next move (view_after_join)
    t.wait(0.5)
    t.snap('spec', '=player1', 'origin', 'iuser1', 'iuser2')
    t.snap('spec', 'spot', 'origin')
    t.expect.value('first', '=player1', 'v_angle', [45, 0, 0], tol=0.5)
    t.expect.distance('join', '=player1', 'spot', 0, 1)                       # straight under it, 1 s later
    t.expect.distance('join', '=player1', 'spot', EYE - 1, EYE + 1, flat=False)  # the eyes on it
    t.expect.value('join', '=player1', 'iuser1', 0)                          # still waiting in the menus
    t.expect.distance('spec', '=player1', 'spot', 0, 1, flat=False)
    t.expect.value('spec', '=player1', 'iuser1', OBS_ROAMING)                # nobody to watch
    t.expect.value('spec', '=player1', 'iuser2', 0)
    t.expect.value('spec0', '=player1', 'v_angle', [45, 0, 0], tol=0.5)
    t.cmd('=player1', 'spectate')
    t.console('test_player remove player1')
    remove_points(t, 'pa')
    t.wait(0.3)


@S.test('nobody to watch, one point without a target: the view along its angles (20 225 0)', doc=DOC,
        covers=('info_intermission', 'info_intermission.angles'))
def point_angles(t):
    t.point('info_target', targetname='spot', at=(100, 100, 180))
    make_point(t, 'pb', (100, 100, 180), angles='20 225 0')
    t.wait(0.3)
    t.console('test_player add late')
    view_after_join(t, 'first')
    t.wait(1.0)
    t.snap('join', '=player1', 'origin')
    t.snap('join', 'spot', 'origin')
    t.expect.value('first', '=player1', 'v_angle', [20, 225, 0], tol=0.5)
    t.expect.distance('join', '=player1', 'spot', EYE - 1, EYE + 1, flat=False)
    t.expect.distance('join', '=player1', 'spot', 0, 1)
    t.console('test_player remove player1')
    remove_points(t, 'pb')
    t.wait(0.3)


@S.test('two points: each start picks one at random (six joins: both are used)', doc=DOC,
        covers=('info_intermission', 'info_intermission.angles'))
def random_pick(t):
    # both points 150 from "mid", at the same height: a joiner is 150 from mid either way
    t.point('info_target', targetname='mid', at=(0, 0, 150))
    t.point('info_target', targetname='west', at=(-150, 0, 150))
    t.point('info_target', targetname='east', at=(150, 0, 150))
    make_point(t, 'pw', (-150, 0, 150), angles='0 0 0')
    make_point(t, 'pe', (150, 0, 150), angles='0 180 0')
    t.wait(0.3)
    labels = []
    for k in range(6):
        t.console('test_player add late')
        t.wait(0.8)
        lab = 'j%d' % k
        labels.append(lab)
        t.snap(lab, '=player1', 'origin')
        t.snap(lab, 'mid', 'origin')
        t.expect.distance(lab, '=player1', 'mid', 149, 151)
        t.console('test_player remove player1')
        t.wait(0.3)
    # both points used: the eyes on the west one, and on the east one
    w, e = t._abs((-150, 0, 150)), t._abs((150, 0, 150))
    t.expect.value_any(labels, '=player1', 'origin', [[w[0], w[1], w[2] - EYE]])
    t.expect.value_any(labels, '=player1', 'origin', [[e[0], e[1], e[2] - EYE]])
    remove_points(t, 'pw', 'pe')
    t.wait(0.3)


# ---- the loadout accepted before round 1 ----------------------------------------------------------------------------

def leave(t, *players):
    """All of them leave; as HLTV proxies first, which no round waits for or counts: a ready player who is the only one
    left would start a round."""
    for p in players:
        t.flags('=' + p, '+%d' % FL_PROXY)
    for p in players:
        t.console('test_player remove %s' % p)
        t.wait(0.3)


def joiner(t, name):
    """A player joins and stays in the menus. The round looks for ready players now, finds none and looks again 20 s
    later, so round 1 doesn't start in the middle of a test."""
    t.console('test_player add %s fresh' % name)
    t.wait(0.5)
    t.console('test_round start')
    t.wait(0.3)


def confirm(t, label, player='player1', spot='spot'):
    """The loadout menu's "Go !" (test_join), then where the player waits; `label`0: right after it, `label`: 0.5 s
    later."""
    t.console('test_join %s' % player)
    t.wait_frames(3)
    t.snap(label + '0', '=' + player, 'origin', 'v_angle')
    t.wait(0.5)
    where(t, label, player, spot)


def where(t, label, player='player1', spot='spot'):
    t.snap(label, '=' + player, 'origin', 'v_angle', 'iuser1', 'iuser2', 'flags', 'health', 'deadflag', 'spawn_mode')
    t.snap(label, spot, 'origin')


def keys(t, label, player, button):
    t.move('=' + player, 0, 0, 3, button)
    t.wait(0.4)
    where(t, label, player)


def round_start(t, *players):
    """The waiting round starts now; its players are alive on spawn points."""
    t.console('test_round start')
    for p in players:
        t.console('wait_for alive %s 25' % p)
    t.duration += 25
    t.wait(0.3)


def in_the_menus_at(t, label, player='player1', spot='spot'):
    t.expect.distance(label, '=' + player, spot, EYE - 1, EYE + 1, flat=False)      # the eyes on the point
    t.expect.value(label, '=' + player, 'iuser1', 0)


def waits_at(t, label, player='player1', spot='spot'):
    t.expect.distance(label, '=' + player, spot, 0, 1, flat=False)
    t.expect.value(label, '=' + player, 'iuser1', OBS_ROAMING)
    t.expect.value(label, '=' + player, 'iuser2', 0)
    t.expect.value(label, '=' + player, 'spawn_mode', OBSERVES)
    t.expect.value(label, '=' + player, 'flags', FL_FROZEN, op='!&')


def camera_stays(t, menus, label, player='player1'):
    """The eyes stay where they were in the menus: at standing height there (a player without health has the dead view
    height in view_ofs, which the client doesn't draw), at the origin for an observer. `label`0 can still be a frame
    before the accepted loadout counts (the player's next move), so only its place is checked."""
    t.expect.moved(menus, label + '0', '=' + player, delta=(0, 0, 0), tol=0.5, flat=True)
    t.expect.moved(menus, label, '=' + player, delta=(0, 0, EYE), tol=0.5)


def alive_at_a_spawn_point(t, label, player='player1', spot='spot'):
    t.expect.distance(label, '=' + player, spot, *FAR)
    t.expect.value(label, '=' + player, 'iuser1', 0)
    t.expect.value(label, '=' + player, 'deadflag', 0)
    t.expect.value(label, '=' + player, 'health', 1, op='>')


@S.test('before round 1, no info_intermission on the map: a player who accepts the loadout waits at a spawn point, as '
        'before', doc=DOC)
def accept_no_point(t):
    t.point('info_target', targetname='spot', at=(0, 0, 200))
    joiner(t, 'one')
    where(t, 'menus')
    confirm(t, 'wait')
    t.expect.distance('menus', '=player1', 'spot', *FAR)
    t.expect.distance('wait', '=player1', 'spot', *FAR)
    t.expect.value('wait', '=player1', 'iuser1', OBS_ROAMING)
    leave(t, 'player1')


def _accept(t, player='one', **more):
    t.point('info_target', targetname='look', at=(0, 0, 72))
    t.point('info_target', targetname='spot', at=(-128, 0, 200))
    make_point(t, 'pa', (-128, 0, 200), target=t.name('look'), **more)
    t.wait(0.3)
    joiner(t, player)
    where(t, 'menus')
    confirm(t, 'wait')
    in_the_menus_at(t, 'menus')
    waits_at(t, 'wait')
    camera_stays(t, 'menus', 'wait')
    for lab in ('menus', 'wait0', 'wait'):
        t.expect.value(lab, '=player1', 'v_angle', [45, 0, 0], tol=0.5)


@S.test('before round 1, a point with a target: a player who accepts the loadout keeps the camera and the view of the '
        'menus. The spectator keys find nobody and move nothing; they can fly off, and a loadout accepted again keeps '
        'the camera where it is then', doc=DOC, covers=('info_intermission', 'info_intermission.target'))
def accept_target(t):
    _accept(t)
    keys(t, 'next', 'player1', '+attack')
    keys(t, 'previous', 'player1', '+attack2')
    keys(t, 'overview', 'player1', '+jump')
    keys(t, 'back', 'player1', '+jump')
    t.walk('=player1', 300, 0, 0.7)
    where(t, 'flown')
    t.look('=player1', 10, 60)
    confirm(t, 'again')
    waits_at(t, 'next')
    waits_at(t, 'previous')
    t.expect.value('overview', '=player1', 'iuser1', OBS_MAP_FREE)
    waits_at(t, 'back')
    t.expect.distance('flown', '=player1', 'spot', 20, 1000, flat=False)
    for lab in ('again0', 'again'):
        t.expect.moved('flown', lab, '=player1', delta=(0, 0, 0), tol=0.5)
        t.expect.value(lab, '=player1', 'v_angle', [10, 60, 0], tol=0.5)
    t.expect.value('again', '=player1', 'iuser1', OBS_ROAMING)
    t.expect.value('again', '=player1', 'spawn_mode', OBSERVES)
    remove_points(t, 'pa')
    leave(t, 'player1')


@S.test('before round 1, a point with a spawnflag set (maps from other games): the same as without', doc=DOC,
        covers=('info_intermission',))
def accept_spawnflags(t):
    _accept(t, spawnflags='1')
    remove_points(t, 'pa')
    leave(t, 'player1')


@S.test('before round 1, a bot: the same as a player', doc=DOC, covers=('info_intermission',))
def accept_bot(t):
    _accept(t, player='one bot')
    remove_points(t, 'pa')
    leave(t, 'player1')


@S.test('before round 1, a loadout accepted in the overview keeps the overview', doc=DOC,
        covers=('info_intermission',))
def accept_overview(t):
    _accept(t)
    keys(t, 'overview', 'player1', '+jump')
    confirm(t, 'again')
    t.expect.value('overview', '=player1', 'iuser1', OBS_MAP_FREE)
    t.expect.value('again', '=player1', 'iuser1', OBS_MAP_FREE)
    t.expect.moved('overview', 'again', '=player1', delta=(0, 0, 0), tol=0.5)
    remove_points(t, 'pa')
    leave(t, 'player1')


@S.test('before round 1, two points: each player who accepts the loadout keeps their own point, also when it is '
        'accepted again (eight players: both points are used)', doc=DOC, covers=('info_intermission',))
def accept_own_point(t):
    t.point('info_target', targetname='mid', at=(0, 0, 150))
    make_point(t, 'pw', (-150, 0, 150), angles='0 0 0')
    make_point(t, 'pe', (150, 0, 150), angles='0 180 0')
    t.wait(0.3)
    labels = []
    for k in range(4):
        # two at a time: the second is still in the menus while the first waits
        joiner(t, 'a')
        joiner(t, 'b')
        for p in ('player1', 'player2'):
            where(t, 'm%d' % k, p, 'mid')
        for p in ('player1', 'player2'):
            confirm(t, 'w%d%s' % (k, p[-1]), p, 'mid')
        where(t, 'm%db' % k, 'player2', 'mid')
        confirm(t, 'x%d' % k, spot='mid')
        for p in ('player1', 'player2'):
            lab = 'w%d%s' % (k, p[-1])
            camera_stays(t, 'm%d' % k, lab, p)
            t.expect.distance(lab, '=' + p, 'mid', 149, 151)
            t.expect.value(lab, '=' + p, 'iuser1', OBS_ROAMING)
        t.expect.moved('w%d1' % k, 'x%d' % k, '=player1', delta=(0, 0, 0), tol=0.5)
        t.expect.moved('w%d2' % k, 'm%db' % k, '=player2', delta=(0, 0, 0), tol=0.5)
        labels.append('w%d1' % k)
        labels.append('w%d2' % k)
        leave(t, 'player1', 'player2')
    w, e = t._abs((-150, 0, 150)), t._abs((150, 0, 150))
    for spot in (w, e):
        t.expect.value_any(labels, '=player1', 'origin', [[spot[0], spot[1], spot[2]]])
    remove_points(t, 'pw', 'pe')
    t.wait(0.3)


@S.test('before round 1, a plugin has put a player in the game: a player who joined before that keeps the point, one '
        'who joins now looks from a spawn point; both keep that camera when they accept the loadout, and can follow '
        'the living player with the spectator keys, also through a loadout accepted again', doc=DOC,
        covers=('info_intermission',))
def accept_somebody_alive(t):
    t.point('info_target', targetname='spot', at=(0, 0, 200))
    make_point(t, 'pc', (0, 0, 200), angles='0 90 0')
    t.wait(0.3)
    joiner(t, 'plays')
    joiner(t, 'early')
    where(t, 'menus', 'player2')
    t.console('test_join player1')
    t.wait(0.3)
    t.console('test_spawn player1 in_play')
    t.wait(0.3)
    where(t, 'plays')
    joiner(t, 'late')
    where(t, 'late_menus', 'player3')
    confirm(t, 'early', 'player2')
    confirm(t, 'late', 'player3')
    keys(t, 'follows', 'player3', '+jump')      # roaming, overview, overview of a player
    keys(t, 'follows', 'player3', '+jump')
    keys(t, 'follows', 'player3', '+jump')      # the locked chase
    where(t, 'chase', 'player3')
    confirm(t, 'chase_again', 'player3')
    where(t, 'still_plays')
    alive_at_a_spawn_point(t, 'plays')
    in_the_menus_at(t, 'menus', 'player2')
    waits_at(t, 'early', 'player2')
    camera_stays(t, 'menus', 'early', 'player2')
    t.expect.distance('late_menus', '=player3', 'spot', *FAR)
    t.expect.value('late_menus', '=player3', 'iuser1', 0)
    camera_stays(t, 'late_menus', 'late', 'player3')
    t.expect.value('late', '=player3', 'iuser1', OBS_ROAMING)
    for lab in ('chase', 'chase_again'):
        t.expect.value(lab, '=player3', 'iuser1', OBS_CHASE_LOCKED)
        t.expect.value(lab, '=player3', 'iuser2', 1)
    alive_at_a_spawn_point(t, 'still_plays')
    remove_points(t, 'pc')
    leave(t, 'player3', 'player2', 'player1')


@S.test('before round 1, spectator mode on and off leaves the camera where it is, after the loadout and when "Go !" '
        'itself leaves spectator mode; a player who leaves it without a loadout and then accepts one stays there too',
        doc=DOC, covers=('info_intermission',))
def accept_spectate(t):
    t.point('info_target', targetname='spot', at=(-150, 0, 200))
    make_point(t, 'pf', (-150, 0, 200), angles='0 0 0')
    t.wait(0.3)
    joiner(t, 'one')
    confirm(t, 'wait')
    t.teleport('=player1', (150, 100, 60))
    t.wait(0.3)
    where(t, 'away')
    t.cmd('=player1', 'spectate')
    t.wait(0.5)
    where(t, 'on')
    t.wait(3.0)                         # the toggle's own delay
    t.cmd('=player1', 'spectate')
    t.wait(0.5)
    where(t, 'off')
    leave(t, 'player1')
    for n, off in (('go', False), ('menu', True)):
        joiner(t, n)
        t.cmd('=player1', 'spectate')   # from the menus: at the point
        t.wait(0.5)
        where(t, n + '_on')
        t.teleport('=player1', (150, 100, 60))
        t.wait(3.2)
        where(t, n + '_away')
        if off:
            t.cmd('=player1', 'spectate')   # off: the team menu opens
            t.wait(0.3)
        confirm(t, n)
        leave(t, 'player1')
        t.expect.distance(n + '_on', '=player1', 'spot', 0, 1, flat=False)
        t.expect.moved(n + '_away', n, '=player1', delta=(0, 0, 0), tol=1.0)
    waits_at(t, 'wait')
    t.expect.distance('away', '=player1', 'spot', 250, 1000)
    t.expect.moved('away', 'on', '=player1', delta=(0, 0, 0), tol=1.0)
    t.expect.moved('away', 'off', '=player1', delta=(0, 0, 0), tol=1.0)
    remove_points(t, 'pf')


# ---- a player without a loadout who closed the menus flies ----------------------------------------------------------

def roam(t, label, player='player1', spot='spot'):
    """What the client sends at the first movement key with no menu open; `label`0: right after it."""
    t.cmd('=' + player, 'specmode', '3')
    where(t, label + '0', player, spot)
    t.wait(0.3)
    where(t, label, player, spot)


def roams_without_loadout(t, label, player='player1'):
    t.expect.value(label, '=' + player, 'iuser1', OBS_ROAMING)
    t.expect.value(label, '=' + player, 'iuser2', 0)
    t.expect.value(label, '=' + player, 'spawn_mode', 0)            # no loadout, for the rounds and the scoreboard
    t.expect.value(label, '=' + player, 'flags', FL_FROZEN, op='!&')


@S.test('no loadout, menus closed: held still until the client asks for free roam, then the camera starts at the eyes '
        'and flies; still No Loadout on the scoreboard and *NOLOAD* in the chat; the zones and triggers it flies '
        'through do not see the player; the loadout accepted then keeps the camera there', doc=DOC,
        covers=('info_intermission',))
def noload_roams(t):
    t.point('info_target', targetname='spot', at=(-128, 0, 150))
    t.point('game_counter', targetname='ic', health='100', frags='5')
    t.trigger('game_zone_player', size=(480, 480, 280), at=(0, 0, 0), targetname='zone', incount='ic')
    t.point('trigger_relay', targetname='touched', target='nothing')
    t.trigger('trigger_multiple', size=(200, 400, 280), at=(100, 0, 0), target='touched', wait='0.2')
    make_point(t, 'pa', (-128, 0, 150), angles='0 0 0')
    t.wait(0.3)
    joiner(t, 'one')
    where(t, 'menus')
    t.walk('=player1', 300, 0, 0.7)
    where(t, 'held')
    t.cmd('=player1', 'specmode', '1')          # another mode is for observers only
    t.wait(0.2)
    where(t, 'held1')
    t.mark('roams')
    roam(t, 'roam')
    t.walk('=player1', 300, 0, 0.7)
    where(t, 'flown')
    t.fire('zone', activator='world')
    t.wait(0.2)
    t.snap('zone', 'ic', 'frags')
    t.mark('says')
    t.cmd('=player1', 'say', 'hello')
    t.wait(0.3)
    where(t, 'before_go')
    confirm(t, 'wait')
    in_the_menus_at(t, 'menus')
    t.expect.value('menus', '=player1', 'flags', FL_FROZEN, op='&')
    for lab in ('held', 'held1'):
        in_the_menus_at(t, lab)
    roams_without_loadout(t, 'roam0')
    t.expect.moved('menus', 'roam0', '=player1', delta=(0, 0, EYE), tol=0.5)
    t.expect.moved('roam0', 'roam', '=player1', delta=(0, 0, 0), tol=0.5)
    t.expect.moved('roam', 'flown', '=player1', min_dist=60)
    roams_without_loadout(t, 'flown')
    t.expect.msg('ScoreInfo', after='roams', min=1, within=(0, 0.2), fields={'client': 1, 'team': NO_LOADOUT})
    for team in (DEAD_OPS, SPECTATORS):
        t.expect.msg('ScoreInfo', after='roams', count=0, within=(0, 1.2), fields={'client': 1, 'team': team})
    t.expect.msg('SayText', after='says', min=1, fields={'text': '\x02*NOLOAD* one: hello\n'})
    t.expect.value('zone', 'ic', 'frags', 0)
    t.expect.not_fired('touched')
    t.expect.moved('before_go', 'wait', '=player1', delta=(0, 0, 0), tol=0.5)
    t.expect.value('wait', '=player1', 'iuser1', OBS_ROAMING)
    t.expect.value('wait', '=player1', 'spawn_mode', OBSERVES)
    remove_points(t, 'pa')
    leave(t, 'player1')


@S.test('no loadout: a loadout accepted in the same moment as the request joins as always; spectator mode on and off '
        'from free roam keeps the camera', doc=DOC, covers=('info_intermission',))
def noload_roam_edges(t):
    t.point('info_target', targetname='spot', at=(-128, 0, 150))
    make_point(t, 'pa', (-128, 0, 150), angles='0 0 0')
    t.wait(0.3)
    joiner(t, 'one')
    t.console('test_join player1')
    t.cmd('=player1', 'specmode', '3')
    t.wait(0.5)
    where(t, 'both')
    leave(t, 'player1')
    joiner(t, 'two')
    roam(t, 'roam')
    t.walk('=player1', 300, 0, 0.5)
    where(t, 'flown')
    t.cmd('=player1', 'spectate')
    t.wait(0.5)
    where(t, 'on')
    t.wait(3.0)
    t.cmd('=player1', 'spectate')
    t.wait(0.5)
    where(t, 'off')
    waits_at(t, 'both')
    for lab in ('on', 'off'):
        t.expect.moved('flown', lab, '=player1', delta=(0, 0, 0), tol=1.0)
        t.expect.value(lab, '=player1', 'iuser1', OBS_ROAMING)
    remove_points(t, 'pa')
    leave(t, 'player1')


# ---- round 1 and later ----------------------------------------------------------------------------------------------

@S.test('round 1 starts: the players who accepted a loadout are alive on spawn points; one still in the menus and an '
        'HLTV proxy keep the point; the loadout accepted then follows a living player, never back to the point',
        doc=DOC, covers=('info_intermission',))
def first_round(t):
    t.point('info_target', targetname='spot', at=(0, 0, 200))
    make_point(t, 'pt', (0, 0, 200), angles='0 90 0')
    t.wait(0.3)
    joiner(t, 'one')
    joiner(t, 'two')
    joiner(t, 'slow')
    t.console('test_player add tv fresh')
    t.flags('=player4', '+%d' % FL_PROXY)
    t.wait(0.5)
    where(t, 'joined', 'player4')
    confirm(t, 'wait')
    t.console('test_round start')       # not everybody is ready: the round waits
    t.wait(1.0)
    where(t, 'later')
    confirm(t, 'wait2', 'player2')
    t.console('mp_loadouttime 1')       # and now no longer for player3
    round_start(t, 'player1', 'player2')
    t.console('mp_loadouttime 45')
    for p in ('player1', 'player2', 'player3', 'player4'):
        where(t, 'round', p)
    confirm(t, 'slow', 'player3')
    waits_at(t, 'wait')
    waits_at(t, 'later')
    waits_at(t, 'wait2', 'player2')
    alive_at_a_spawn_point(t, 'round')
    alive_at_a_spawn_point(t, 'round', 'player2')
    in_the_menus_at(t, 'round', 'player3')
    in_the_menus_at(t, 'joined', 'player4')
    in_the_menus_at(t, 'round', 'player4')
    t.expect.distance('slow', '=player3', 'spot', *FAR)
    t.expect.value('slow', '=player3', 'iuser2', 0, op='>')
    t.expect.value('slow', '=player3', 'iuser1', OBS_CHASE_LOCKED)
    remove_points(t, 'pt')
    leave(t, 'player1', 'player2', 'player3', 'player4')


@S.test('a living player to watch: the joiner stays at its spawn point; "spectate" follows the living player',
        doc=DOC, covers=('info_intermission',))
def someone_to_watch(t):
    t.point('info_target', targetname='spot', at=(0, 0, 200))
    make_point(t, 'pc', (0, 0, 200), angles='0 90 0')
    t.wait(0.3)
    # a player in play (slot 1), alive in the lobby
    t.console('test_player add alive')
    t.wait_frames(2)
    t.console('test_join player1')
    t.wait(0.5)
    t.console('test_round start')
    t.console('wait_for alive player1 20')
    t.duration += 20
    t.wait(0.5)
    t.snap('alive', '=player1', 'health', 'iuser1')
    t.console('test_player add late')
    t.wait(1.0)
    t.snap('join', '=player2', 'origin')
    t.snap('join', 'spot', 'origin')
    t.cmd('=player2', 'spectate')
    t.wait(0.5)
    t.snap('spec', '=player2', 'origin', 'iuser1', 'iuser2')
    t.snap('spec', 'spot', 'origin')
    t.expect.value('alive', '=player1', 'iuser1', 0)
    t.expect.value('alive', '=player1', 'health', 0, op='>')
    t.expect.distance('join', '=player2', 'spot', 300, 100000)               # not at the point
    t.expect.value('spec', '=player2', 'iuser2', 1)                          # watching the living player
    t.expect.value('spec', '=player2', 'iuser1', OBS_ROAMING, op='!=')
    t.expect.distance('spec', '=player2', 'spot', 300, 100000)
    remove_points(t, 'pc')
    leave(t, 'player1', 'player2')


@S.test('after round 1, the last player alive dies: the camera is at a spawn point, as before, through the pause after '
        'the lost round, also after the loadout is accepted again; a player who joins then sees the point from the '
        'menus and waits at a spawn point; the next round: alive on spawn points', doc=DOC,
        covers=('info_intermission',))
def later_death(t):
    t.point('info_target', targetname='spot', at=(0, 0, 200))
    make_point(t, 'pf', (0, 0, 200), angles='0 90 0')
    t.wait(0.3)
    joiner(t, 'one')
    t.console('test_join player1')
    t.wait(0.3)
    round_start(t, 'player1')
    t.console('test_player add two fresh')  # in the menus: the next round waits for this player, not one to watch
    t.wait(2.5)                         # past the 2 s spawn protection
    t.damage('=player1', 5000, 0)
    t.wait_for_round(0, 3)              # lost: the pause
    t.wait(3.0)
    where(t, 'dead')
    t.wait(4.0)                         # the pause is over: the round waits for player2
    where(t, 'waiting')
    confirm(t, 'again')
    t.console('test_player add three fresh')
    t.wait(0.5)
    where(t, 'menus', 'player3')
    confirm(t, 'late', 'player3')
    t.console('test_join player2')
    t.wait(0.3)
    round_start(t, 'player1', 'player2', 'player3')
    where(t, 'round')
    where(t, 'round', 'player3')
    for lab in ('dead', 'waiting', 'again'):
        t.expect.distance(lab, '=player1', 'spot', *FAR)
        t.expect.value(lab, '=player1', 'iuser1', OBS_ROAMING)
    in_the_menus_at(t, 'menus', 'player3')
    t.expect.distance('late', '=player3', 'spot', *FAR)
    t.expect.value('late', '=player3', 'iuser1', OBS_ROAMING)
    alive_at_a_spawn_point(t, 'round')
    alive_at_a_spawn_point(t, 'round', 'player3')
    remove_points(t, 'pf')
    leave(t, 'player1', 'player2', 'player3')


@S.test('a living player alone starts to spectate: the camera starts where they stand', doc=DOC,
        covers=('info_intermission',))
def later_alive_spectates(t):
    t.point('info_target', targetname='spot', at=(-150, 0, 200))
    make_point(t, 'pf', (-150, 0, 200), angles='0 0 0')
    t.wait(0.3)
    joiner(t, 'one')
    t.console('test_join player1')
    t.wait(0.3)
    round_start(t, 'player1')
    t.teleport('=player1', (150, 100, 0))
    t.wait(0.5)
    where(t, 'alive')
    t.cmd('=player1', 'spectate')
    t.wait(0.5)
    where(t, 'on')
    t.expect.value('alive', '=player1', 'iuser1', 0)
    t.expect.moved('alive', 'on', '=player1', delta=(0, 0, EYE), tol=1.5)    # the camera at their eyes
    t.expect.value('on', '=player1', 'iuser1', OBS_ROAMING)
    t.cmd('=player1', 'spectate')
    remove_points(t, 'pf')
    leave(t, 'player1')


@S.test('a living player with nobody else on the server accepts another loadout: they stay where they are, alive and '
        'in play, with the weapons they have; the next round gives them the new loadout on a spawn point', doc=DOC,
        covers=('info_intermission',))
def later_alive_new_loadout(t):
    t.point('info_target', targetname='spot', at=(0, 0, 200))
    t.point('info_target', targetname='stand', at=(120, -120, 0))
    make_point(t, 'pf', (0, 0, 200), angles='0 90 0')
    t.wait(0.3)
    joiner(t, 'one')
    t.console('test_join player1 1 1 1 1 1 1 1')    # blade light heavy item cyberware armor malefemale: the rc28
    t.wait(0.3)
    round_start(t, 'player1')
    t.teleport('=player1', (120, -120, 0), yaw=30)
    t.wait(1.0)
    fields = ('origin', 'movetype', 'iuser1', 'iuser2', 'deadflag', 'health', 'solid', 'effects', 'weapons',
              'spawn_mode')
    t.snap('before', '=player1', *fields)
    t.snap('before', 'stand', 'origin')
    t.console('test_join player1 2 2 2 2 2 2 2')    # chainsaw, k444, ...
    t.wait_frames(3)
    t.snap('after0', '=player1', *fields)
    t.wait(2.0)
    t.snap('after', '=player1', *fields)
    t.console('test_round restart')
    t.wait_for_round(3, 15)
    t.console('wait_for alive player1 20')
    t.duration += 20
    t.wait(0.5)
    where(t, 'next')
    t.snap('next_kit', '=player1', 'weapons', 'spawn_mode')
    t.expect.distance('before', '=player1', 'stand', 0, 8)
    t.expect.value('before', '=player1', 'movetype', MOVETYPE_WALK)
    t.expect.value('before', '=player1', 'iuser1', 0)
    t.expect.value('before', '=player1', 'spawn_mode', IN_PLAY)
    t.expect.value('before', '=player1', 'weapons', RC28, op='&')
    for lab in ('after0', 'after'):
        for f in fields:
            t.expect.same('before', lab, '=player1', f)
    alive_at_a_spawn_point(t, 'next')
    t.expect.value('next_kit', '=player1', 'spawn_mode', IN_PLAY)
    t.expect.value('next_kit', '=player1', 'weapons', K444, op='&')
    t.expect.value('next_kit', '=player1', 'weapons', RC28, op='!&')
    remove_points(t, 'pf')
    leave(t, 'player1')


@S.test('a player without a loadout flies in free roam: the round waits for them, and starts without them when '
        'mp_loadouttime is over; they fly on, and pick a loadout: they follow a living player, and the next round '
        'puts them in the game', doc='ROUNDS.md', covers=('info_intermission',))
def noload_round(t):
    t.point('info_target', targetname='spot', at=(0, 0, 200))
    make_point(t, 'pt', (0, 0, 200), angles='0 90 0')
    t.wait(0.3)
    joiner(t, 'one')
    joiner(t, 'idle')
    confirm(t, 'wait')
    roam(t, 'roam', 'player2')
    t.console('test_round start')
    t.wait(1.0)
    where(t, 'waits')
    t.console('mp_loadouttime 1')
    round_start(t, 'player1')
    t.console('mp_loadouttime 45')
    where(t, 'round')
    where(t, 'round', 'player2')
    t.walk('=player2', 300, 0, 0.5)
    where(t, 'flown', 'player2')
    confirm(t, 'picked', 'player2')
    t.console('test_round restart')
    t.wait_for_round(3, 15)
    t.console('wait_for alive player2 20')
    t.duration += 20
    t.wait(0.5)
    where(t, 'next', 'player2')
    t.expect.value('waits', '=player1', 'spawn_mode', OBSERVES)
    alive_at_a_spawn_point(t, 'round')
    for lab in ('roam', 'round', 'flown'):
        roams_without_loadout(t, lab, 'player2')
    t.expect.distance('round', '=player2', 'spot', 0, 1, flat=False)
    t.expect.moved('round', 'flown', '=player2', min_dist=40)
    t.expect.value('picked', '=player2', 'iuser2', 1)
    t.expect.value('picked', '=player2', 'iuser1', OBS_CHASE_LOCKED)
    alive_at_a_spawn_point(t, 'next', 'player2')
    t.expect.value('next', '=player2', 'spawn_mode', IN_PLAY)
    remove_points(t, 'pt')
    leave(t, 'player2', 'player1')


@S.test('a mission end held longer (mp_missionendtime): the living become observers where they stand; a player who '
        'joins then waits at a spawn point; the intermission moves nobody', doc='ROUNDS.md',
        covers=('info_intermission',))
def later_mission_end(t):
    t.point('info_target', targetname='spot', at=(-150, 0, 200))
    t.point('game_end', targetname='outcome')
    make_point(t, 'pf', (-150, 0, 200), angles='0 0 0')
    t.wait(0.3)
    t.console('mp_missionendtime 600')
    t.console('mp_chattime 120')
    joiner(t, 'one')
    t.console('test_join player1')
    t.wait(0.3)
    round_start(t, 'player1')
    t.teleport('=player1', (150, 100, 0))
    t.wait(0.5)
    where(t, 'alive')
    t.fire('outcome', activator='=player1')
    t.wait_for_round(5, 3)
    t.wait(6.0)                         # 5 s after the result the living become observers
    where(t, 'ended')
    t.console('test_player add late fresh')
    t.wait(0.5)
    confirm(t, 'late', 'player2')
    t.mark('over')
    t.console('mp_missionendtime 1')    # the intermission now
    t.wait(1.0)
    where(t, 'inter')
    t.expect.moved('alive', 'ended', '=player1', delta=(0, 0, EYE), tol=1.5)
    t.expect.value('ended', '=player1', 'iuser1', OBS_ROAMING)
    t.expect.distance('late', '=player2', 'spot', *FAR)
    t.expect.msg('svc:30', count=1, after='over')       # SVC_INTERMISSION
    t.expect.moved('ended', 'inter', '=player1', delta=(0, 0, 0), tol=1.0)
