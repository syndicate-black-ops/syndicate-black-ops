"""func_monsterclip with "All monsters" (4): it stops every monster, with or without the MonsterClip flag (4) of its own
(src/dlls/bmodels.cpp CFuncMonsterClip, src/dlls/monsters.cpp MonsterClip_All). Every monster of this suite's map has
FL_MONSTERCLIP for it, and a func_monsterclip without "All monsters" still stops only those with MonsterClip.
monsterclip.py is the control: a map without "All monsters", where no other monster gets the flag.

t.route: the monster looks for a way to a mark on the other side, as its schedules do (1 found, 0 not)."""

from etest import Suite

SUITE = Suite('monsterclip_all', 'func_monsterclip "All monsters": solid for every monster', players=1)
S = SUITE

SF_START_OFF = 1
SF_ALL = 4
SF_MONSTERCLIP = 4
SF_PRISONER = 16
FL_MONSTERCLIP = 1 << 23
FAST = 400
METAL = '666MURMETAL'
DOC = 'dev/ENTITY_TESTS.md'
SECOND_MAP = 'co_carnage'               # a stock map without a func_monsterclip


def clip(t, flags=SF_ALL, size=(16, 512, 200), at=(0, 0, 0), name='clip', **kv):
    """A clip wall across the whole room, x -8 .. 8."""
    t.brush('func_monsterclip', size=size, at=at, targetname=name, spawnflags=str(flags), **kv)


def mark(t, name, at):
    t.point('info_target', targetname=name, at=at)


def scientist(t, name, at, flags=0, yaw=180):
    t.point('monster_scientist', targetname=name, at=at, angles='0 %d 0' % yaw, spawnflags=str(SF_PRISONER | flags))


def aside(t, at=(-200, 0, 0)):
    t.teleport('player1', at, yaw=0)
    t.flags('player1', '+FL_NOTARGET')


def way(t, label, monster, goal, found):
    t.route(label, monster, goal)
    t.expect.value(label, monster, 'route', found)


def order(first):
    @S.test('it stops a monster with MonsterClip and one without, that spawned %s it' % first, players=1,
            covers=('func_monsterclip', 'func_monsterclip:4'))
    def test(t):
        if first == 'after':
            clip(t)
        scientist(t, 'clipped', (150, 100, 0), SF_MONSTERCLIP)
        scientist(t, 'plain', (150, -100, 0))
        if first == 'before':
            clip(t)
        for n, y in (('clipped', 100), ('plain', -100)):
            mark(t, n + '_far', (-150, y, 0))
            mark(t, n + '_near', (60, y, 0))
        aside(t)
        t.wait(1.0)
        for n in ('clipped', 'plain'):
            t.snap('there', n, 'flags')
            t.expect.value('there', n, 'flags', FL_MONSTERCLIP, op='&')
            way(t, 'far', n, n + '_far', 0)
            way(t, 'near', n, n + '_near', 1)
        t.flags('player1', '-FL_NOTARGET')
    test.__name__ = 'spawned_' + first


order('before')
order('after')


@S.test('on the same map a func_monsterclip without "All monsters" stops only a monster with MonsterClip, also when '
        'their flags change later', players=1, covers=('func_monsterclip',))
def plain_brush(t):
    clip(t, 0)
    scientist(t, 'clipped', (150, 100, 0), SF_MONSTERCLIP)
    scientist(t, 'plain', (150, -100, 0))
    for n, y in (('clipped', 100), ('plain', -100)):
        mark(t, n + '_far', (-150, y, 0))
    aside(t)
    t.wait(1.0)
    for lab in ('as_built', 'changed'):
        way(t, lab, 'clipped', 'clipped_far', 0)
        way(t, lab, 'plain', 'plain_far', 1)
        if lab == 'as_built':
            t.kv('clipped', 'spawnflags', str(SF_PRISONER))
            t.kv('plain', 'spawnflags', str(SF_PRISONER | SF_MONSTERCLIP))
            t.wait(0.2)
    t.flags('player1', '-FL_NOTARGET')


@S.test('"Start Off" (1), triggers and a Kill target work with it', players=1,
        covers=('func_monsterclip:1', 'func_monsterclip:4', 'func_monsterclip.targetname'))
