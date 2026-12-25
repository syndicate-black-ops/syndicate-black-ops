"""Featureful fixes ported in feat/featureful-2026-12-24 (halflife-featureful's releases of December 2026): func_ladder
with an origin brush or a moving parent, trigger_camera that ends on its path, a scoped weapon's zoom under a camera,
the size of an object hint. The tests that name no fix prove what SBO already had right."""

from etest import Suite

SUITE = Suite('featureful_fixes2', 'Featureful fixes: moved ladders, a camera that ends on its path, zoom under a '
              'camera, object hint sizes', players=1)
S = SUITE
SPRITE = 'sprites/hud_brackets.spr'


# ------------------------------------------------------------------------------------------------------- func_ladder

def climb(t, x, y, yaw):
    """player1 walks into the ladder in front of (x, y) looking up it, climbs 1.5 s, then jumps off."""
    t.point('info_target', targetname='foot', at=(x, y, 0))
    t.teleport('player1', (x, y, 0), yaw=yaw)
    t.look('player1', -45, yaw)
    t.wait(0.5)
    t.walk('player1', 200, 0, 1.5, '+forward')
    t.snap('up', 'player1', 'origin')
    t.snap('up', 'foot', 'origin')
    t.walk('player1', 0, 0, 0.5, '+jump')
    t.snap('jumped', 'player1', 'origin')
    t.teleport('player1', (0, 0, 0))
    t.wait(0.5)
    t.expect.distance('up', 'player1', 'foot', 136, 400, flat=False)
    t.expect.moved('up', 'jumped', 'player1', min_dist=20)


def wall_ladder(t, side, origin):
    """A 4-unit ladder on a wall, to the north (side 1) or south (-1) of the room's middle."""
    t.brush('func_wall', size=(128, 16, 240), at=(0, side * 104, 0))
    t.brush('func_ladder', size=(64, 4, 240), at=(0, side * 94, 0), targetname='lad', origin=origin)


@S.test('func_ladder without an origin brush (control): the player climbs it and jumps off', players=1,
        covers=('func_ladder',))
def ladder_plain(t):
    wall_ladder(t, 1, False)
    climb(t, 0, 40, 90)


@S.test('func_ladder with an origin brush, on the north wall: the player climbs it and jumps off, as without one '
        '(Featureful 0d510a67: he stuck to its foot)', players=1, covers=('func_ladder',))
def ladder_origin_north(t):
    wall_ladder(t, 1, True)
    climb(t, 0, 40, 90)


@S.test('func_ladder with an origin brush, on the south wall: climbed the same way (Featureful 0d510a67)',
        players=1, covers=('func_ladder',))
def ladder_origin_south(t):
    wall_ladder(t, -1, True)
    climb(t, 0, -40, 270)


@S.test('func_ladder with movewith: its parent moves it 150 units along the wall, the player climbs it there '
        '(Featureful 0d510a67)', doc='MOVEWITH.md', players=1, covers=('func_ladder', 'func_ladder.movewith'))
def ladder_movewith(t):
    t.brush('func_wall', size=(400, 16, 240), at=(0, 104, 0))
    t.brush('func_door', size=(32, 32, 32), at=(-150, -200, 0), targetname='door', angles='0 0 0', speed='200',
            lip=str(32 - 150), wait='-1')
    t.brush('func_ladder', size=(64, 4, 240), at=(-150, 94, 0), targetname='lad', movewith='door')
    t.wait(0.3)
    t.fire('door')
    t.wait(1.5)
    climb(t, 0, 40, 90)


@S.test('func_ladder with movewith and Axis locks 2 (X): its parent moves 150 units along X, the ladder stays where it '
        'was, and the player climbs it there', doc='MOVEWITH.md', players=1,
        covers=('func_ladder', 'func_ladder.movewith', 'func_ladder.parentflags'))
