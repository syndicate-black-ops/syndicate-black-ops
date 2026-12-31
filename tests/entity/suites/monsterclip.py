"""func_monsterclip: solid only for monsters with the MonsterClip flag (4) (src/dlls/bmodels.cpp CFuncMonsterClip; the
engine skips a FL_MONSTERCLIP brush for everything else). "Start Off" (1) and triggers switch it as a func_wall_toggle;
its state is in entity_states.py, Move with in movewith_clip.py. map_used2.py has a scientist that stops at it, and one
without the flag that runs through.

t.route: the monster looks for a way to a mark on the other side, as its schedules do (1 found, 0 not)."""

from etest import Suite

SUITE = Suite('monsterclip', 'func_monsterclip: solid for monsters with the MonsterClip flag', players=1)
S = SUITE

SF_START_OFF = 1
SF_MONSTERCLIP = 4
SF_PRISONER = 16
FAST = 400


def clip(t, flags=0, size=(16, 512, 200), at=(0, 0, 0), name='clip', **kv):
    """A clip wall across the whole room, x -8 .. 8."""
    t.brush('func_monsterclip', size=size, at=at, targetname=name, spawnflags=str(flags), **kv)


def monsters(t):
    """Two scientists on one side of the room, one of them with MonsterClip, and a mark on the other side for each."""
    for name, y, flags in (('clipped', 100, SF_MONSTERCLIP), ('plain', -100, 0)):
        t.point('monster_scientist', targetname=name, at=(150, y, 0), angles='0 180 0',
                spawnflags=str(SF_PRISONER | flags))
        t.point('info_target', targetname=name + '_mark', at=(-150, y, 0))
    t.teleport('player1', (-200, 0, 0), yaw=0)
    t.flags('player1', '+FL_NOTARGET')
    t.wait(1.0)


def ways(t, label, on):
    """The monster with MonsterClip finds its way only while the clip is off, the other one always; it is never sent."""
    t.route(label + '_c', 'clipped', 'clipped_mark')
    t.route(label + '_p', 'plain', 'plain_mark')
    t.snap(label, 'clip', 'solid', 'effects', 'fullpack:player1')
    t.expect.value(label + '_c', 'clipped', 'route', 0 if on else 1)
    t.expect.value(label + '_p', 'plain', 'route', 1)
    t.expect.value(label, 'clip', 'solid', 4 if on else 0)
    t.expect.value(label, 'clip', 'effects', 128)               # EF_NODRAW, on or off
    t.expect.value(label, 'clip', 'fullpack:player1', -1)


@S.test('a map without "All monsters": only the monster with MonsterClip has the engine\'s flag for it', players=1,
        covers=('func_monsterclip',))
def no_flag_without_all(t):
    clip(t)
    monsters(t)
    for n in ('clipped', 'plain'):
        t.snap('there', n, 'flags')
        t.expect.value('there', n, 'flags', 1 << 23, op='&' if n == 'clipped' else '!&')
    t.flags('player1', '-FL_NOTARGET')


def player_through(t, label, y=0):
    t.teleport('player1', (-100, y, 0))
    t.look('player1', 0, 0)
    t.wait(0.3)
    t.walk('player1', FAST, 0, 1.0)
    t.snap(label, 'player1', 'origin')
    t.expect.value(label, 'player1', 'origin.x', t._abs((40, 0, 0))[0], op='>')


@S.test('"Start Off" (1) lets a monster with MonsterClip through; On, Off and Toggle switch it, and On twice changes '
        'nothing', players=1, covers=('func_monsterclip', 'func_monsterclip:1', 'func_monsterclip.targetname'))
def switched(t):
    clip(t, SF_START_OFF)
    monsters(t)
    ways(t, 'start', False)
    for i, (use, on) in enumerate((('on', True), ('on', True), ('off', False), ('off', False), ('toggle', True),
                                   ('toggle', False))):
        t.fire('clip', use=use)
        t.wait(0.1)
        ways(t, '%d%s' % (i, use), on)
    t.flags('player1', '-FL_NOTARGET')


