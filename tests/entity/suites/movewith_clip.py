"""Entity parenting of the brushes that a trigger switches on and off: func_playerclip, func_monsterclip, func_wall_toggle
(docs/MOVEWITH.md). They ride as solid brushes also while they are off, so that one that is switched on
on the way is at its place on the parent, stops and pushes there what it stops anywhere, and carries who stands on it."""

from etest import Suite

SUITE = Suite('movewith_clip', 'Entity parenting: brushes that are switched on and off', players=1,
              requires=('MoveWith_StartFrame',))
S = SUITE
S.server_args = ('+developer', '1')
DOC = 'MOVEWITH.md'
METAL = '666MURMETAL'

SF_START_OFF = 1
SF_MONSTERCLIP = 4
SF_PRISONER = 16
FAST = 400
TEX = {'func_playerclip': 'CLIP', 'func_monsterclip': 'CLIP', 'func_wall_toggle': METAL}
SWITCHED = ('func_playerclip', 'func_monsterclip')


def parent(t, speed=192):
    """A func_door out of the way that goes 192 along +x, and back at the next trigger ("Toggle")."""
    t.brush('func_door', size=(32, 32, 32), at=(-200, 230, 0), tex=METAL, targetname='p', angles='0 0 0',
            speed=str(speed), lip=str(32 - 192), wait='-1', spawnflags='32')


def rider(t, cls, size=(16, 512, 200), at=(-96, 0, 0), off=False, **kv):
    t.brush(cls, size=size, at=at, tex=TEX[cls], targetname='kid', movewith='p',
            spawnflags=str(SF_START_OFF if off else 0), **kv)


def scientist(t, name, at, flags=0):
    t.point('monster_scientist', targetname=name, at=at, angles='0 180 0', spawnflags=str(SF_PRISONER | flags))


def x_of(t, label, ent, x, **kw):
    t.expect.value(label, ent, 'origin.x', t._abs((x, 0, 0))[0], **kw)


def runs_at(t, label, face, yaw=0):
    """A player runs along x at the brush and is stopped at x `face` (None: gets past x 140)."""
    t.look('player1', 0, yaw)
    t.wait(0.2)
    t.walk('player1', FAST, 0, 1.5)
    t.snap(label, 'player1', 'origin')
    if face is None:
        x_of(t, label, 'player1', 140, op='>')
    else:
        x_of(t, label, 'player1', face, tol=0.2)


@S.test('func_playerclip: a player is stopped at the place it has moved to', players=1, doc=DOC,
        covers=('func_playerclip.movewith',))
def player_stopped(t):
    parent(t)
    rider(t, 'func_playerclip')
    t.teleport('player1', (-200, 0, 0))
    t.wait(0.3)
    runs_at(t, 'before', -96 - 24)
    t.fire('p')
    t.wait(1.5)
    runs_at(t, 'after', 96 - 24)


@S.test('func_playerclip: it pushes a player on its way, and goes through monsters, a func_pushable, a grenade and an item',
        players=1, doc=DOC, covers=('func_playerclip.movewith',))
def player_pushed(t):
    parent(t)
    rider(t, 'func_playerclip')
    t.teleport('player1', (0, 0, 0))
    scientist(t, 'sci', (0, 120, 0))
    scientist(t, 'sci_clip', (0, 60, 0), SF_MONSTERCLIP)
    t.brush('func_pushable', size=(32, 32, 32), at=(0, -60, 2), tex=METAL, targetname='box')
    t.point('grenade', targetname='gren', at=(0, -120, 8))
    t.point('item_battery', targetname='bat', at=(0, -180, 8))
    t.wait(1.0)
    others = ('sci', 'sci_clip', 'box', 'gren', 'bat')
    for n in ('p', 'kid', 'player1') + others:
        t.snap('a', n, 'origin')
    t.fire('p')
    t.wait(1.5)
    for n in ('p', 'kid', 'player1') + others:
        t.snap('b', n, 'origin')
    for n in ('p', 'kid'):
        t.expect.moved('a', 'b', n, (192, 0, 0), tol=0.1)       # nothing held it
    x_of(t, 'b', 'player1', 96 + 24, tol=6)
    for n in others:
        t.expect.moved('a', 'b', n, (0, 0, 0), tol=1)