def ladder_axis_lock(t):
    t.brush('func_wall', size=(400, 16, 240), at=(0, 104, 0))
    t.brush('func_door', size=(32, 32, 32), at=(-150, -200, 0), targetname='door', angles='0 0 0', speed='200',
            lip=str(32 - 150), wait='-1')
    t.brush('func_ladder', size=(64, 4, 240), at=(-100, 94, 0), targetname='lad', movewith='door', parentflags='2')
    t.wait(0.3)
    t.snap('before', 'door', 'origin')
    t.snap('before', 'lad', 'origin')
    t.fire('door')
    t.wait(1.5)
    t.snap('after', 'door', 'origin')
    t.snap('after', 'lad', 'origin')
    t.expect.moved('before', 'after', 'door', delta=(150, 0, 0))
    t.expect.moved('before', 'after', 'lad', delta=(0, 0, 0))
    climb(t, -100, 40, 90)


# ---------------------------------------------------------------------------------------------------- trigger_camera

def path_camera(t, **kv):
    t.point('info_target', targetname='look', at=(0, 200, 40))
    t.point('path_corner', targetname='c1', at=(-200, -100, 100), target='c2', speed='100')
    t.point('path_corner', targetname='c2', at=(200, -100, 100), target='c1', speed='100')
    t.point('info_target', targetname='offt')
    t.point('trigger_camera', targetname='cam', at=(-200, -100, 100), target='look', moveto='c1', speed='100',
            acceleration='500', deceleration='500', m_iszTurnedOffTarget='offt', **kv)


@S.test('trigger_camera turned off (triggerstate Off) while it moves along its path: "Target when turned off" fires '
        'once (SBO already had it right), and the camera stands still from then on (Featureful 17936bc9: it flew on)',
        players=1, covers=('trigger_camera', 'trigger_camera.m_iszTurnedOffTarget', 'trigger_camera.moveto'))
def camera_turned_off(t):
    path_camera(t, wait='10', spawnflags='4')
    t.fire('cam', activator='player1')
    t.wait(1.0)
    t.snap('moving', 'cam', 'velocity')
    t.mark('off')
    t.fire('cam', activator='player1', use='off')
    t.wait(0.2)
    t.snap('a', 'cam', 'origin')
    t.wait(2.0)
    t.snap('b', 'cam', 'origin')
    t.expect.value('moving', 'cam', 'velocity.x', 50, op='>')
    t.expect.used('offt', count=1, after='off')
    t.expect.moved('a', 'b', 'cam', delta=(0, 0, 0), tol=1)


@S.test('trigger_camera whose hold time ends on its path: "Target when turned off" fires once, and the camera stands '
        'still from then on (Featureful 17936bc9)',
        players=1, covers=('trigger_camera', 'trigger_camera.m_iszTurnedOffTarget', 'trigger_camera.wait'))
def camera_hold_time_ends(t):
    path_camera(t, wait='1', spawnflags='4')
    t.mark('on')
    t.fire('cam', activator='player1')
    t.wait(1.3)
    t.snap('a', 'cam', 'origin')
    t.wait(2.0)
    t.snap('b', 'cam', 'origin')
    t.expect.used('offt', count=1, after='on')
    t.expect.moved('a', 'b', 'cam', delta=(0, 0, 0), tol=1)


def zoom_under_camera(t, weapon, first):
    """player1 zooms `weapon` (SetFOV `first`), a camera without Freeze Player takes his view for 1.5 s: the zoom ends,
    his second attack does not zoom while the camera has the view, and afterwards it starts at the first step."""
    t.point(weapon, at=(-150, -150, 0))
    t.point('info_target', targetname='look', at=(0, 200, 40))
    t.point('trigger_camera', targetname='cam', at=(-200, -100, 100), target='look', wait='1.5', spawnflags='0')
    t.teleport('player1', (-150, -150, 0), yaw=90)
    t.wait(1.0)
    t.cmd('player1', weapon)
    t.wait(1.5)
    t.mark('zoom')
    t.move('player1', 0, 0, 5, '+attack2')
    t.wait(1.2)
    t.mark('cam')
    t.fire('cam', activator='player1')
    t.wait(0.5)
    t.mark('under')
    t.move('player1', 0, 0, 5, '+attack2')
    t.wait(1.8)
    t.mark('again')
    t.move('player1', 0, 0, 5, '+attack2')
    t.wait(0.7)
    t.cmd('player1', 'weapon_warhammer')      # away: the next test starts without the zoom
    t.wait(0.5)
    t.expect.msg('SetFOV', to='player1', fields={'fov': first}, count=1, after='zoom', until='cam')
    t.expect.msg('SetFOV', to='player1', fields={'fov': 0}, min=1, after='cam', until='under')
    t.expect.msg('SetFOV', to='player1', count=0, after='under', until='again')
    t.expect.msg('SetFOV', to='player1', fields={'fov': first}, count=1, after='again')


