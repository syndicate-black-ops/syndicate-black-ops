"""Entity numbers of 2048 and more are never sent to the clients (AddToFullPack), so a monster made with one is
invisible and still hurts. What makes monsters during play waits until a lower number is free
(UTIL_RoomForSentEntity, util.cpp): monstermaker, the Osprey's men, the repel Feds; Game Master mode counts the free
numbers below 2048. "test_fill" (sbo_test.cpp) fills the table with info_targets; every test frees them at its end. A
freed number is given out again half a second later. 32 slots and many players: suite entity_numbers_32."""

from etest import Suite

SUITE = Suite('entity_numbers', 'No monster with an entity number the players are never sent', players=1,
              requires=('UTIL_RoomForSentEntity',))
S = SUITE
DOC = 'FEATUREFUL_OPTIONS.md'
SENT = (1, 2047)
HIGH = (2048, 9999)
ROOM = (512, 512, 400)
TALL = (512, 512, 1024)
FED, HUNTER = 'monster_human_grunt', 'monster_grunt_hunter'
GM_ENTRY_DEMON_SLAVE = '3'      # game_shared/gm_catalog.h: monster_hunter


def fill(t, left=-1):
    t.console('test_fill %d' % left)


def full(t):
    """No number left: a second time for those freed just before the first."""
    fill(t)
    t.wait(0.7)
    fill(t)
    t.wait(0.1)


def free(t, n):
    t.console('test_fill free %d' % n)


def start(t):
    t.flags('player1', '+FL_NOTARGET')
    t.teleport('player1', (-220, -220, 0))


def end(t, *relays):
    for r in relays:
        t.fire(r)
    free(t, 5000)
    t.wait(0.7)


def maker(t, name, at=(0, 0, 0), kid='kid', **kv):
    keys = dict(monstertype='monster_scientist', monstercount='1', m_imaxlivechildren='1', delay='0.1', netname=kid)
    keys.update(kv)
    t.point('monstermaker', targetname=name, at=at, angles='0 0 0', names=('netname', 'target'), **keys)
    t.point('trigger_relay', targetname='rm_' + kid, killtarget=kid)


def never_high(t, *ents):
    for e in ents:
        t.expect.spawned(e, count=0, index=HIGH)


@S.test('the next number is known before: filled to the last number below 2048, not one entity gets a higher one; the '
        'next one does; a freed number counts again after half a second', players=1, doc=DOC)
def predicted(t):
    start(t)
    fill(t)
    t.wait(0.2)
    free(t, 40)
    t.wait(0.2)
    fill(t)             # too soon: no room, and the engine agrees
    t.wait(0.5)
    fill(t)             # now the 40 again
    t.wait(0.2)
    end(t)
    t.expect.console('test_fill ok: made 0 (0 of them 2048 or more), removed 0, free below 2048: 40,')
    t.expect.console('test_fill ok: made 40 (0 of them 2048 or more), removed 0, free below 2048: 0,')
    t.expect.no_console('test_fill WRONG')


@S.test('monstermaker without room: nothing is made, counted or fired, however long its Frequency is; as soon as a '
        'number is free the monster comes with it, once', players=1, doc=DOC, covers=('monstermaker',))
def toggled(t):
    start(t)
    maker(t, 'mk', delay='60', target='rel')
    t.point('info_target', targetname='rel')
    full(t)
    t.mark('on')
    t.fire('mk', use='on')
    t.wait(3.0)
    t.mark('room')
    free(t, 1)
    t.wait(2.0)
    free(t, 5)
    t.wait(2.0)
    end(t, 'rm_kid')
    t.expect.spawned('kid', count=1)
    t.expect.spawned('kid', count=1, index=SENT, after='room', within=(0.4, 1.4))
    never_high(t, 'kid')
    t.expect.fired('rel', count=1, caller='mk')
    t.expect.fired('rel', count=1, after='room')


@S.test('three makers turned on in one frame, one number free: exactly one monster; the others come with the next two '
        'numbers', players=1, doc=DOC)