def switched(t):
    clip(t, SF_ALL | SF_START_OFF)
    scientist(t, 'plain', (150, 0, 0))
    mark(t, 'far', (-150, 0, 0))
    t.point('trigger_relay', targetname='rm', killtarget='clip')
    aside(t, (-200, 200, 0))
    t.wait(1.0)
    way(t, 'start', 'plain', 'far', 1)
    for i, (use, found) in enumerate((('on', 0), ('on', 0), ('off', 1), ('toggle', 0), ('toggle', 1), ('on', 0))):
        t.fire('clip', use=use)
        t.wait(0.1)
        way(t, '%d%s' % (i, use), 'plain', 'far', found)
    t.fire('rm')
    t.wait(0.2)
    way(t, 'killed', 'plain', 'far', 1)
    t.flags('player1', '-FL_NOTARGET')


@S.test('a scientist sent across it by a script stays on his side, and crosses once it is off', players=1,
        covers=('func_monsterclip:4', 'scripted_sequence.m_fMoveTo=2'))
def scripted(t):
    clip(t)
    for x in (-180, -60, 60, 180):
        for y in (-150, 0, 150):
            t.point('info_node', at=(x, y, 16))
    scientist(t, 'sci', (150, 0, 0))
    mark(t, 'far', (-150, 0, 0))
    t.point('scripted_sequence', targetname='ss', at=(-150, 0, 0), angles='0 180 0', m_iszEntity='sci', m_fMoveTo='2',
            m_iszPlay='idle1', names=('m_iszEntity',))
    aside(t, (-200, 200, 0))
    t.wait(1.0)
    t.fire('ss')
    t.wait(6.0)
    t.snap('on', 'sci', 'origin')
    t.fire('clip')
    t.wait(6.0)
    t.snap('off', 'sci', 'origin')
    t.snap('off', 'far', 'origin')
    t.flags('player1', '-FL_NOTARGET')
    t.expect.value('on', 'sci', 'origin.x', t._abs((8, 0, 0))[0], op='>')
    t.expect.distance('off', 'sci', 'far', 0, 48)


@S.test('a zombie without MonsterClip that hunts a player waits at it, and comes as soon as it is off', players=1,
        covers=('func_monsterclip:4', 'monster_zombie'))
def hunts(t):
    clip(t)
    t.point('monster_zombie', targetname='mon', at=(150, 0, 0), angles='0 180 0')
    t.flags('player1', '+FL_GODMODE')
    t.teleport('player1', (-150, 0, 0), yaw=0)
    t.fire('mon')
    t.wait(5.0)
    t.snap('on', 'mon', 'enemy', 'origin', 'ways_searched', 'ways_known')
    t.fire('clip')
    t.wait_for_near('mon', 'player1', 100, 20)
    t.damage('mon', 5000)
    t.flags('player1', '-FL_GODMODE')
    t.expect.value('on', 'mon', 'enemy', 'player')
    t.expect.value('on', 'mon', 'origin.x', t._abs((8, 0, 0))[0], op='>')
    t.expect.value('on', 'mon', 'ways_known', 1, op='>=')       # it doesn't search all the time


@S.test('a zombie that hunts a player goes around it through a gap', players=1, covers=('func_monsterclip:4',))
def goes_around(t):
    clip(t, size=(16, 380, 200), at=(0, -66, 0))        # the gap: y 124 .. 256
    t.point('monster_zombie', targetname='mon', at=(120, 0, 0), angles='0 180 0')
    t.flags('player1', '+FL_GODMODE')
    t.teleport('player1', (-120, 0, 0), yaw=0)
    t.fire('mon')
    t.wait_for_near('mon', 'player1', 100, 20)
    t.damage('mon', 5000)
    t.flags('player1', '-FL_GODMODE')


BIG = ('monster_gargantua', 'monster_cyberminotor', 'monster_werewolf', 'monster_hunter')