@S.test('without "Start Off" it is on when the map starts; players and shots pass it, on, off and on again', players=1,
        covers=('func_monsterclip', 'func_monsterclip.targetname'))
def triggered(t):
    clip(t)
    monsters(t)
    for label, on in (('on', True), ('off', False), ('again', True)):
        if label != 'on':
            t.fire('clip')
            t.wait(0.1)
        ways(t, label, on)
        t.hitscan(label + '_shot', 'plain', (-300, 0, 36), (0, 0, 36))
        t.expect.value(label + '_shot', 'plain', 'hit', 1)
        player_through(t, label + '_walk')
    t.flags('player1', '-FL_NOTARGET')


@S.test('a zombie with MonsterClip that hunts a player waits at it, and comes as soon as it is off', players=1,
        covers=('func_monsterclip', 'monster_zombie:4'))
def hunts(t):
    clip(t)
    t.point('monster_zombie', targetname='mon', at=(150, 0, 0), angles='0 180 0', spawnflags=str(SF_MONSTERCLIP))
    t.flags('player1', '+FL_GODMODE')
    t.teleport('player1', (-150, 0, 0), yaw=0)
    t.fire('mon')
    t.wait(5.0)
    t.snap('on', 'mon', 'enemy', 'origin')
    t.fire('clip')
    t.wait_for_near('mon', 'player1', 100, 20)
    t.damage('mon', 5000)
    t.flags('player1', '-FL_GODMODE')
    t.expect.value('on', 'mon', 'enemy', 'player')
    t.expect.value('on', 'mon', 'origin.x', t._abs((8, 0, 0))[0], op='>')       # still on its own side


@S.test('a Kill target removes it, on or off, and the way is free', players=1, covers=('func_monsterclip',))
def killed(t):
    clip(t)
    clip(t, SF_START_OFF, at=(60, 0, 0), name='c_off')
    for n in ('clip', 'c_off'):
        t.point('trigger_relay', targetname='rm_' + n, killtarget=n)
    monsters(t)
    t.route('on', 'clipped', 'clipped_mark')
    t.mark('kill')
    for n in ('clip', 'c_off'):
        t.fire('rm_' + n)
    t.wait(0.3)
    t.fire('c_off', use='on')       # nothing left to switch on
    t.wait(0.1)
    t.route('gone', 'clipped', 'clipped_mark')
    t.flags('player1', '-FL_NOTARGET')
    t.expect.value('on', 'clipped', 'route', 0)
    t.expect.value('gone', 'clipped', 'route', 1)
    for n in ('clip', 'c_off'):
        t.expect.removed(n, count=1, after='kill')


@S.test('trigger_motion (Position "0 -152 0", then "0 0 0") moves it out of a doorway and back, also while it is off',
        players=1, covers=('func_monsterclip', 'trigger_motion.m_iszPosition'))
def moved_by_trigger(t):
    for y in (156, -156):
        t.brush('func_wall', size=(16, 200, 200), at=(0, y, 0))
    clip(t, size=(16, 112, 200))
    t.point('monster_scientist', targetname='mon', at=(150, 0, 0), angles='0 180 0',
            spawnflags=str(SF_PRISONER | SF_MONSTERCLIP))
    t.point('info_target', targetname='mark', at=(-150, 0, 0))
    t.point('trigger_motion', targetname='away', target='clip', m_iPosMode='0', m_iszPosition='0 -152 0')
    t.point('trigger_motion', targetname='back', target='clip', m_iPosMode='0', m_iszPosition='0 0 0')
    t.teleport('player1', (-200, 200, 0))
    t.flags('player1', '+FL_NOTARGET')
    t.wait(1.0)
    t.route('start', 'mon', 'mark')
    for label, fire, found in (('away', 'away', 1), ('back', 'back', 0), ('off', 'clip', 1), ('off_away', 'away', 1),
                               ('on_away', 'clip', 1), ('on_back', 'back', 0)):
        t.fire(fire)
        t.wait(0.2)
        t.route(label, 'mon', 'mark')
        t.expect.value(label, 'mon', 'route', found)
    t.flags('player1', '-FL_NOTARGET')
    t.expect.value('start', 'mon', 'route', 0)
