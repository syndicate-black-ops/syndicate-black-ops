"""func_playerclip, the counterpart of func_monsterclip: solid for players only (src/dlls/bmodels.cpp CFuncPlayerClip,
ShouldCollide through the engine's pfnShouldCollide). A player's own move stops at it; monsters walk, look and find their
way through it, and everything that falls or flies passes. Textured with CLIP, as a mapper does.
"Start Off" (1) and triggers switch it as a func_wall_toggle; its state is in entity_states.py, Move with in
movewith_clip.py.
"""

from etest import Suite

SUITE = Suite('playerclip', 'func_playerclip: solid for players only')
S = SUITE

SF_PRISONER = 16
FAST = 400      # more than any class runs: the server caps it at the player's speed


def wall(t, **kv):
    """A clip wall across the whole room, x -8 .. 8."""
    t.brush('func_playerclip', size=(16, 512, 200), at=(0, 0, 0), tex='CLIP', targetname='clip', **kv)


@S.test('a player walking, ducked, jumping or running into it stops at its face, from both sides, and slides along it',
        players=1, covers=('func_playerclip',))
def player_stops(t):
    wall(t)
    # his hull is 32 wide: from x -100 he comes to -24, from 100 to 24
    for lab, x, y, speed, buttons in (('walk', -100, 0, 120, ()), ('run', -100, 40, FAST, ()),
                                      ('duck', -100, 80, FAST, ('+duck',)), ('jump', -100, 120, FAST, ('+jump',)),
                                      ('back', 100, 0, FAST, ())):
        t.teleport('player1', (x, y, 0))
        t.look('player1', 0, 0 if x < 0 else 180)
        t.wait(0.3)
        t.snap(lab + '0', 'player1', 'origin')
        t.walk('player1', speed, 0, 1.5, *buttons)
        t.snap(lab, 'player1', 'origin')
        t.expect.value(lab, 'player1', 'origin.x', t._abs((-24 if x < 0 else 24, 0, 0))[0], tol=0.2)
    t.teleport('player1', (-60, -200, 0))
    t.look('player1', 0, 45)
    t.wait(0.3)
    t.walk('player1', FAST, 0, 1.0)
    t.snap('slide', 'player1', 'origin')
    t.expect.value('slide', 'player1', 'origin.x', t._abs((-24, 0, 0))[0], tol=0.2)
    t.expect.value('slide', 'player1', 'origin.y', t._abs((0, -100, 0))[1], op='>')


@S.test('a player gets it in his updates (his prediction needs it), invisible', players=1, covers=('func_playerclip',))
def sent_invisible(t):
    wall(t)
    t.teleport('player1', (-100, 0, 0), yaw=0)
    t.wait(0.5)
    t.snap('there', 'clip', 'solid', 'effects', 'rendermode', 'renderamt', 'fullpack_origin:player1',
           'fullpack_effects:player1')
    t.expect.value('there', 'clip', 'solid', 4)                     # SOLID_BSP
    t.expect.value('there', 'clip', 'fullpack_effects:player1', 0)  # sent; EF_NODRAW (128) would leave it out
    t.expect.value('there', 'clip', 'rendermode', 2)                # Texture, amount 0
    t.expect.value('there', 'clip', 'renderamt', 0)


@S.test('a monster finds its way through it and runs to its mark', players=1, covers=('func_playerclip',))
def monster_crosses(t):
    wall(t)
    for x in (-180, -60, 60, 180):
        for y in (-150, 0, 150):
            t.point('info_node', at=(x, y, 16))
    t.point('monster_scientist', targetname='sci', at=(-150, 0, 0), angles='0 0 0', spawnflags=str(SF_PRISONER))
    t.point('info_target', targetname='mark', at=(150, 0, 0))
    t.point('scripted_sequence', targetname='ss', at=(150, 0, 0), angles='0 0 0', m_iszEntity='sci', m_fMoveTo='2',
            m_iszPlay='idle1', names=('m_iszEntity',))
    t.teleport('player1', (-200, 200, 0))
    t.flags('player1', '+FL_NOTARGET')
    t.wait(1.0)
    t.route('way', 'sci', 'mark')
    t.fire('ss')
    t.wait(6.0)
    t.snap('end', 'sci', 'origin')
    t.snap('end', 'mark', 'origin')
    t.flags('player1', '-FL_NOTARGET')
    t.expect.value('way', 'sci', 'route', 1)
    t.expect.distance('end', 'sci', 'mark', 0, 48)


@S.test('a monster sees a player through it, and bullets cross it from both sides', players=1,
        covers=('func_playerclip',))