def kinds(cls):
    @S.test('%s: stopped by it' % cls, players=1, covers=('func_monsterclip:4', cls))
    def test(t):
        clip(t)
        t.point(cls, targetname='mon', at=(180, 0, 0), angles='0 180 0', spawnflags=str(SF_PRISONER))
        mark(t, 'far', (-180, 0, 0))
        mark(t, 'near', (90, 0, 0))
        aside(t, (-200, 220, 0))
        t.wait(1.0)
        way(t, 'far', 'mon', 'far', 0)
        way(t, 'near', 'mon', 'near', 1)
        t.fire('clip')
        t.wait(0.1)
        way(t, 'off', 'mon', 'far', 1)
        t.flags('player1', '-FL_NOTARGET')
    test.__name__ = 'kind_' + cls


for _cls in BIG:
    kinds(_cls)


@S.test('monster_ichthyosaur, under water: it swims after a player up to it, and further once it is off', players=1,
        size=(512, 512, 192), covers=('func_monsterclip:4', 'monster_ichthyosaur'))
def swims(t):
    # the checks of a monster that swims don't see any monster clip brush, as with its own MonsterClip flag: it is stopped
    # by its moves
    t.brush('func_water', size=(512, 512, 192), at=(0, 0, 0), skin='-3', names=())
    clip(t)
    t.point('monster_ichthyosaur', targetname='mon', at=(150, 0, 60), angles='0 180 0')
    t.flags('player1', '+FL_GODMODE')
    t.teleport('player1', (-150, 0, 30), yaw=0)
    t.fire('mon')
    t.wait_for_enemy('mon', 'player1', 10)
    for i in range(12):
        t.wait(0.5)
        t.snap('on%d' % i, 'mon', 'origin')
        t.expect.value('on%d' % i, 'mon', 'origin.x', t._abs((8, 0, 0))[0], op='>')
    t.fire('clip')
    t.wait_for_near('mon', 'player1', 100, 20)
    t.damage('mon', 5000)
    t.flags('player1', '-FL_GODMODE')


@S.test('monsters that a monstermaker makes without its MonsterClip flag are stopped by it, and pass a brush without '
        '"All monsters"', players=1, covers=('func_monsterclip:4', 'monstermaker'))
def made(t):
    clip(t)
    clip(t, 0, at=(100, 0, 0), name='flag_only')
    t.point('monstermaker', targetname='maker', at=(170, 0, 0), angles='0 180 0', monstertype='monster_zombie',
            monstercount='1', m_imaxlivechildren='1', netname='kid', names=('netname',))
    mark(t, 'far', (-150, 0, 0))
    mark(t, 'near', (50, 0, 0))
    aside(t, (-200, 200, 0))
    t.fire('maker')
    t.wait(1.0)
    t.snap('born', 'kid', 'flags')
    way(t, 'far', 'kid', 'far', 0)
    way(t, 'near', 'kid', 'near', 1)
    t.damage('kid', 5000)
    t.flags('player1', '-FL_NOTARGET')
    t.expect.value('born', 'kid', 'flags', FL_MONSTERCLIP, op='&')


@S.test('a floor of it carries monsters, and a dead one stays on it; a player, a func_pushable, a grenade and an item fall '
        'through', players=1, covers=('func_monsterclip:4',))
def floor(t):
    clip(t, size=(400, 400, 16), at=(0, 0, 80))
    scientist(t, 'sci', (-100, 0, 98))
    scientist(t, 'dies', (-100, -100, 98))
    t.brush('func_pushable', size=(32, 32, 32), at=(-100, 100, 110), targetname='box')
    t.point('grenade', targetname='gren', at=(100, 100, 120))
    t.point('item_battery', targetname='bat', at=(100, -100, 120))
    t.teleport('player1', (0, 0, 98))
    t.kv('dies', 'health', '10')
    t.wait(1.0)
    t.damage('dies', 20, 2, 'player1')          # a bullet: no gibs
    t.wait(3.0)
    for n in ('player1', 'sci', 'box', 'gren', 'bat'):
        t.snap('end', n, 'origin')
    t.snap('end', 'dies', 'origin', 'deadflag')
    z = lambda h: t._abs((0, 0, h))[2]
    for n in ('sci', 'dies'):
        t.expect.value('end', n, 'origin.z', z(96), tol=1)
    t.expect.value('end', 'dies', 'deadflag', 0, op='>')
    t.expect.value('end', 'player1', 'origin.z', z(36), tol=0.5)
    for n in ('gren', 'bat'):
        t.expect.value('end', n, 'origin.z', z(40), op='<')
    t.expect.value('end', 'box', 'origin.z', -100, op='<')      # a brush entity's origin: how far it has come


