"""A killed monster stays dead (CBaseMonster::MaintainSchedule, schedule.cpp).

Killed() reports the kill (kill feed, monstermaker) at once, but the monster begins to die only at its next think, up to
0.1 s later: until then deadflag is still DEAD_NO. An order in that time (a schedule, a script, a trigger) put it into
another state: it went on fighting, and as Killed() works once only, no later hit could kill it."""

from etest import Suite

SUITE = Suite('killed_stays_dead', 'A killed monster stays dead, whatever it is told before its next think', players=2)
S = SUITE

DOC = 'src/dlls/schedule.cpp CBaseMonster::MaintainSchedule'
BULLET = 2 | 4096          # DMG_BULLET | DMG_NEVERGIB, a player's bullet
STATE_DEAD = 8
FEDS_AND_COP = ('monster_human_grunt', 'monster_grunt_hunter', 'dark_grunt', 'monster_barney')


def kill(t, who):
    t.damage(who, 1000, BULLET, 'player1')


def stays_dead(t, who):
    """1 s after the kill it is dying or dead."""
    t.expect.value('later', who, 'state', STATE_DEAD)
    t.expect.value('later', who, 'deadflag', 1, op='>=')


def look(t, names, seconds=1.0):
    t.wait(seconds)
    for n in names:
        t.snap('later', n, 'deadflag', 'state', 'schedule', 'health', 'memory')


def four(t):
    """A Fed of each kind and a Cop, standing apart; nobody sees the player."""
    t.flags('player1', '+FL_NOTARGET')
    t.teleport('player1', (0, -220, 0), yaw=90)
    names = []
    for i, cls in enumerate(FEDS_AND_COP):
        n = 'm%d' % i
        t.point(cls, targetname=n, at=(-180 + 120 * i, 100, 0), angles='0 270 0', weapons='1')
        names.append(n)
    return names


@S.test('scripted_schedule: every order given to a Fed or a Cop between the kill and its next think', players=1, doc=DOC)
def order(t):
    t.flags('player1', '+FL_NOTARGET')
    t.teleport('player1', (0, -220, 0), yaw=90)
    names = []
    for i, cls in enumerate(FEDS_AND_COP):
        for k, sched in enumerate((4, 5)):
            n, x = 'm%d%d' % (i, k), -180 + 120 * i
            t.point(cls, targetname=n, at=(x, (0, 100)[k], 0), angles='0 270 0', weapons='1')
            t.point('info_target', targetname=n + 't', at=(x, (-130, 230)[k], 20))
            t.point('scripted_schedule', targetname=n + 'o', entity=n, schedule=str(sched), spot_entity=n + 't',
                    move_preference='2', names=('entity', 'spot_entity'))
            names.append(n)
    t.wait(1.0)
    for n in names:
        kill(t, n)
        t.fire(n + 'o')
    look(t, names)
    t.flags('player1', '-FL_NOTARGET')
    for n in names:
        stays_dead(t, n)


@S.test('its own name fired (Use) between the kill and its next think', players=1, doc=DOC)
def used(t):
    names = four(t)
    t.wait(1.0)
    for n in names:
        kill(t, n)
        t.fire(n)
    look(t, names)
    t.flags('player1', '-FL_NOTARGET')
    for n in names:
        stays_dead(t, n)


@S.test('trigger_startpatrol between the kill and its next think', players=1, doc=DOC)
def patrol(t):
    names = four(t)
    t.point('path_corner', targetname='pc', at=(0, -60, 20))
    for n in names:
        t.point('trigger_startpatrol', targetname=n + 'p', target=n, m_iszPath='pc', names=('m_iszPath',))
    t.wait(1.0)
    for n in names:
        kill(t, n)
        t.fire(n + 'p')
    look(t, names)
    t.flags('player1', '-FL_NOTARGET')
    for n in names:
        stays_dead(t, n)