@S.test('a zoomed weapon_nm33 when a trigger_camera takes the view: the zoom ends, there is no zoom under the camera, '
        'and the next one is the first step again (Featureful b64db37b)', players=1,
        covers=('trigger_camera', 'weapon_nm33'))
def zoom_nm33(t):
    zoom_under_camera(t, 'weapon_nm33', 20)


@S.test('the same with weapon_sw (Featureful b64db37b)', players=1, covers=('trigger_camera', 'weapon_sw'))
def zoom_sw(t):
    zoom_under_camera(t, 'weapon_sw', 30)


@S.test('the same with weapon_federal (Featureful b64db37b)', players=1, covers=('trigger_camera', 'weapon_federal'))
def zoom_federal(t):
    zoom_under_camera(t, 'weapon_federal', 30)


# ------------------------------------------------------------------------------------------------------- object hints

@S.test('objecthint on a weapon on the floor: the hint is as large as the box the player picks it up by, not a point '
        '(Featureful 1fa4f1af, e454af3b)', doc='OBJECT_HINTS.md', players=1,
        covers=('weapon_rpg', 'weapon_rpg.objecthint=pickup'))
def hint_weapon(t):
    t.point('weapon_rpg', at=(0, 100, 0), objecthint='pickup', targetname='w')
    t.teleport('player1', (0, -60, 0), yaw=90)
    t.look('player1', 15, 90)
    t.wait(1.0)
    t.mark('m')
    t.wait(0.5)
    t.expect.msg('ObjectHint', to='player1', min=3, fields={'sprite': SPRITE, 'size': [48, 48, 16]}, after='m')


# (a brush's box is 1 unit larger on each side than the brush: 48 x 8 x 24 is 50 x 10 x 26)

@S.test('objecthint on a func_button: the hint has the size of the brush (SBO already had it right)',
        doc='OBJECT_HINTS.md', players=1, covers=('func_button', 'func_button.objecthint=button'))
def hint_brush(t):
    t.brush('func_button', size=(48, 8, 24), at=(0, 16, 48), spawnflags='1', wait='1', objecthint='button')
    t.teleport('player1', (0, -24, 0), yaw=90)
    t.look('player1', 0, 90)
    t.wait(0.5)
    t.mark('m')
    t.wait(0.5)
    t.expect.msg('ObjectHint', to='player1', min=3, fields={'flags': 1, 'size': [50, 10, 26]}, after='m')


@S.test('objecthint on a func_door_rotating turned by 45 degrees: the hint keeps the size of the brush, not of the '
        'large box around the turned one (Featureful e454af3b; SBO already had it right)', doc='OBJECT_HINTS.md',
        players=1, covers=('func_door_rotating', 'func_door_rotating.objecthint=button'))
def hint_turned_brush(t):
    t.brush('func_door_rotating', targetname='door', size=(128, 8, 96), at=(0, 100, 0), tex='666MURMETAL', origin=True,
            speed='360', distance='45', wait='-1', objecthint='button')
    t.wait(0.3)
    t.fire('door', use='on')
    t.wait(0.6)
    t.snap('open', 'door', 'angles')
    t.teleport('player1', (0, -100, 0), yaw=90)
    t.look('player1', 0, 90)
    t.wait(0.3)
    t.mark('m')
    t.wait(0.5)
    t.expect.value('open', 'door', 'angles.y', 45, tol=0.5)
    t.expect.msg('ObjectHint', to='player1', min=3, fields={'flags': 0, 'size': [130, 10, 98]}, after='m')