@S.test('func_playerclip: a floor of it carries a player', players=1, doc=DOC, covers=('func_playerclip.movewith',))
def player_rides(t):
    parent(t)
    rider(t, 'func_playerclip', size=(128, 128, 16), at=(-130, 0, 40))
    t.teleport('player1', (-130, 0, 56))
    t.wait(0.3)
    t.snap('a', 'player1', 'origin')
    t.fire('p')
    t.wait(1.5)
    t.snap('b', 'player1', 'origin')
    t.expect.moved('a', 'b', 'player1', (192, 0, 0), tol=6, flat=True)
    t.expect.value('b', 'player1', 'origin.z', t._abs((0, 0, 56 + 36))[2], tol=0.5)


@S.test('func_playerclip: a railing on a moving floor keeps a player on it who walks against its front, its side and its '
        'back, and shots pass', players=1, doc=DOC, covers=('func_playerclip.movewith',))
def railing(t):
    parent(t, speed=64)         # 3 s
    t.brush('func_wall', size=(128, 128, 16), at=(-130, 0, 24), tex=METAL, targetname='floor', movewith='p')
    # around the floor, its inner faces 60 from the middle
    rider(t, 'func_playerclip', size=(4, 128, 48), at=(-130 + 62, 0, 40),
          parts=(((4, 128, 48), (-130 - 62, 0, 40)), ((128, 4, 48), (-130, 62, 40)), ((128, 4, 48), (-130, -62, 40))))
    # where each walk ends: the player's middle 16 before the inner face (yaw 0: right is -y)
    walks = (('front', FAST, 0, 44, 0), ('side', 0, FAST, 44, -44), ('back', -FAST, 0, -44, -44))
    for lab, _, _, x, y in walks:
        t.point('info_target', targetname=lab, at=(-130 + x, y, 60), movewith='p')
    t.teleport('player1', (-130, 0, 40))
    t.look('player1', 0, 0)
    t.wait(0.5)
    t.fire('p')
    for lab, forward, side, _, _ in walks:
        t.walk('player1', forward, side, 0.8)
        for n in ('p', 'player1', lab):
            t.snap(lab, n, 'origin', 'velocity')
        t.expect.value(lab, 'p', 'velocity.x', 64, tol=0.1)         # still on its way
        t.expect.distance(lab, 'player1', lab, 0, 3)                # up to a frame's move of the floor
        t.expect.value(lab, 'player1', 'origin.z', t._abs((0, 0, 40 + 36))[2], tol=0.5)
    t.hitscan('shot', 'player1', (0, -200, 0), (0, 0, 0))
    t.expect.value('shot', 'player1', 'hit', 1)


@S.test('func_monsterclip: it pushes a monster with MonsterClip on its way and stops it there, and goes through a monster '
        'without the flag and a player', players=1, doc=DOC, covers=('func_monsterclip.movewith',))
def monster_pushed(t):
    parent(t)
    rider(t, 'func_monsterclip')
    t.teleport('player1', (0, -120, 0))
    t.flags('player1', '+FL_NOTARGET')
    scientist(t, 'plain', (0, 120, 0))
    scientist(t, 'clipped', (0, 0, 0), SF_MONSTERCLIP)
    for name, x in (('near', 60), ('far', -150)):
        t.point('info_target', targetname=name, at=(x, 0, 0))
    t.wait(1.0)
    for n in ('p', 'kid', 'player1', 'plain', 'clipped'):
        t.snap('a', n, 'origin')
    t.route('a_near', 'clipped', 'near')
    t.route('a_far', 'clipped', 'far')
    t.fire('p')
    t.wait(1.5)
    for n in ('p', 'kid', 'player1', 'plain', 'clipped'):
        t.snap('b', n, 'origin')
    t.route('b_near', 'clipped', 'near')        # x 60 is behind it now
    t.flags('player1', '-FL_NOTARGET')
    for n in ('p', 'kid'):
        t.expect.moved('a', 'b', n, (192, 0, 0), tol=0.1)
    for n in ('player1', 'plain'):
        t.expect.moved('a', 'b', n, (0, 0, 0), tol=1)
    x_of(t, 'b', 'clipped', 96 + 24, tol=6)
    t.expect.value('a_near', 'clipped', 'route', 1)
    t.expect.value('a_far', 'clipped', 'route', 0)
    t.expect.value('b_near', 'clipped', 'route', 0)


