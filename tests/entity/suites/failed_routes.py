"""Ways around that a monster did not find (monsters.cpp, RouteFailed): a monster that can't get to its enemy searches
the way around again after 3 s, or when something has changed: it or its enemy is a step away, the enemy is another one,
the straight way is blocked at another place, or a door, a wall or a breakable of the map made way. With something in one
of the ways that can move away (whatever is no brush, a train, what hangs on one) it searches every time. The straight way
is tried every time.

A fence that no monster can step over divides each room, with a gap beside the straight way. t.route: the monster looks
for a way to a mark on the other side, as its schedules do: route 1 found, 0 not; ways_searched, ways_known: how often
it has searched a way around so far, and how often it knew that there is none. The last three tests are under water: a
monster that swims checks its ways in a function of its own (flyingmonster.cpp, CheckLocalMove)."""

from etest import Suite

SUITE = Suite('failed_routes', 'Monsters: a way around that was not found is not searched again at once', players=1)
S = SUITE
DOC = 'dev/ENTITY_TESTS.md'
SIZE = (512, 512, 192)

HOME = (0, 150, 0)
GOAL = (0, -150, 0)
GAP = 160               # the middle of the gap, 120 wide
FENCE = (16, 48)        # thick and high


def fence(t, gap=GAP):
    left, right = 256 + gap - 60, 256 - gap - 60
    t.brush('func_group', size=(left,) + FENCE, at=(left / 2 - 256, 0, 0),
            parts=(((right,) + FENCE, (256 - right / 2, 0, 0)),))


def gate(t, classname='func_wall', at=GAP, **kv):
    t.brush(classname, size=(120,) + FENCE, at=(at, 0, 0), targetname='gate', **kv)


def monster(t, name='mon', at=HOME):
    """A monster with a name waits for its trigger: it stays and looks for no way of its own."""
    t.point('monster_zombie', targetname=name, at=at, angles='0 270 0')


def room(t):
    fence(t)
    monster(t)
    t.point('info_target', targetname='goal', at=GOAL)


def counts(t, label, route, searched, known):
    t.expect.value(label, 'mon', 'route', route)
    t.expect.value(label, 'mon', 'ways_searched', searched)
    t.expect.value(label, 'mon', 'ways_known', known)


@S.test('a way around that is not there is searched once in 3 s', size=SIZE, doc=DOC)
def once(t):
    room(t)
    gate(t)
    t.wait(0.5)
    t.route('first', 'mon', 'goal')
    for i in range(5):
        t.wait(0.5)
        t.route('again%d' % i, 'mon', 'goal')
    t.wait(0.8)
    t.route('later', 'mon', 'goal')
    counts(t, 'first', 0, 1, 0)
    counts(t, 'again0', 0, 1, 1)
    counts(t, 'again4', 0, 1, 5)
    counts(t, 'later', 0, 2, 5)


@S.test('with the gap open the way around is found', size=SIZE, doc=DOC)
def gap_open(t):
    room(t)
    t.wait(0.5)
    t.route('open', 'mon', 'goal')
    counts(t, 'open', 1, 1, 0)


OPENS = {       # class: its keys, seconds until it is open
    'func_wall_toggle': ({}, 0.1),
    'func_door': (dict(angles='-90 0 0', speed='200', lip='-40', wait='-1'), 1.0),
    'func_door_rotating': (dict(distance='90', speed='180', wait='-1', origin=(GAP + 60, 0, 24)), 1.0),
    'func_breakable': (dict(health='1', material='1'), 0.1),
    'func_wall': ({}, 0.1),         # removed
}


def opens(classname):
    kv, seconds = OPENS[classname]

    @S.test('%s: the way around is searched again as soon as it has made way' % classname, size=SIZE, doc=DOC,
            covers=(classname,))
    def case(t):
        room(t)
        gate(t, classname, **kv)
        t.point('trigger_relay', targetname='remove', killtarget='gate')
        t.wait(0.5)
        t.route('shut', 'mon', 'goal')
        t.wait(0.2)
        t.route('known', 'mon', 'goal')
        t.fire('remove' if classname == 'func_wall' else 'gate')
        t.wait(seconds)
        t.route('open', 'mon', 'goal')
        counts(t, 'shut', 0, 1, 0)
        counts(t, 'known', 0, 1, 1)
        counts(t, 'open', 1, 2, 1)
    case.__name__ = 'opens_' + classname