def one_left(t):
    start(t)
    for i in range(3):
        maker(t, 'mk%d' % i, at=(-150 + 150 * i, 0, 0), kid='kid%d' % i)
    fill(t, 1)
    t.wait(0.7)
    t.mark('go')
    for i in range(3):
        t.fire('mk%d' % i, use='on')
    t.wait(2.0)
    t.mark('two')
    free(t, 2)
    t.wait(2.0)
    end(t, 'rm_kid0', 'rm_kid1', 'rm_kid2')
    t.expect.spawned('@monster_scientist', count=3, after='go')
    t.expect.spawned('@monster_scientist', count=2, after='two')
    never_high(t, '@monster_scientist')


def slow_server(name, seconds, what):
    """Numbers freed one by one while the server lags. 0.12 s: a maker that thinks late in the last frame before the
    half second is over sees gpGlobals->time beyond it, the server's time is not, and the player's commands leave a
    gpGlobals->frametime shorter than the frame. 0.3 s: the engine makes it 0.25, so two frames are exactly half a
    second, and its own rounding decides whether the number is free yet."""
    @S.test('numbers freed one by one on a slow server, twelve makers that try at different times: a number counts only '
            'when the engine gives it out again, half a second of server time after it was freed (%s)' % what,
            players=1, doc=DOC, covers=('monstermaker',))
    def case(t):
        start(t)
        for i in range(12):
            maker(t, 'mk%d' % i, at=(-200 + 80 * (i % 6), 40 + 120 * (i // 6), 0), kid='kid%d' % i,
                  delay='%.3f' % (0.3 + 0.018 * i))
        full(t)
        t.console('test_frame %g' % seconds)
        t.wait(0.3)
        t.mark('go')
        for i in range(12):
            t.fire('mk%d' % i, use='on')
        t.wait(1.0)
        for _ in range(12):
            free(t, 1)
            t.wait(1.0)
        t.wait(1.0)
        t.console('test_frame 0')
        end(t, *['rm_kid%d' % i for i in range(12)])
        t.expect.spawned('@monster_scientist', count=12, after='go')
        never_high(t, '@monster_scientist')
    case.__name__ = name
    return case


slow_server('slow_server', 0.12, 'frames of 0.12 s')
slow_server('slowest_server', 0.3, 'the longest frames there are, 0.25 s')


@S.test('cyclic maker without "Cyclic backlog", four triggers without room: kept up to its most monsters alive (2), '
        'made one by one when there is room, no more', players=1, doc=DOC, covers=('monstermaker:4',))
def cyclic(t):
    start(t)
    maker(t, 'cyc', spawnflags='4', monstercount='5', m_imaxlivechildren='2')
    full(t)
    for _ in range(4):
        t.fire('cyc')
        t.wait(0.1)
    t.wait(1.5)
    t.mark('room')
    free(t, 6)
    t.wait(1.5)
    t.mark('one')           # the first stands on the spot: the second waits for it to go
    t.teleport('kid', (150, 150, 0))
    t.wait(1.5)
    t.mark('two')
    t.fire('rm_kid')        # both gone: nothing more was kept
    t.wait(2.0)
    end(t)
    t.expect.spawned('kid', count=2)
    t.expect.spawned('kid', count=1, after='one')
    t.expect.spawned('kid', count=0, after='two')
    never_high(t, 'kid')


@S.test('a really taken spot stays as before: a cyclic maker without "Cyclic backlog" drops the trigger, with it (64) '
        'the monster comes when the spot is free', players=1, doc=DOC, covers=('monstermaker:64',))
def taken_spot(t):
    start(t)
    maker(t, 'plain', at=(-120, 0, 0), kid='kp', spawnflags='4')
    maker(t, 'kept', at=(120, 0, 0), kid='kk', spawnflags='68', delay='0.5')
    for i, x in enumerate((-120, 120)):
        t.point('monster_scientist', targetname='b%d' % i, at=(x, 0, 0), spawnflags='16')
    t.point('trigger_relay', targetname='rm_b0', killtarget='b0')
    t.point('trigger_relay', targetname='rm_b1', killtarget='b1')
    t.wait(0.5)
    t.fire('plain')
    t.fire('kept')
    t.wait(1.5)
    t.mark('gone')
    t.fire('rm_b0')
    t.fire('rm_b1')
    t.wait(2.0)
    end(t, 'rm_kp', 'rm_kk')
    t.expect.spawned('kp', count=0)
    t.expect.spawned('kk', count=1)
    t.expect.spawned('kk', count=1, after='gone')


@S.test('monstermaker "spawndelay": no room when the spot is taken, and no room when the monster is due: it comes when '
        'there is', players=1, doc=DOC, covers=('monstermaker.spawndelay',))
def delayed(t):
    start(t)
    maker(t, 'mk', kid='kid', spawndelay='1')
    fill(t, 6)
    t.wait(0.7)
    t.fire('mk', use='on')
    t.wait(0.4)
    fill(t)                 # the spot is held, the rest filled up
    t.wait(2.5)
    t.mark('room')
    free(t, 2)
    t.wait(2.0)
    end(t, 'rm_kid')
    t.expect.spawned('@monstermaker_hull', count=1)
    t.expect.spawned('kid', count=1)
    t.expect.spawned('kid', count=1, index=SENT, after='room', within=(0.4, 1.4))
    never_high(t, 'kid')


@S.test('three makers with "spawndelay", three numbers free: the boxes that hold the spots take numbers too, but never '
        'the last one, so no maker waits for another: two monsters, and the third with the next number', players=1,
        doc=DOC, covers=('monstermaker.spawndelay',))
def delayed_three(t):
    start(t)
    for i in range(3):
        maker(t, 'mk%d' % i, at=(-150 + 150 * i, 0, 0), kid='kid%d' % i, spawndelay='1')
    full(t)
    free(t, 3)
    t.wait(0.7)
    t.mark('go')
    for i in range(3):
        t.fire('mk%d' % i, use='on')
    t.wait(6.0)
    t.mark('one')
    free(t, 1)
    t.wait(3.0)
    end(t, 'rm_kid0', 'rm_kid1', 'rm_kid2')
    t.expect.spawned('@monster_scientist', count=3, after='go')
    t.expect.spawned('@monster_scientist', count=1, after='one')
    never_high(t, '@monster_scientist')


# before the repel tests: the gibs of their Feds give numbers back up to half a minute later
def osprey(t):
    """The Osprey ("num" 2) takes four Feds for its men, they are removed (no bodies or gibs that give their numbers
    back later), the table is filled, and it reaches the corner where it drops two."""
    start(t)
    for k in range(4):
        p = t._abs((-180 + 120 * k, -150, 0))
        t.console('test_create %s %g %g %g 90 targetname %s spawnflags 16' % (FED, p[0], p[1], p[2], t.name('og')))
    t.point('trigger_relay', targetname='rm_og', killtarget='og')
    t.point('path_corner', targetname='op1', at=(0, 150, 600), target='op2', speed='300')
    t.point('path_corner', targetname='op2', at=(0, 0, 600), target='op3', speed='0')
    t.point('path_corner', targetname='op3', at=(0, 150, 600), target='op1', speed='300')
    t.point('monster_osprey', targetname='osp', at=(0, -150, 600), angles='0 90 0', target='op1', spawnflags='64',
            num='2', trigger_on_deploy='drop', trigger_on_deploy_grunt='man')
    for n in ('drop', 'man'):
        t.point('info_target', targetname=n)
    t.point('trigger_relay', targetname='rm_osp', killtarget='osp')
    t.wait(0.5)
    t.fire('osp', use='on')
    t.wait(0.5)
    t.fire('rm_og')
    full(t)
    t.mark('full')
    t.wait_for_fire('drop', 25)
    t.mark('drop')


@S.test('Osprey, no room at all: after 10 s it flies on without the men, as with a taken spot', size=TALL,
        players=1, doc=DOC, covers=('monster_osprey',))
def osprey_gives_up(t):
    osprey(t)
    for i in range(9):
        t.wait(1.0)
        fill(t)
    t.snap('h9', 'osp', 'origin')
    t.snap('h9', 'op2', 'origin')
    for i in range(3):
        t.wait(1.0)
        fill(t)
        t.snap('g%d' % i, 'osp', 'origin')
        t.snap('g%d' % i, 'op2', 'origin')
    t.fire('rm_osp')
    end(t)
    t.expect.distance('h9', 'osp', 'op2', 0, 40)
    t.expect.distance_any(['g0', 'g1', 'g2'], 'osp', 'op2', 60, 2000)
    t.expect.spawned('@' + FED, count=0, after='drop')
    never_high(t, '@' + FED)


@S.test('Osprey without room for its men: it hovers, and they come down when there is room; then it flies on',
        size=TALL, players=1, doc=DOC, covers=('monster_osprey',))
def osprey_waits(t):
    osprey(t)
    t.wait(0.2)
    t.snap('h0', 'osp', 'origin')
    t.wait(3.0)
    t.snap('h1', 'osp', 'origin')
    t.mark('room')
    free(t, 8)
    t.wait(9.0)
    t.snap('later', 'osp', 'origin')
    t.fire('rm_osp')
    t.damage('@' + FED, 5000, 8192)
    end(t)
    t.expect.moved('h0', 'h1', 'osp', delta=(0, 0, 0), tol=8)
    t.expect.spawned('@' + FED, count=2, index=SENT, after='room', within=(0.4, 1.5))
    t.expect.fired('man', count=2, after='room', within=(0.4, 1.5))
    never_high(t, '@' + FED)


def repel_case(cls, fed):
    @S.test('%s without room: it stays, and the man comes when there is room; triggered twice he comes once; a '
            'Repeatable one (8) sends one for each trigger' % cls,
            size=ROOM, players=1, doc=DOC, covers=(cls, cls + ':8'))
    def case(t):
        start(t)
        t.point(cls, targetname='rep', at=(-100, 100, 300), angles='0 270 0')
        t.point(cls, targetname='many', at=(100, 100, 300), angles='0 270 0', spawnflags='8')
        t.point('trigger_relay', targetname='rm_f', killtarget='many')
        full(t)
        for _ in range(2):
            t.fire('rep')
            t.fire('many')
            t.wait(0.1)
        t.wait(2.0)
        t.mark('room')
        free(t, 12)
        t.wait(3.0)
        t.damage('@' + fed, 5000, 8192)
        t.wait(0.5)
        end(t, 'rm_f')
        t.expect.spawned('@' + fed, count=3)
        t.expect.spawned('@' + fed, min=1, index=SENT, after='room', within=(0.4, 2.9))
        never_high(t, '@' + fed)
        t.expect.removed('rep', count=1)
    case.__name__ = 'repel_' + fed
    return case


repel_case('monster_grunt_repel', FED)
repel_case('monster_grunt_hunter_repel', HUNTER)


def look(t, pitch, yaw):
    t.look('player1', pitch, yaw)
    t.move('player1', 0, 0, 3)
    t.wait(0.2)


def place(t):
    t.move('player1', 0, 0, 3, '+attack')
    t.wait(0.3)
    t.move('player1', 0, 0, 3)
    t.wait(0.5)


@S.test('Game Master mode keeps 64 of the numbers below 2048 free: with 60 left nothing is placed, with 90 a monster '
        'is, with a number below 2048', players=1, doc='GM_MODE.md')
def game_master(t):
    t.console('mp_gmmode 1')
    t.wait(1.0)
    t.cmd('player1', 'gmon')
    t.wait(0.3)
    t.cmd('player1', 'gm')
    t.wait(0.3)
    t.teleport('player1', (-200, 0, 28), yaw=0)
    look(t, 30, 0)
    t.cmd('player1', 'gm_pick', GM_ENTRY_DEMON_SLAVE)
    t.wait(0.3)
    fill(t, 60)
    t.wait(0.2)
    t.mark('sixty')
    place(t)
    t.mark('ninety')
    free(t, 30)
    t.wait(0.7)
    t.mark('place')
    place(t)
    t.cmd('player1', 'gm_cancel')
    t.wait(0.5)
    t.cmd('player1', 'gm_leave')
    t.wait(0.3)
    t.console('mp_gmmode 0')
    end(t)
    t.expect.spawned('@monster_hunter', count=1, after='sixty')
    t.expect.spawned('@monster_hunter', count=1, index=SENT, after='place')
    never_high(t, '@monster_hunter')