def on_the_way(cls):
    @S.test('%s: off when the map starts and switched on during the ride, it is at its place, stops and pushes; off '
            'and on again on the way back too' % cls, players=1, doc=DOC, covers=(cls + '.movewith', cls + ':1'))
    def test(t):
        parent(t, speed=96)
        rider(t, cls, off=True)
        monster = cls == 'func_monsterclip'
        pushed = 'clipped' if monster else 'player1'
        t.teleport('player1', (60, -120, 0))
        t.flags('player1', '+FL_NOTARGET')
        if monster:
            scientist(t, 'clipped', (60, 100, 0), SF_MONSTERCLIP)
        t.wait(1.0)
        both = lambda lab: [t.snap(lab, n, 'origin') for n in ('p', 'kid')]
        both('start')
        t.fire('p')
        t.wait(0.8)
        both('off')
        t.fire('kid')               # on, about 77 on its way: before the one who stands at 60
        t.wait_frames(2)
        both('on')
        t.wait(1.8)
        both('end')
        t.snap('end', pushed, 'origin')
        t.fire('p')                 # and back
        t.wait(0.4)
        t.fire('kid')
        t.wait(0.5)
        both('back_off')
        t.fire('kid')
        t.wait_frames(2)
        both('back_on')
        t.wait(1.5)
        both('back')
        t.flags('player1', '-FL_NOTARGET')
        for lab in ('start', 'off', 'on', 'end', 'back_off', 'back_on', 'back'):
            t.expect.distance(lab, 'kid', 'p', 0, 0.05, flat=False)     # brushes: how far they have come
        for n in ('kid', 'p'):
            t.expect.moved('start', 'end', n, (192, 0, 0), tol=0.1)
            t.expect.moved('start', 'back', n, (0, 0, 0), tol=0.1)
        x_of(t, 'end', pushed, 96 + 24, tol=6)
        if not monster:
            t.teleport('player1', (-200, 0, 0))
            runs_at(t, 'home', -96 - 24)        # back at its first place, on
    test.__name__ = 'on_the_way_' + cls
    return test


def turning(cls):
    @S.test('%s with an origin brush on a turning parent: off, switched on after a quarter turn, it stops at its turned '
            'place' % cls, players=1, doc=DOC, covers=(cls + '.movewith', cls + ':1'))
    def test(t):
        t.brush('func_door_rotating', size=(32, 32, 32), at=(0, 0, 0), tex=METAL, origin=True, targetname='p',
                distance='90', speed='90', wait='-1')
        # across the x axis at 120 before the turn, across the y axis after it
        rider(t, cls, size=(16, 480, 200), at=(120, 0, 0), off=True, origin=True)
        monster = cls == 'func_monsterclip'
        t.flags('player1', '+FL_NOTARGET')
        if monster:
            for y in (200, -200):
                scientist(t, 'mon%d' % (y > 0), (0, y, 0), SF_MONSTERCLIP)
                t.point('info_target', targetname='mark%d' % (y > 0), at=(0, 50 if y > 0 else -50, 0))
        t.teleport('player1', (-200, -200, 0))
        t.wait(1.0)
        t.snap('a', 'kid', 'origin', 'angles')
        t.fire('p')
        t.wait(1.5)
        t.snap('b', 'kid', 'origin', 'angles')
        t.fire('kid')
        t.wait(0.2)
        t.expect.distance('b', 'kid', 'p', 119, 121)
        t.snap('b', 'p', 'origin')
        t.expect.value('b', 'kid', 'origin.x', t._abs((0, 0, 0))[0], tol=0.5)
        if monster:
            for i in (0, 1):
                t.route('on%d' % i, 'mon%d' % i, 'mark%d' % i)
        else:
            for i, y in enumerate((-200, 200)):
                t.teleport('player1', (0, y, 0))
                t.look('player1', 0, 90 if y < 0 else 270)
                t.wait(0.2)
                t.walk('player1', FAST, 0, 1.5)
                t.snap('on%d' % i, 'player1', 'origin')
        t.flags('player1', '-FL_NOTARGET')
        # a func_door_rotating turns to +y
        if monster:
            t.expect.value('on1', 'mon1', 'route', 0)
            t.expect.value('on0', 'mon0', 'route', 1)
        else:
            t.expect.value('on1', 'player1', 'origin.y', t._abs((0, 120 + 24, 0))[1], tol=0.3)
    test.__name__ = 'turning_' + cls
    return test