for _c in OPENS:
    opens(_c)


@S.test('a func_train that goes on from its path_corners changes nothing until it stays at the last', size=SIZE,
        doc=DOC, covers=('func_train',))
def train(t):
    room(t)
    gate(t)
    for i, x in enumerate((-200, -100, 0)):
        t.point('path_corner', targetname='c%d' % i, at=(x, -220, 40), target='c%d' % (i + 1) if i < 2 else None)
    t.brush('func_train', size=(32, 32, 32), at=(-200, -220, 24), targetname='train', target='c0', speed='100', dmg='0')
    t.wait(0.5)
    t.fire('train')
    t.wait(0.1)
    t.route('leaves', 'mon', 'goal')
    t.wait(1.5)
    t.route('passed', 'mon', 'goal')        # it is past the second corner
    t.wait(1.0)
    t.snap('stays', 'train', 'velocity')
    t.route('stays', 'mon', 'goal')
    counts(t, 'leaves', 0, 1, 0)
    counts(t, 'passed', 0, 1, 1)
    t.expect.value('stays', 'train', 'velocity', (0, 0, 0))
    counts(t, 'stays', 0, 2, 1)


@S.test('another enemy, an enemy or a monster 20 units away from where he was: searched again; 10 units: not', size=SIZE,
        doc=DOC)
def changes(t):
    room(t)
    gate(t)
    t.point('info_target', targetname='other', at=GOAL)
    t.wait(0.5)
    t.route('first', 'mon', 'goal')
    t.route('other', 'mon', 'other')
    t.teleport('other', (10, -150, 0))
    t.route('near', 'mon', 'other')
    t.teleport('other', (-20, -150, 0))
    t.route('far', 'mon', 'other')
    t.teleport('mon', (10, 150, 0))
    t.route('shift', 'mon', 'other')
    t.teleport('mon', (-20, 150, 0))
    t.route('step', 'mon', 'other')
    counts(t, 'first', 0, 1, 0)
    counts(t, 'other', 0, 2, 0)
    counts(t, 'near', 0, 2, 1)
    counts(t, 'far', 0, 3, 1)
    counts(t, 'shift', 0, 3, 2)
    counts(t, 'step', 0, 4, 2)


@S.test('a monster comes into the straight way, nearer than the fence: the ways around start there, searched at once and '
        'found', size=SIZE, doc=DOC)
def nearer(t):
    t.brush('func_group', size=(336, 8, 48), at=(-88, 0, 0), parts=(((100, 8, 48), (206, 0, 0)),))      # a gap from 80 to 156
    monster(t, 'mon', (0, 200, 0))
    monster(t, 'guard', (-220, 200, 0))
    t.point('info_target', targetname='goal', at=(0, -200, 0))
    t.wait(0.5)
    t.route('first', 'mon', 'goal')
    t.wait(0.2)
    t.route('again', 'mon', 'goal')
    t.teleport('guard', (0, 64, 0))
    t.wait(0.1)
    t.route('near', 'mon', 'goal')
    counts(t, 'first', 0, 1, 0)
    counts(t, 'again', 0, 1, 1)
    counts(t, 'near', 1, 2, 1)


@S.test('a monster in the straight way, the ways around fail at a wall: searched every time, found when it has walked on',
        size=SIZE, doc=DOC)
def ahead(t):
    t.brush('func_group', size=(200, 8, 48), at=(-156, 136, 0), parts=(((200, 8, 48), (156, 136, 0)),))     # a doorway
    monster(t, 'mon', (0, 200, 0))
    monster(t, 'guard', (0, 112, 0))
    t.point('info_target', targetname='goal', at=(0, -200, 0))
    t.wait(0.5)
    t.route('first', 'mon', 'goal')
    t.wait(0.2)
    t.route('again', 'mon', 'goal')
    t.teleport('guard', (0, -32, 0))
    t.wait(0.1)
    t.route('on', 'mon', 'goal')
    counts(t, 'first', 0, 1, 0)
    counts(t, 'again', 0, 2, 0)
    counts(t, 'on', 1, 3, 0)