@S.test('scripted_sequence and aiscripted_sequence started between the kill and its next think', players=1, doc=DOC)
def script(t):
    names = four(t)
    for i, n in enumerate(names):
        t.point('aiscripted_sequence' if i % 2 else 'scripted_sequence', targetname=n + 's', at=(-180 + 120 * i, 100, 0),
                angles='0 270 0', m_iszEntity=n, m_iszPlay='idle1', m_fMoveTo='0', m_flRadius='512',
                spawnflags='4', names=('m_iszEntity',))
    t.wait(1.0)
    for n in names:
        kill(t, n)
        t.fire(n + 's')
    look(t, names)
    t.flags('player1', '-FL_NOTARGET')
    for n in names:
        stays_dead(t, n)


@S.test('aiscripted_sequence started while it dies', players=1, doc=DOC)
def script_dying(t):
    names = four(t)
    for i, n in enumerate(names):
        t.point('aiscripted_sequence', targetname=n + 's', at=(-180 + 120 * i, 100, 0), angles='0 270 0', m_iszEntity=n,
                m_iszPlay='idle1', m_fMoveTo='0', m_flRadius='512', spawnflags='4', names=('m_iszEntity',))
    t.wait(1.0)
    for n in names:
        kill(t, n)
    t.wait(0.3)
    for n in names:
        t.fire(n + 's')
    look(t, names)
    t.flags('player1', '-FL_NOTARGET')
    for n in names:
        stays_dead(t, n)


@S.test('killed in a script that is removed before its next think', players=1, doc=DOC)
def script_removed(t):
    names = four(t)
    for i, n in enumerate(names):
        t.point('scripted_sequence', targetname=n + 's', at=(-180 + 120 * i, 100, 0), angles='0 270 0', m_iszEntity=n,
                m_iszPlay='idle1', m_iszIdle='idle1', m_fMoveTo='0', m_flRadius='512', names=('m_iszEntity',))
        t.point('trigger_relay', targetname=n + 'x', killtarget=n + 's')
    t.wait(2.5)
    for n in names:
        t.snap('held', n, 'cine')
        kill(t, n)
        t.fire(n + 'x')
    look(t, names)
    t.flags('player1', '-FL_NOTARGET')
    for n in names:
        t.expect.value('held', n, 'cine', 1)
        stays_dead(t, n)


@S.test('killed before its first think: a named monster fresh from its monstermaker', players=1, doc=DOC)
def newborn(t):
    t.flags('player1', '+FL_NOTARGET')
    t.teleport('player1', (0, -220, 0), yaw=90)
    names = []
    for i, cls in enumerate(FEDS_AND_COP):
        n = 'm%d' % i
        t.point('monstermaker', targetname='mk' + n, at=(-180 + 120 * i, 100, 1), angles='0 270 0', monstertype=cls,
                monstercount='1', m_imaxlivechildren='1', delay='0.1', netname=n, names=('netname',))
        names.append(n)
    t.wait(0.5)
    for n in names:
        t.fire('mk' + n)
    t.wait_frames(2)
    for n in names:
        kill(t, n)
    look(t, names)
    t.flags('player1', '-FL_NOTARGET')
    for n in names:
        stays_dead(t, n)


@S.test('without any order: a killed Fed and Cop die, idle and in a fight', players=1, doc=DOC)
def control(t):
    names = four(t)
    t.wait(1.0)
    for n in names[:2]:
        kill(t, n)
    t.flags('player1', '-FL_NOTARGET')
    t.flags('player1', '+FL_GODMODE')
    for n in names[2:]:
        t.fire(n)
    t.wait(1.0)
    for n in names[2:]:
        kill(t, n)
    look(t, names)
    t.flags('player1', '-FL_GODMODE')
    for n in names:
        stays_dead(t, n)


@S.test('one hit is enough, the next bullets of the same burst change nothing: six hits in one frame and an order', players=1,
        doc=DOC)
def burst(t):
    names = four(t)
    for n in names:
        t.point('scripted_schedule', targetname=n + 'o', entity=n, schedule='5', move_preference='2', names=('entity',))
    t.wait(1.0)
    for n in names:
        for _ in range(3):
            kill(t, n)
        t.fire(n + 'o')
        for _ in range(3):
            kill(t, n)
    look(t, names)
    for n in names:
        kill(t, n)
    t.wait(6.0)
    for n in names:
        t.snap('end', n, 'deadflag')
    t.flags('player1', '-FL_NOTARGET')
    for n in names:
        stays_dead(t, n)
        t.expect.value('end', n, 'deadflag', 2)