def kill_riding(cls):
    @S.test('%s: a Kill target removes it during the ride, off or on, and its parent goes on' % cls, players=1, doc=DOC,
            covers=(cls + '.movewith',))
    def test(t):
        parent(t, speed=96)
        rider(t, cls)
        t.brush(cls, size=(16, 100, 100), at=(-40, -100, 0), tex=TEX[cls], targetname='kid2', movewith='p', spawnflags='1')
        for n in ('kid', 'kid2'):
            t.point('trigger_relay', targetname='rm_' + n, killtarget=n)
        t.teleport('player1', (-200, 0, 0))
        t.wait(0.3)
        t.snap('a', 'p', 'origin')
        t.fire('p')
        t.wait(0.8)
        t.mark('kill')
        t.fire('rm_kid')
        t.fire('rm_kid2')
        t.wait(1.8)
        t.snap('b', 'p', 'origin')
        t.expect.moved('a', 'b', 'p', (192, 0, 0), tol=0.1)
        for n in ('kid', 'kid2'):
            t.expect.removed(n, count=1, after='kill')
        t.look('player1', 0, 0)
        t.walk('player1', FAST, 0, 1.8)
        t.snap('free', 'player1', 'origin')
        x_of(t, 'free', 'player1', 110, op='>')
    test.__name__ = 'kill_riding_' + cls
    return test


for _cls in SWITCHED:
    on_the_way(_cls)
    turning(_cls)
    kill_riding(_cls)


def caught_riding(cls):
    @S.test('%s: switched on around a player during the ride, it goes on, with the player beside it' % cls, players=1,
            doc=DOC, covers=(cls + '.movewith',))
    def test(t):
        parent(t, speed=96)
        rider(t, cls, off=True)
        t.teleport('player1', (-9, 0, 0))
        t.wait(0.3)
        t.snap('a', 'p', 'origin')
        t.snap('a', 'player1', 'kv:health')
        t.fire('p')
        t.wait(0.8)
        t.fire('kid')               # its middle is about 10 behind the player's
        t.wait(5.0)                 # a brush that pushes a player may hold the ride for 0.1 s, a few times over
        t.snap('end', 'p', 'origin')
        t.snap('end', 'player1', 'origin', 'kv:health')
        t.expect.moved('a', 'end', 'p', (192, 0, 0), tol=0.1)
        x_of(t, 'end', 'player1', 96 + 24, tol=6)
        t.expect.same('a', 'end', 'player1', 'kv:health')
    test.__name__ = 'caught_riding_' + cls
    return test


for _cls in ('func_playerclip',):
    caught_riding(_cls)


@S.test('func_monsterclip: switched on around a monster with MonsterClip during the ride, it holds its parent until it is '
        'off again', players=1, doc=DOC, covers=('func_monsterclip.movewith',))
def monster_caught_riding(t):
    parent(t, speed=96)
    rider(t, 'func_monsterclip', off=True)
    scientist(t, 'clipped', (-19, 0, 0), SF_MONSTERCLIP)
    t.teleport('player1', (0, -200, 0))
    t.flags('player1', '+FL_NOTARGET')
    t.wait(1.0)
    t.snap('a', 'p', 'origin')
    t.fire('p')
    t.wait(0.8)
    t.fire('kid')
    t.wait(1.0)
    t.snap('on1', 'p', 'origin')
    t.wait(1.0)
    t.snap('on2', 'p', 'origin')
    t.fire('kid')
    t.wait(2.5)
    t.snap('end', 'p', 'origin')
    t.flags('player1', '-FL_NOTARGET')
    t.expect.moved('on1', 'on2', 'p', (0, 0, 0), tol=0.5)
    t.expect.moved('a', 'end', 'p', (192, 0, 0), tol=0.1)


# ------------------------------------------------------------------------------------------------ func_wall_toggle

for _cls in ('func_wall_toggle',):
    on_the_way(_cls)
    turning(_cls)
    kill_riding(_cls)
    caught_riding(_cls)