def sight_and_shots(t):
    wall(t)
    t.point('monster_human_grunt', targetname='gru', at=(150, 0, 0), angles='0 180 0')
    t.point('trigger_relay', targetname='rm', killtarget='gru')
    t.point('monster_scientist', targetname='sci', at=(150, 150, 0), spawnflags=str(SF_PRISONER))
    t.flags('player1', '+FL_GODMODE')
    t.teleport('player1', (-150, 0, 0), yaw=0)
    t.wait_for_enemy('gru', 'player1', 8)
    t.snap('seen', 'gru', 'enemy')
    t.hitscan('his', 'sci', (-300, 0, 36), (0, 0, 36))      # from x -150
    t.hitscan('grunts', 'player1', (260, 60, 0), (0, 0, 0))  # from x 110
    t.fire('rm')
    t.wait(0.3)
    t.flags('player1', '-FL_GODMODE')
    t.expect.value('seen', 'gru', 'enemy', 'player')
    t.expect.value('his', 'sci', 'hit', 1)
    t.expect.value('grunts', 'player1', 'hit', 1)


@S.test('a player\'s own shots hit a monster behind it', players=1, covers=('func_playerclip',))
def own_shots(t):
    wall(t)
    t.point('monster_scientist', targetname='sci', at=(100, 0, 0), spawnflags=str(SF_PRISONER))
    t.cmd('player1', 'weapon_fa18')
    t.teleport('player1', (-100, 0, 0), yaw=0)
    t.look('player1', 0, 0)
    t.wait(1.5)
    t.kv('sci', 'health', '1000')
    t.mark('fire')
    for _ in range(3):
        t.move('player1', 0, 0, 3, '+attack')
        t.wait(0.4)
    t.expect.damaged('sci', attacker='player1', after='fire')


@S.test('a func_pushable a player pushes against it goes through, and he stops at it', players=1,
        covers=('func_playerclip',))
def box_pushed_through(t):
    wall(t)
    t.brush('func_pushable', size=(32, 32, 32), at=(-70, 0, 2), targetname='box', friction='50')
    t.teleport('player1', (-130, 0, 0))
    t.look('player1', 0, 0)
    t.wait(0.5)
    t.walk('player1', FAST, 0, 2.0)
    t.snap('end', 'player1', 'origin')
    t.snap('end', 'box', 'origin')
    t.expect.value('end', 'player1', 'origin.x', t._abs((-24, 0, 0))[0], tol=0.2)
    # a brush entity's origin is how far it has come: from x -70 its back is past his face at 62
    t.expect.value('end', 'box', 'origin.x', 60, op='>')


@S.test('a floor of it carries a player, and a monster, a func_pushable, a grenade and an item fall through',
        players=1, covers=('func_playerclip',))
def things_fall_through(t):
    t.brush('func_playerclip', size=(400, 400, 16), at=(0, 0, 80), tex='CLIP', targetname='clip')
    t.point('monster_scientist', targetname='sci', at=(-100, 0, 110), spawnflags=str(SF_PRISONER))
    t.brush('func_pushable', size=(32, 32, 32), at=(-100, 100, 110), targetname='box')
    t.point('grenade', targetname='gren', at=(100, 100, 120))
    t.point('item_battery', targetname='bat', at=(100, -100, 120))
    t.teleport('player1', (0, 0, 98))
    t.wait(2.0)
    for n in ('player1', 'sci', 'box', 'gren', 'bat'):
        t.snap('end', n, 'origin')
    z = lambda h: t._abs((0, 0, h))[2]
    t.expect.value('end', 'player1', 'origin.z', z(96 + 36), tol=0.1)
    for n in ('sci', 'gren', 'bat'):
        t.expect.value('end', n, 'origin.z', z(40), op='<')
    t.expect.value('end', 'box', 'origin.z', -100, op='<')      # a brush entity's origin: how far it has come


def crosses(t, label, stopped, y=0, wall_x=0):
    """A player runs at a clip wall around x `wall_x` from 100 before it: `stopped` at its face, or past it."""
    t.teleport('player1', (wall_x - 100, y, 0))
    t.look('player1', 0, 0)
    t.wait(0.3)
    t.walk('player1', FAST, 0, 1.0)
    t.snap(label, 'player1', 'origin')
    if stopped:
        t.expect.value(label, 'player1', 'origin.x', t._abs((wall_x - 24, 0, 0))[0], tol=0.2)
    else:
        t.expect.value(label, 'player1', 'origin.x', t._abs((wall_x + 40, 0, 0))[0], op='>')


def sent(t, label, on):
    """On: solid and in the player's updates. Off: neither, so his own game doesn't stop him there."""
    t.snap(label, 'clip', 'solid', 'fullpack:player1')
    t.expect.value(label, 'clip', 'solid', 4 if on else 0)
    t.expect.value(label, 'clip', 'fullpack:player1', -1, op='>' if on else '==')


@S.test('"Start Off" (1) lets a player through; On, Off and Toggle switch it, and On twice changes nothing', players=1,
        covers=('func_playerclip', 'func_playerclip:1', 'func_playerclip.targetname'))