@S.test('a Cop who follows a player: killed on the way, and used in the frame of the kill, he stays dead', players=1, doc=DOC)
def follower(t):
    t.flags('player1', '+FL_NOTARGET')
    t.teleport('player1', (0, -40, 0), yaw=90)
    t.point('monster_barney', targetname='fol', at=(0, 20, 0), angles='0 270 0', is_player_ally='1', followage_policy='0')
    t.wait(0.5)
    t.look('player1', 0, 90)
    t.move('player1', 0, 0, 3, '+use')
    t.wait(1.0)
    t.snap('follows', 'fol', 'follow')
    kill(t, 'fol')
    t.fire('fol', 'player1', 'player1')
    look(t, ['fol'])
    t.flags('player1', '-FL_NOTARGET')
    t.expect.value('follows', 'fol', 'follow', 1)
    stays_dead(t, 'fol')


@S.test('gibs: a blast between the kill and the next think still tears a monster apart', players=1, doc=DOC)
def gibbed(t):
    names = four(t)
    t.wait(1.0)
    t.mark('blast')
    for n in names:
        kill(t, n)
        t.damage(n, 1000, 64 | 8192, 'player1')     # DMG_BLAST | DMG_ALWAYSGIB
    t.wait(1.0)
    t.flags('player1', '-FL_NOTARGET')
    for n in names:
        t.expect.removed(n, after='blast', count=1)


@S.test('Leave Corpse script: a Cop shot while the script plays his death dies and is not revived by its end; one who '
        'is left alone stays its corpse', players=1, doc=DOC)
def leave_corpse(t):
    t.flags('player1', '+FL_NOTARGET')
    for n, x in (('shot', -100), ('left', 100)):
        t.point('monster_barney', targetname=n, at=(x, 60, 0), angles='0 270 0')
        t.point('scripted_sequence', targetname=n + 's', at=(x, 60, 0), angles='0 270 0', m_iszEntity=n,
                m_iszPlay='dying_barney', m_fMoveTo='0', m_flRadius='512', spawnflags='8', names=('m_iszEntity',))
    t.wait(1.0)
    t.fire('shots')
    t.fire('lefts')
    t.wait(1.0)
    t.snap('plays', 'shot', 'cine')
    kill(t, 'shot')
    look(t, ['shot'])
    t.wait(12.0)
    for n in ('shot', 'left'):
        t.snap('end', n, 'deadflag', 'state')
    t.flags('player1', '-FL_NOTARGET')
    t.expect.value('plays', 'shot', 'cine', 1)
    stays_dead(t, 'shot')
    for n in ('shot', 'left'):
        t.expect.value('end', n, 'deadflag', 2)
        t.expect.value('end', n, 'state', STATE_DEAD)


@S.test('on purpose: a script brings its monster back to life (events 1000 "dead", 1010 "not dead"); it lives on, takes '
        'orders, and a kill after that is final', players=1, doc='src/dlls/monsters.cpp SCRIPT_EVENT_NOT_DEAD')
def script_revives(t):
    t.flags('player1', '+FL_NOTARGET')
    names = four(t)
    for i, n in enumerate(names):
        t.point('scripted_sequence', targetname=n + 's', at=(-180 + 120 * i, 100, 0), angles='0 270 0', m_iszEntity=n,
                m_iszPlay='idle1', m_iszIdle='idle1', m_fMoveTo='0', m_flRadius='512', names=('m_iszEntity',))
        t.point('scripted_schedule', targetname=n + 'o', entity=n, schedule='5', move_preference='2', names=('entity',))
    t.wait(1.0)
    for n in names:
        t.fire(n + 's')
    t.wait(0.4)
    for n in names:
        t.console('test_animevent %s 1000' % t.ref(n))
        t.snap('down', n, 'deadflag')
        t.console('test_animevent %s 1010' % t.ref(n))
        t.snap('up', n, 'deadflag', 'health')
    t.wait(5.0)
    for n in names:
        t.snap('lives', n, 'deadflag', 'state', 'health', 'cine')
        kill(t, n)
        t.fire(n + 'o')
    look(t, names)
    t.flags('player1', '-FL_NOTARGET')
    for n in names:
        t.expect.value('down', n, 'deadflag', 1)
        t.expect.value('up', n, 'deadflag', 0)
        t.expect.value('lives', n, 'deadflag', 0)
        t.expect.value('lives', n, 'cine', 0)
        t.expect.value('lives', n, 'health', 0, op='>')
        stays_dead(t, n)