def deck(cls, off, again):
    @S.test('%s%s: a floor of it carries %s' % (
            cls, ', off when the map starts and switched on' if off else '',
            'a player on after it was off and on again during the ride' if again else
            'a player, a scientist and a func_pushable'),
            players=1, doc=DOC, covers=(cls + '.movewith',) + ((cls + ':1',) if off else ()))
    def test(t):
        parent(t, speed=96)
        rider(t, cls, size=(160, 200, 16), at=(-130, 0, 0), off=off)
        t.teleport('player1', (-200, -200, 0))
        t.wait(0.2)
        if off:
            t.fire('kid')
            t.wait(0.1)
        t.teleport('player1', (-130, 0, 16.1))
        riders = ['player1']
        if not again:
            scientist(t, 'sci', (-130, -60, 24))
            t.brush('func_pushable', size=(32, 32, 32), at=(-130, 60, 24), tex=METAL, targetname='box', origin=True)
            riders += ['sci', 'box']
            if off:         # they have fallen to the ground and stand in the brush: onto it from above
                t.teleport('sci', (-130, -60, 24))
                t.teleport('box', (-130, 60, 40))
                for n in ('sci', 'box'):
                    t.flags(n, '-FL_ONGROUND')
        t.wait(1.0)
        for n in riders:
            t.snap('a', n, 'origin')
        t.fire('p')
        t.wait(0.8)
        if again:
            t.fire('kid')
            t.wait_frames(2)
            t.snap('gone', 'kid', 'solid', 'origin')
            t.snap('gone', 'p', 'origin')
            t.fire('kid')
            t.expect.distance('gone', 'kid', 'p', 0, 0.05, flat=False)
        t.wait(2.0)
        for n in riders:
            t.snap('b', n, 'origin')
            t.expect.moved('a', 'b', n, (192, 0, 0), tol=8)
        t.expect.value('b', 'player1', 'origin.z', t._abs((0, 0, 16 + 36))[2], tol=0.5)
    test.__name__ = 'deck_%s_%d%d' % (cls, off, again)
    return test


for _off, _again in ((True, False), (False, False), (False, True), (True, True)):
    deck('func_wall_toggle', _off, _again)


@S.test('func_wall_toggle, off when the map starts and switched on: a player pinned against a wall holds its parent, which '
        'goes on when they have left', players=1, doc=DOC, covers=('func_wall_toggle.movewith', 'func_wall_toggle:1'))
def toggle_blocked(t):
    parent(t, speed=96)
    rider(t, 'func_wall_toggle', off=True)
    t.brush('func_wall', size=(16, 200, 200), at=(60, 0, 0))        # its face at 52: a player's middle comes to 36
    t.teleport('player1', (0, 0, 0))
    t.fire('kid')
    t.wait(0.3)
    t.snap('a', 'p', 'origin')
    t.fire('p')
    t.wait(2.0)
    t.snap('held1', 'p', 'origin')
    t.wait(0.7)
    for n in ('p', 'kid', 'player1'):
        t.snap('held2', n, 'origin')
    t.teleport('player1', (-200, 0, 0))
    t.wait(2.0)
    for n in ('p', 'kid'):
        t.snap('end', n, 'origin')
    x_of(t, 'held2', 'player1', 36, tol=2)
    t.expect.value('held2', 'p', 'origin.x', 109, op='<')       # its face at -88 + 108 = 20
    t.expect.value('held2', 'p', 'origin.x', 80, op='>')
    t.expect.distance('held2', 'kid', 'p', 0, 25)
    for n in ('p', 'kid'):
        t.expect.value('end', n, 'origin.x', 192, tol=0.1)


@S.test('func_wall_toggle, off when the map starts and switched on during the ride: the players\' games get it on its parent, '
        'as a func_wall there', players=1, doc=DOC, covers=('func_wall_toggle.movewith', 'func_wall_toggle:1'))
def toggle_drawn(t):
    parent(t, speed=96)
    rider(t, 'func_wall_toggle', size=(32, 32, 32), at=(-96, 0, 0), off=True)
    t.brush('func_wall', size=(32, 32, 32), at=(-96, 60, 0), tex=METAL, targetname='wall', movewith='p')
    t.teleport('player1', (-200, -100, 0), yaw=45)
    t.wait(0.5)
    t.snap('off', 'kid', 'fullpack:player1')
    t.fire('p')
    t.wait(0.8)
    t.fire('kid')
    t.wait(0.3)
    fields = ('fullpack_iuser4:player1', 'fullpack_origin:player1', 'fullpack_effects:player1')
    for lab in ('on', 'end'):
        for n in ('kid', 'wall'):
            t.snap(lab, n, *fields)
            t.expect.value(lab, n, 'fullpack_iuser4:player1', 0, op='>')        # placed on the parent by the client
            t.expect.value(lab, n, 'fullpack_origin:player1', [0, 0, 0])        # and there where it was built
            t.expect.value(lab, n, 'fullpack_effects:player1', 0)
        t.wait(1.5)
    t.expect.value('off', 'kid', 'fullpack:player1', -1)