@S.test('a Pitbull has no MonsterClip flag to use, so it falls through a floor of it', players=1,
        covers=('func_monsterclip:4', 'monster_snark'))
def passing(t):
    clip(t, size=(200, 200, 16), at=(120, 120, 80))
    aside(t, (-230, -230, 0))
    # made in the test: one that the map places blows up 30 s after the map's start
    t.point('monstermaker', targetname='maker', at=(120, 120, 110), monstertype='monster_snark', monstercount='1',
            m_imaxlivechildren='1', netname='pit', names=('netname',))
    t.fire('maker')
    t.wait(1.0)
    t.snap('there', 'pit', 'flags', 'origin')
    t.flags('player1', '-FL_NOTARGET')
    t.expect.value('there', 'pit', 'flags', FL_MONSTERCLIP, op='!&')
    t.expect.value('there', 'pit', 'origin.z', t._abs((0, 0, 80))[2], op='<')


@S.test('monster_apache and monster_osprey have no MonsterClip flag to use, so they pass it here too', players=1,
        size=(512, 512, 512), covers=('func_monsterclip:4', 'monster_apache', 'monster_osprey'))
def helicopters(t):
    clip(t)
    aside(t, (-230, -230, 0))
    t.point('monster_apache', targetname='apache', at=(150, 0, 300), spawnflags='64')       # waits for its trigger
    t.point('monster_osprey', targetname='osprey', at=(0, 0, 400))
    t.wait(1.0)
    for n in ('apache', 'osprey'):
        t.snap('there', n, 'flags')
        t.expect.value('there', n, 'flags', FL_MONSTERCLIP, op='!&')
    t.flags('player1', '-FL_NOTARGET')


@S.test('a player walks through it, shots of both sides cross it, and a Fed sees a player through it', players=1,
        covers=('func_monsterclip:4',))
def sight_and_shots(t):
    clip(t)
    t.point('monster_human_grunt', targetname='gru', at=(150, 0, 0), angles='0 180 0')
    scientist(t, 'sci', (150, 150, 0))
    t.flags('player1', '+FL_GODMODE')
    t.teleport('player1', (-150, 0, 0), yaw=0)
    t.wait_for_enemy('gru', 'player1', 8)
    t.hitscan('his', 'sci', (-300, 0, 36), (0, 0, 36))
    t.hitscan('grunts', 'player1', (260, 60, 0), (0, 0, 0))
    t.damage('gru', 5000)
    t.teleport('player1', (-100, -150, 0))
    t.look('player1', 0, 0)
    t.wait(0.3)
    t.walk('player1', FAST, 0, 1.0)
    t.snap('walked', 'player1', 'origin')
    t.flags('player1', '-FL_GODMODE')
    t.expect.value('his', 'sci', 'hit', 1)
    t.expect.value('grunts', 'player1', 'hit', 1)
    t.expect.value('walked', 'player1', 'origin.x', t._abs((40, 0, 0))[0], op='>')


@S.test('switched on around a monster, it holds it where it stands until it is off again', players=1,
        covers=('func_monsterclip:1', 'func_monsterclip:4'))
def caught(t):
    clip(t, SF_ALL | SF_START_OFF)
    scientist(t, 'sci', (0, 0, 0))
    mark(t, 'far', (-150, 0, 0))
    mark(t, 'back', (150, 0, 0))
    aside(t, (-200, 200, 0))
    t.wait(1.0)
    t.snap('a', 'sci', 'origin', 'kv:health')
    t.fire('clip')
    t.wait(0.5)
    way(t, 'on_far', 'sci', 'far', 0)
    way(t, 'on_back', 'sci', 'back', 0)
    t.wait(1.0)
    t.snap('b', 'sci', 'origin', 'kv:health')
    t.fire('clip')
    t.wait(0.1)
    way(t, 'off', 'sci', 'far', 1)
    t.flags('player1', '-FL_NOTARGET')
    t.expect.moved('a', 'b', 'sci', (0, 0, 0), tol=1)
    t.expect.same('a', 'b', 'sci', 'kv:health')