def leaves(name, build, away, detour, classname):
    @S.test('%s in the gap: the way around is searched every time, found as soon as it is gone%s'
            % (name, ' (Move)' if detour else ''), size=SIZE, doc=DOC, covers=(classname,))
    def case(t):
        room(t)
        build(t)
        t.wait(0.5)
        t.route('first', 'mon', 'goal', detour=detour)
        t.wait(0.2)
        t.route('again', 'mon', 'goal', detour=detour)
        away(t)
        t.wait(0.1)
        t.route('gone', 'mon', 'goal', detour=detour)
        counts(t, 'first', 0, 1, 0)
        counts(t, 'again', 0, 2, 0)
        counts(t, 'gone', 1, 3, 0)
    case.__name__ = 'leaves_%s%s' % (name.replace(' ', '_'), '_move' if detour else '')


def removed(build):
    def wrap(t):
        build(t)
        t.point('trigger_relay', targetname='remove', killtarget='gate')
    return wrap


def model(classname, **kv):
    def build(t):
        t.point(classname, targetname='gate', at=(GAP, 0, 0), model='models/crate_steps.mdl', angles='0 90 0', **kv)
    return build


def turner(classname, **kv):
    return lambda t: gate(t, classname, origin=(GAP, 0, 24), **kv)


def crate(t):
    t.brush('func_pushable', size=(118, 32, 48), at=(GAP, 0, 0), targetname='gate', health='0')


def vehicle(classname, path='path_track'):
    def build(t):
        t.brush(classname, size=(118, 32, 48), at=(GAP, 0, 0), origin=True, targetname='gate', target='p1', speed='0')
        t.point(path, at=(GAP, 0, 24), targetname='p1', target='p2')
        t.point(path, at=(GAP, -170, 24), targetname='p2')
    return build


def carried(t):
    t.brush('func_train', size=(32, 32, 32), at=(-200, -60, 0), origin=True, targetname='car', target='c0', speed='0')
    t.point('path_corner', at=(-200, -60, 16), targetname='c0')
    gate(t, movewith='car')


remove = lambda t: t.fire('remove')
LEAVES = (
    ('a monster', removed(lambda t: monster(t, 'gate', (GAP, 0, 0))), remove, 'monster_zombie'),
    ('a crate', crate, lambda t: t.teleport('gate', (0, -170, 0)), 'func_pushable'),    # a brush entity's origin is its offset
    ('a vehicle', vehicle('func_vehicle'), lambda t: t.teleport('gate', (GAP, -170, 24)), 'func_vehicle'),
    ('a track train', vehicle('func_tracktrain'), lambda t: t.teleport('gate', (GAP, -170, 24)), 'func_tracktrain'),
    ('a train', vehicle('func_train', 'path_corner'), lambda t: t.teleport('gate', (GAP, -170, 24)), 'func_train'),
    ('a wall on a train', carried, lambda t: t.teleport('car', (-200, -230, 16)), 'func_wall'),
    ('a model', removed(model('env_model', spawnflags='8', m_iszSequence_On='idle')), remove, 'env_model'),
    ('a turning brush', removed(turner('func_rotating', speed='50')), remove, 'func_rotating'),
    ('a pendulum', removed(turner('func_pendulum', speed='50', distance='45')), remove, 'func_pendulum'),
    ('a wheel', removed(turner('momentary_rot_button', distance='90', spawnflags='1')), remove, 'momentary_rot_button'),
)
for _n, _b, _a, _c in LEAVES:
    leaves(_n, _b, _a, False, _c)
leaves(LEAVES[0][0], LEAVES[0][1], remove, True, 'monster_zombie')


@S.test('the straight way is tried every time: free as soon as the monster in it is gone', size=SIZE, doc=DOC)
def straight(t):
    fence(t, 0)
    monster(t)
    monster(t, 'guard', (0, 0, 0))
    t.point('info_target', targetname='goal', at=GOAL)
    t.point('trigger_relay', targetname='remove', killtarget='guard')
    t.wait(0.5)
    t.route('first', 'mon', 'goal')
    t.fire('remove')
    t.wait(0.1)
    t.route('free', 'mon', 'goal')
    counts(t, 'first', 0, 1, 0)
    counts(t, 'free', 1, 1, 0)