@S.test('on purpose: a monstermaker replaces a killed monster by a new one, which lives and can be killed', players=1, doc=DOC)
def maker_replaces(t):
    t.flags('player1', '+FL_NOTARGET')
    t.teleport('player1', (0, -220, 0), yaw=90)
    t.point('monstermaker', targetname='mk', at=(0, 100, 1), angles='0 270 0', monstertype='monster_grunt_hunter',
            monstercount='2', m_imaxlivechildren='1', delay='0.1', spawnflags='4', netname='kid', names=('netname',))
    t.wait(0.5)
    t.fire('mk')
    t.wait(1.0)
    t.snap('first', 'kid', 'deadflag', 'state')
    t.damage('kid', 1000, 64 | 8192, 'player1')     # gibbed: its place is free
    t.wait(0.5)
    t.fire('mk')
    t.wait(1.0)
    t.snap('second', 'kid', 'deadflag', 'state')
    kill(t, 'kid')
    t.fire('kid')
    look(t, ['kid'])
    t.flags('player1', '-FL_NOTARGET')
    t.expect.value('first', 'kid', 'deadflag', 0)
    t.expect.value('second', 'kid', 'deadflag', 0)
    t.expect.value('second', 'kid', 'state', STATE_DEAD, op='!=')
    stays_dead(t, 'kid')


# last: it turns mp_gmmode on
@S.test('GM mode: a Game Master\'s own monster, killed and in the same frame ordered to attack', players=2, doc=DOC)
def gm_order(t):
    t.console('mp_gmmode 1')
    # not in a fight when it is killed (the order leaves a fighting monster's state alone): it sees nobody, and a Zombie
    # spawns calm (a Demon Slave, monster_hunter, spawns in the combat state until its first schedule ends)
    t.brush('func_wall', size=(16, 112, 200), at=(-150, -200, 0))
    t.brush('func_wall', size=(108, 16, 200), at=(-202, -140, 0))
    t.teleport('player2', (-220, -220, 0), yaw=90)
    t.flags('player2', '+FL_GODMODE')
    t.flags('player1', '+FL_NOTARGET')
    t.flags('player2', '+FL_NOTARGET')
    t.cmd('player1', 'gmon')
    t.wait(0.3)
    t.cmd('player1', 'gm')
    t.wait(0.3)
    t.teleport('player1', (-200, 0, 28), yaw=0)
    t.look('player1', 30, 0)
    t.move('player1', 0, 0, 3)
    t.wait(0.2)
    t.cmd('player1', 'gm_pick', '6')            # game_shared/gm_catalog.h: Zombie
    t.wait(0.3)
    t.move('player1', 0, 0, 3, '+attack')       # placed ahead of him, selected
    t.wait(0.3)
    t.move('player1', 0, 0, 3)
    t.cmd('player1', 'gm_cancel')
    t.wait(1.5)
    t.look('player1', 15, 0)
    t.move('player1', 0, 0, 3)
    t.wait(0.2)
    t.cmd('player1', 'gm_select', '-0.9', '-0.9', '0.9', '0.9', '1', '1')
    t.wait(0.3)
    t.snap('placed', '@monster_zombie_hunter', 'deadflag', 'state')
    t.mark('order')
    t.damage('@monster_zombie_hunter', 5000, BULLET, 'player2')
    t.cmd('player1', 'menuselect', '2')         # the orders menu: attack the nearest player
    look(t, ['@monster_zombie_hunter'])
    t.flags('player2', '-FL_GODMODE')
    t.flags('player1', '-FL_NOTARGET')
    t.flags('player2', '-FL_NOTARGET')
    t.expect.value('placed', '@monster_zombie_hunter', 'deadflag', 0)
    t.expect.value('placed', '@monster_zombie_hunter', 'state', 2, op='!=')
    stays_dead(t, '@monster_zombie_hunter')
