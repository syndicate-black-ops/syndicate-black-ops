"""Brush entities in more BSP leaves than the engine keeps of one (48, MAX_ENT_LEAFS; src/dlls/entity_leafs.cpp): a
player gets one only if his PVS reaches a leaf it is in, as with every smaller entity. The engine's own test finds a
big entity visible as soon as anything under the BSP node around it is.

Each test room is two high halls full of pillars, west and east, and a low room between them, all closed off from
each other. The big entity has a part high up in each hall: the box around both passes over the low room, through
solid ground. fullpack:player1 is what the player's next update holds of an entity: -1 not sent, else its renderfx."""

from etest import Suite

SUITE = Suite('big_brushes', 'brush entities in more than 48 BSP leaves: sent only to who can see them', players=1)
S = SUITE
DOC = 'dev/ENTITY_TESTS.md'
SENT = 'fullpack:player1'
SIZE = (512, 512, 1024)

LOW = (0, -200, 0)          # in the low room
WEST = (-184, -236, 0)      # on the floor of the west hall
EAST = (184, -236, 0)       # and of the east hall
PART = (120, 480, 8)        # the big entity's part in each hall ...
UP = 600                    # ... at this height


def halls(t):
    """The room's inner walls, the ground over the low room and the pillars. The compiler fills a closed off space
    without a point entity: each hall has one."""
    parts = [((16, 512, 1024), (104, 0, 0)), ((192, 512, 768), (0, 0, 256))]
    for side in (-1, 1):
        parts += [((8, 8, 1024), (side * x, y, 0)) for x in (136, 184, 232) for y in (-200, -120, -40, 40, 120, 200)]
    t.brush('func_group', size=(16, 512, 1024), at=(-104, 0, 0), parts=parts)
    t.point('info_target', targetname='west', at=WEST)
    t.point('info_target', targetname='east', at=EAST)


def big(t, classname, **kv):
    return t.brush(classname, size=PART, at=(-184, 0, UP), parts=((PART, (184, 0, UP)),), targetname='big', **kv)


def lobby(t):
    """The lobby's floor center (0 0 0), relative to the test room."""
    x0, y0, _z0, x1, y1, _z1 = t.room
    return (-(x0 + x1) / 2, -(y0 + y1) / 2, 0)


@S.test('the leaves found for every entity the engine knows all leaves of are the engine\'s own; for the bigger ones the '
        'answer for their BSP node is the engine\'s for each leaf', players=1, size=SIZE, doc=DOC)
def as_the_engine(t):
    halls(t)
    for i, (sx, sy, sz) in enumerate(((16, 16, 16), (64, 64, 64), (100, 100, 300), (40, 200, 40), (120, 80, 8))):
        t.brush('func_wall', size=(sx, sy, sz), at=(-184, -150 + 60 * i, 40 + 100 * i))
        t.brush('func_illusionary', size=(sx, sy, sz), at=(184, 150 - 60 * i, 20 + 130 * i))
    t.console('test_leafs 4')           # and the other tests' four big ones are in more leaves than the engine keeps
    t.expect.console('test_leafs: ok')


@S.test('one that stands still goes to a player in a hall with a part of it, not to one in the low room under its box '
        'or in the lobby', players=1, size=SIZE, doc=DOC, covers=('func_wall',))
def stands_still(t):
    halls(t)
    big(t, 'func_wall')
    t.fullpack('player1')
    t.teleport('player1', LOW)
    t.wait(1.3)
    t.snap('low', 'big', SENT)
    t.teleport('player1', WEST)
    t.wait(0.1)
    t.snap('west', 'big', SENT)
    t.teleport('player1', lobby(t))
    t.wait(0.1)
    t.snap('lobby', 'big', SENT)
    t.expect.value('low', 'big', SENT, -1)
    t.expect.value('west', 'big', SENT, 0)
    t.expect.value('lobby', 'big', SENT, -1)


@S.test('a door: sent from the moment its box comes into the low room, still sent after it has rested there, and no '
        'longer once it is back up', players=1, size=SIZE, doc=DOC, covers=('func_door',))
def moves(t):
    halls(t)
    big(t, 'func_door', angles='90 0 0', speed='500', lip='-492', wait='-1', spawnflags='32')
    t.fullpack('player1')
    t.teleport('player1', LOW)
    t.wait(1.3)
    t.snap('up', 'big', SENT, 'origin')
    t.fire('big')
    t.wait(0.9)
    t.snap('comes', 'big', SENT, 'origin')
    t.wait(0.5)
    t.snap('down', 'big', SENT, 'origin')
    t.wait(1.5)
    t.snap('rests', 'big', SENT, 'origin')
    t.fire('big')
    t.wait(2.5)
    t.snap('back', 'big', SENT, 'origin')
    t.expect.value('up', 'big', SENT, -1)
    t.expect.moved('up', 'down', 'big', delta=(0, 0, -500), tol=2)
    for label in ('comes', 'down', 'rests'):
        t.expect.value(label, 'big', SENT, 0)
    t.expect.moved('up', 'back', 'big', delta=(0, 0, 0), tol=2)
    t.expect.value('back', 'big', SENT, -1)


@S.test('a movewith child in the low room is sent with its own place while its big parent is not sent, and placed on '
        'the parent once that is', players=1, size=SIZE, doc=DOC, covers=('func_wall.movewith',))
def movewith_parent(t):
    halls(t)
    big(t, 'func_door', angles='90 0 0', speed='500', lip='-492', wait='-1', spawnflags='32')
    t.brush('func_wall', size=(32, 32, 32), at=(0, 100, 20), targetname='kid', movewith='big')
    t.brush('func_wall', size=(32, 32, 32), at=(0, 160, 520), targetname='high', movewith='big')
    t.fullpack('player1')
    t.teleport('player1', LOW)
    t.wait(1.3)
    t.snap('up', 'big', SENT)
    t.snap('up', 'kid', SENT, 'fullpack_iuser4:player1')
    t.snap('up', 'high', SENT)
    t.fire('big')
    t.wait(2.5)
    t.snap('down', 'big', SENT)
    t.snap('down', 'high', SENT, 'fullpack_iuser4:player1')
    t.expect.value('up', 'big', SENT, -1)
    t.expect.value('up', 'kid', SENT, 0)
    t.expect.value('up', 'kid', 'fullpack_iuser4:player1', 0)
    t.expect.value('up', 'high', SENT, -1)
    t.expect.value('down', 'big', SENT, 0)
    t.expect.value('down', 'high', SENT, 0)
    t.expect.value('down', 'high', 'fullpack_iuser4:player1', 0, op='>')


@S.test('a turned one can reach out of its box: the engine\'s answer for it', players=1, size=SIZE, doc=DOC,
        covers=('func_rotating',))
def turned(t):
    halls(t)
    big(t, 'func_rotating', origin=True, speed='100', spawnflags='64')
    t.fullpack('player1')
    t.teleport('player1', LOW)
    t.wait(1.3)
    t.snap('still', 'big', SENT)
    t.fire('big')
    t.wait(0.5)
    t.fire('big')
    t.wait(1.5)
    t.snap('turned', 'big', SENT, 'angles')
    t.expect.value('still', 'big', SENT, -1)
    t.expect.value('turned', 'big', SENT, 0)