@S.test('on its way (Move): no way around what is in the way: not searched again at once, found once the gate has '
        'opened', size=SIZE, doc=DOC)
def detour(t):
    room(t)
    gate(t, 'func_wall_toggle')
    t.wait(0.5)
    t.route('first', 'mon', 'goal', detour=True)
    t.wait(1.0)
    t.route('again', 'mon', 'goal', detour=True)
    t.fire('gate')
    t.wait(0.1)
    t.route('open', 'mon', 'goal', detour=True)
    counts(t, 'first', 0, 1, 0)
    counts(t, 'again', 0, 1, 1)
    counts(t, 'open', 1, 2, 1)


@S.test('a zombie that hunts a player waits at the fence and comes once the gate is open', players=1, size=SIZE, doc=DOC,
        covers=('monster_zombie',))
def hunts(t):
    room(t)
    gate(t, 'func_wall_toggle')
    t.flags('player1', '+FL_GODMODE')
    t.teleport('player1', GOAL, yaw=90)
    t.fire('mon')
    t.wait(5.0)
    t.snap('shut', 'mon', 'enemy', 'origin', 'ways_searched', 'ways_known')
    t.snap('shut', 'player1', 'origin')
    t.fire('gate')
    t.wait_for_near('mon', 'player1', 100, 20)
    t.damage('mon', 5000)
    t.flags('player1', '-FL_GODMODE')
    t.expect.value('shut', 'mon', 'enemy', 'player')
    t.expect.value('shut', 'mon', 'ways_known', 1, op='>=')
    t.expect.distance('shut', 'mon', 'player1', 120, 700)


POOL_HOME = (0, 150, 40)        # an ichthyosaur is 64 high around its origin
POOL_GAP = 130                  # the middle of the gap, 140 wide


def pool(t):
    t.brush('func_water', size=(512, 512, 192), at=(0, 0, 0), skin='-3', names=())
    t.brush('func_group', size=(316, 16, 192), at=(-98, 0, 0), parts=(((56, 16, 192), (228, 0, 0)),))
    t.point('monster_ichthyosaur', targetname='mon', at=POOL_HOME, angles='0 270 0')
    t.point('info_target', targetname='goal', at=(0, -150, 40))


def pool_gate(t):
    t.brush('func_wall', size=(140, 16, 192), at=(POOL_GAP, 0, 0), targetname='gate')


def swims(t, label):
    """It never stays where it is: back to its place first."""
    t.teleport('mon', POOL_HOME, 270)
    t.route(label, 'mon', 'goal')


@S.test('a monster that swims, a wall in the gap: searched once', size=SIZE, doc=DOC, covers=('monster_ichthyosaur',))
def pool_once(t):
    pool(t)
    pool_gate(t)
    t.wait(0.5)
    swims(t, 'first')
    t.wait(0.3)
    swims(t, 'again')
    counts(t, 'first', 0, 1, 0)
    counts(t, 'again', 0, 1, 1)


@S.test('a monster that swims, another one in the gap: searched every time, found as soon as it is gone', size=SIZE,
        doc=DOC, covers=('monster_ichthyosaur',))
def pool_leaves(t):
    pool(t)
    monster(t, 'guard', (POOL_GAP, 0, 0))
    t.point('trigger_relay', targetname='remove', killtarget='guard')
    t.wait(0.5)
    swims(t, 'first')
    t.wait(0.3)
    swims(t, 'again')
    t.fire('remove')
    t.wait(0.1)
    swims(t, 'gone')
    counts(t, 'first', 0, 1, 0)
    counts(t, 'again', 0, 2, 0)
    counts(t, 'gone', 1, 3, 0)


@S.test('a monster that swims, another one in the straight way and a wall in the gap: searched every time', size=SIZE,
        doc=DOC, covers=('monster_ichthyosaur',))
def pool_ahead(t):
    pool(t)
    pool_gate(t)
    monster(t, 'guard', (-200, -200, 0))    # aside at first: the other one swims into its place before it gets solid
    t.wait(0.5)
    t.teleport('guard', (0, 80, 1))
    swims(t, 'first')
    t.wait(0.3)
    swims(t, 'again')
    counts(t, 'first', 0, 1, 0)
    counts(t, 'again', 0, 2, 0)