def switched(t):
    wall(t, spawnflags='1')
    t.wait(0.3)
    sent(t, 'start', False)
    crosses(t, 'start', False)
    for i, (use, on) in enumerate((('on', True), ('on', True), ('off', False), ('off', False), ('toggle', True),
                                   ('toggle', False))):
        t.fire('clip', use=use)
        t.wait(0.1)
        sent(t, '%d%s' % (i, use), on)
        crosses(t, '%d%s_walk' % (i, use), on)


@S.test('without "Start Off" it is on when the map starts, and a trigger lets a player through', players=1,
        covers=('func_playerclip', 'func_playerclip.targetname'))
def triggered_off(t):
    wall(t)
    crosses(t, 'on', True)
    t.fire('clip')
    t.wait(0.1)
    sent(t, 'off', False)
    crosses(t, 'off', False)


@S.test('switched on again it is as before: a monster finds its way through it and shots pass', players=1,
        covers=('func_playerclip',))
def only_players_after_switch(t):
    wall(t, spawnflags='1')
    t.point('monster_scientist', targetname='sci', at=(150, 0, 0), angles='0 180 0', spawnflags=str(SF_PRISONER))
    t.point('info_target', targetname='mark', at=(-150, 0, 0))
    t.teleport('player1', (-200, 200, 0))
    t.flags('player1', '+FL_NOTARGET')
    t.fire('clip')
    t.wait(1.0)
    t.route('way', 'sci', 'mark')
    t.hitscan('shot', 'sci', (-300, 0, 36), (0, 0, 36))
    t.snap('there', 'clip', 'rendermode', 'renderamt', 'fullpack_effects:player1')
    t.flags('player1', '-FL_NOTARGET')
    t.expect.value('way', 'sci', 'route', 1)
    t.expect.value('shot', 'sci', 'hit', 1)
    t.expect.value('there', 'clip', 'rendermode', 2)
    t.expect.value('there', 'clip', 'renderamt', 0)
    t.expect.value('there', 'clip', 'fullpack_effects:player1', 0)


@S.test('a Kill target removes it, on or off, and the way is free', players=1, covers=('func_playerclip',))
def killed(t):
    t.brush('func_playerclip', size=(16, 200, 200), at=(0, 120, 0), tex='CLIP', targetname='c_on')
    t.brush('func_playerclip', size=(16, 200, 200), at=(0, -120, 0), tex='CLIP', targetname='c_off', spawnflags='1')
    for n in ('c_on', 'c_off'):
        t.point('trigger_relay', targetname='rm_' + n, killtarget=n)
    crosses(t, 'on', True, y=120)
    t.mark('kill')
    for n in ('c_on', 'c_off'):
        t.fire('rm_' + n)
    t.wait(0.3)
    t.fire('c_off', use='on')       # nothing left to switch on
    t.wait(0.1)
    crosses(t, 'gone_on', False, y=120)
    crosses(t, 'gone_off', False, y=-120)
    for n in ('c_on', 'c_off'):
        t.expect.removed(n, count=1, after='kill')


@S.test('trigger_motion moves it: a player is stopped at its new place, and at its old one again when it is back',
        players=1, covers=('func_playerclip', 'trigger_motion.m_iszPosition'))
def moved_by_trigger(t):
    wall(t)
    t.point('trigger_motion', targetname='away', target='clip', m_iPosMode='0', m_iszPosition='60 0 0')
    t.point('trigger_motion', targetname='back', target='clip', m_iPosMode='0', m_iszPosition='0 0 0')
    t.fire('away')
    t.wait(0.2)
    crosses(t, 'away', True, wall_x=60)
    t.fire('back')
    t.wait(0.2)
    crosses(t, 'back', True)


def caught(cls):
    @S.test('%s: switched on around a player, it holds them where they stand until it is off again' % cls, players=1,
            covers=(cls, cls + ':1'))
    def test(t):
        t.brush(cls, size=(16, 512, 200), at=(0, 0, 0), tex='CLIP' if cls == 'func_playerclip' else '666MURMETAL',
                targetname='clip', spawnflags='1')
        t.teleport('player1', (0, 0, 0))
        t.look('player1', 0, 0)
        t.wait(0.5)
        t.snap('before', 'player1', 'origin', 'kv:health')
        t.fire('clip')
        t.wait(0.3)
        t.walk('player1', FAST, 0, 1.5)
        t.snap('in', 'player1', 'origin', 'kv:health')
        t.fire('clip')
        t.wait(0.3)
        t.walk('player1', FAST, 0, 1.0)
        t.snap('out', 'player1', 'origin')
        t.expect.moved('before', 'in', 'player1', (0, 0, 0), tol=2)
        t.expect.same('before', 'in', 'player1', 'kv:health')
        t.expect.value('out', 'player1', 'origin.x', t._abs((40, 0, 0))[0], op='>')
    test.__name__ = 'caught_' + cls


for _cls in ('func_playerclip', 'func_wall_toggle'):
    caught(_cls)