@S.test('with Move with it pushes monsters without MonsterClip on its way and stops them there; a player stays',
        players=1, doc='MOVEWITH.md', covers=('func_monsterclip:4', 'func_monsterclip.movewith'))
def rides(t):
    t.brush('func_door', size=(32, 32, 32), at=(-200, 230, 0), tex=METAL, targetname='p', angles='0 0 0', speed='192',
            lip=str(32 - 192), wait='-1')
    clip(t, SF_ALL | SF_START_OFF, at=(-96, 0, 0), movewith='p')
    scientist(t, 'sci', (40, 0, 0))
    mark(t, 'near', (90, 0, 0))
    aside(t, (40, -120, 0))
    t.wait(1.0)
    t.snap('a', 'p', 'origin')
    t.snap('a', 'player1', 'origin')
    way(t, 'before', 'sci', 'near', 1)
    t.fire('p')
    t.wait(0.3)
    t.fire('clip')
    t.wait(1.2)
    for n in ('p', 'clip', 'sci', 'player1'):
        t.snap('b', n, 'origin')
    way(t, 'after', 'sci', 'near', 0)
    t.flags('player1', '-FL_NOTARGET')
    t.expect.moved('a', 'b', 'p', (192, 0, 0), tol=0.1)
    t.expect.moved('a', 'b', 'player1', (0, 0, 0), tol=1)
    t.expect.distance('b', 'clip', 'p', 0, 0.05, flat=False)
    t.expect.value('b', 'sci', 'origin.x', t._abs((96 + 24, 0, 0))[0], tol=6)


GM_ENTRY_ZOMBIE = '6'       # game_shared/gm_catalog.h


# last: it turns mp_gmmode on
@S.test('a monster that the Game Master places is stopped by it', players=1, covers=('func_monsterclip:4',))
def game_master(t):
    t.console('mp_gmmode 1')
    clip(t)
    mark(t, 'far', (200, 0, 0))
    mark(t, 'near', (-60, 0, 0))
    t.wait(0.5)
    t.cmd('player1', 'gmon')
    t.wait(0.3)
    t.cmd('player1', 'gm')
    t.wait(0.3)
    t.teleport('player1', (-230, 0, 28), yaw=0)
    t.look('player1', 35, 0)
    t.move('player1', 0, 0, 3)
    t.wait(0.2)
    t.cmd('player1', 'gm_pick', GM_ENTRY_ZOMBIE)
    t.wait(0.3)
    t.move('player1', 0, 0, 3, '+attack')
    t.wait(0.3)
    t.move('player1', 0, 0, 3)
    t.wait(0.2)
    t.cmd('player1', 'gm_cancel')
    t.wait(1.5)
    t.snap('placed', '@monster_zombie_hunter', 'origin', 'flags')
    t.expect.value('placed', '@monster_zombie_hunter', 'flags', FL_MONSTERCLIP, op='&')
    t.expect.value('placed', '@monster_zombie_hunter', 'origin.x', t._abs((-8, 0, 0))[0], op='<')
    way(t, 'far', '@monster_zombie_hunter', 'far', 0)
    way(t, 'near', '@monster_zombie_hunter', 'near', 1)
    t.console('mp_gmmode 0')


# the very last: the rest of the suite's run is on the other map
@S.test('the next map, which has no such brush: a monster gets the flag by its own MonsterClip only', players=1,
        covers=('func_monsterclip:4',))
def next_map(t):
    clip(t)
    scientist(t, 'before', (150, 0, 0))
    aside(t)
    t.wait(0.3)
    t.snap('here', 'before', 'flags')
    t.expect.value('here', 'before', 'flags', FL_MONSTERCLIP, op='&')
    t.console('changelevel %s' % SECOND_MAP)
    t.wait_frames(20)
    for n, flags in (('plain', 0), ('own', SF_MONSTERCLIP)):
        t.console('test_create monster_zombie 0 0 0 0 targetname %s spawnflags %d' % (t.ref(n), flags))
    t.wait(1.0)
    for n, op in (('plain', '!&'), ('own', '&')):
        t.snap('next', n, 'flags')
        t.expect.value('next', n, 'flags', FL_MONSTERCLIP, op=op)
