"""path_tracks that are removed (killtarget) while something goes by them: func_tracktrain, func_vehicle,
func_trackchange and func_trackautochange held bare pointers to them and read freed memory. A train whose track or next
track is gone stops as at a dead end; a platform goes on without the track. The track in front of it, the one it is on,
the one behind and an alternate one; the platforms' own tracks and their neighbors."""

from etest import Suite

SUITE = Suite('track_removed', 'path_tracks removed under a train, a vehicle and a track change')
S = SUITE
DOC = 'FGD path_track, func_tracktrain'
ZERO = [0, 0, 0]


def track(t, flags='3', p1={}, p2={}):
    # p1 -> p2 -> p3, a corner of 90 degrees; 100 units/s: at p2 after 2 s
    t.point('path_track', at=(-200, 0, 32), targetname='p1', target='p2', **p1)
    t.point('path_track', at=(0, 0, 32), targetname='p2', target='p3', **p2)
    t.point('path_track', at=(0, 200, 32), targetname='p3', netname='at_p3')
    t.point('info_target', targetname='at_p3', at=(200, -200, 0))
    t.brush('func_tracktrain', size=(64, 32, 32), at=(-200, 0, 32), origin=True, targetname='tt', target='p1',
            speed='100', height='4', wheels='16', bank='0', spawnflags=flags)


def kill(t, *names):
    for n in names:
        t.point('trigger_relay', targetname='kill_' + n, killtarget=n)


def alive(t):
    """The server still runs: a relay after the test's last step"""
    t.point('trigger_relay', targetname='after', target='alive', triggerstate='2')
    t.point('info_target', targetname='alive', at=(200, 200, 0))


def expect_stopped(t, first, then):
    t.expect.value(first, 'tt', 'speed', 0)
    t.expect.value(first, 'tt', 'velocity', ZERO)
    t.expect.moved(first, then, 'tt', delta=ZERO, tol=0.1)


@S.test('func_tracktrain: the track it is on is removed while it runs: it stops there; started again it stops again',
        doc=DOC, covers=('func_tracktrain', 'path_track'))
def under(t):
    track(t)
    kill(t, 'p1')
    alive(t)
    t.wait(0.5)
    t.fire('tt', use='on')
    t.wait(1.0)
    t.snap('runs', 'tt', 'origin', 'speed')
    t.fire('kill_p1')
    t.wait(0.2)
    t.snap('stopped', 'tt', 'origin', 'speed', 'velocity')
    t.wait(1.0)
    t.snap('stopped_on', 'tt', 'origin')
    t.fire('tt', use='on')
    t.wait(0.2)
    t.snap('again', 'tt', 'origin', 'speed', 'velocity')
    t.wait(0.5)
    t.snap('again_on', 'tt', 'origin')
    t.fire('after')
    t.wait(0.1)
    t.expect.value('runs', 'tt', 'speed', 100)
    expect_stopped(t, 'stopped', 'stopped_on')
    t.expect.moved('runs', 'stopped', 'tt', delta=(5, 0, 0), tol=6)
    expect_stopped(t, 'again', 'again_on')
    t.expect.moved('stopped', 'again', 'tt', delta=ZERO, tol=0.1)
    t.expect.fired('alive', count=1)


@S.test('func_tracktrain: the next track is removed: it stops where it is and fires the dead-end target of its track',
        doc=DOC, covers=('func_tracktrain', 'path_track.netname'))
def next_one(t):
    track(t, p1={'netname': 'at_p1'})
    t.point('info_target', targetname='at_p1', at=(200, -200, 0))
    kill(t, 'p2')
    alive(t)
    t.wait(0.5)
    t.fire('tt', use='on')
    t.wait(1.0)
    t.snap('runs', 'tt', 'origin', 'speed')
    t.mark('go')
    t.fire('kill_p2')
    t.wait(0.2)
    t.snap('stopped', 'tt', 'origin', 'speed', 'velocity')
    t.wait(1.5)
    t.snap('stopped_on', 'tt', 'origin')
    t.fire('after')
    t.wait(0.1)
    t.expect.value('runs', 'tt', 'speed', 100)
    expect_stopped(t, 'stopped', 'stopped_on')
    t.expect.moved('runs', 'stopped', 'tt', delta=(5, 0, 0), tol=6)
    t.expect.fired('at_p1', count=1, after='go')
    t.expect.not_fired('at_p3')
    t.expect.fired('alive', count=1)


@S.test('func_tracktrain: the track behind it is removed: it runs on to the end; sent back it stops at the first track '
        'that is left (as at every end it backs into, up to 0.1 s before it)', doc=DOC, covers=('func_tracktrain', 'path_track'))
def behind(t):
    track(t, flags='0')
    kill(t, 'p1')
    alive(t)
    t.wait(0.5)
    t.fire('tt', use='on')
    t.wait(2.5)
    t.fire('kill_p1')
    t.wait(0.5)
    t.snap('runs', 'tt', 'origin', 'speed')
    t.wait(1.5)
    t.snap('end', 'tt', 'origin', 'speed', 'velocity')
    t.fire('tt', use='set', value=-4)
    t.wait(2.5)
    t.snap('stopped', 'tt', 'origin', 'speed')
    t.wait(1.0)
    t.snap('stopped_on', 'tt', 'origin')
    t.snap('stopped', 'p2', 'origin')
    t.snap('end', 'p3', 'origin')
    t.fire('after')
    t.wait(0.1)
    t.expect.value('runs', 'tt', 'speed', 100)
    t.expect.distance('end', 'tt', 'p3', 0, 2)
    t.expect.fired('at_p3', count=1)
    t.expect.distance('stopped', 'tt', 'p2', 0, 14)
    t.expect.value('stopped', 'tt', 'speed', 0)
    t.expect.moved('stopped', 'stopped_on', 'tt', delta=ZERO, tol=0.1)
    t.expect.fired('alive', count=1)


@S.test('func_tracktrain: the alternate track the path is switched to is removed: the path ends at the switch, not on '
        'the main track; switched back the train goes on there', doc=DOC,
        covers=('func_tracktrain', 'path_track.altpath'))
def alternate(t):
    track(t, p2={'altpath': 'q3', 'netname': 'at_p2'})
    t.point('path_track', at=(0, -200, 32), targetname='q3')
    t.point('info_target', targetname='at_p2', at=(200, -200, 0))
    kill(t, 'q3')
    alive(t)
    t.wait(0.5)
    t.fire('p2')                    # to its alternate path
    t.fire('tt', use='on')
    t.wait(1.0)
    t.fire('kill_q3')
    t.wait(1.5)
    t.snap('stopped', 'tt', 'origin', 'speed', 'velocity')
    t.wait(1.0)
    t.snap('stopped_on', 'tt', 'origin')
    t.snap('stopped', 'p2', 'origin')
    t.fire('p2')                    # back to the main path
    t.fire('tt', use='on')
    t.wait(2.5)
    t.snap('end', 'tt', 'origin', 'speed')
    t.snap('end', 'p3', 'origin')
    t.fire('after')
    t.wait(0.1)
    t.expect.distance('stopped', 'tt', 'p2', 0, 2)
    expect_stopped(t, 'stopped', 'stopped_on')
    t.expect.fired('at_p2', count=1)
    t.expect.distance('end', 'tt', 'p3', 0, 2)
    t.expect.fired('at_p3', count=1)
    t.expect.fired('alive', count=1)


@S.test('func_vehicle: its tracks are removed while it drives: it drives on, and stops and starts as before (it only '
        'starts at a track)', doc='FEATUREFUL_OPTIONS.md#func_vehicle', size=(512, 512, 200),
        covers=('func_vehicle', 'path_track'))
def vehicle(t):
    # without a driver it slows by 20 every 0.1 s: about 225 units, to the west
    t.point('path_track', at=(150, 0, 16), targetname='v1', target='v2')
    t.point('path_track', at=(-200, 0, 16), targetname='v2')
    t.brush('func_vehicle', size=(64, 64, 16), at=(150, 0, 0), origin=True, targetname='car', target='v1',
            speed='300', sounds='0', length='64', width='32', height='4', dmg='0')
    kill(t, 'v1', 'v2')
    alive(t)
    t.wait(0.3)
    t.fire('car')
    t.wait(0.3)
    t.snap('runs', 'car', 'origin')
    t.fire('kill_v1')
    t.fire('kill_v2')
    t.wait(0.5)
    t.snap('runs_on', 'car', 'origin')
    t.wait(1.5)
    t.snap('stands', 'car', 'origin', 'speed')
    t.fire('car')
    t.wait(0.3)
    t.snap('again', 'car', 'origin')
    t.fire('after')
    t.wait(0.1)
    t.expect.moved('runs', 'runs_on', 'car', min_dist=40)
    t.expect.value('stands', 'car', 'speed', 0)
    t.expect.moved('stands', 'again', 'car', min_dist=20)
    t.expect.fired('alive', count=1)


def lift(t, cls, x=0):
    """A platform with a standing train on it, 64 up; 64 units/s: 1 s for its way"""
    t.point('path_track', targetname='top', target='top_next', at=(x, 0, 80))
    t.point('path_track', targetname='top_next', at=(x, 200, 80))
    t.point('path_track', targetname='bot', target='bot_next', at=(x, 0, 16))
    t.point('path_track', targetname='bot_next', at=(x, 200, 16))
    t.brush('func_tracktrain', targetname='tt', size=(32, 32, 16), at=(x, 0, 80), origin=True, target='top',
            speed='50', height='0', wheels='16', spawnflags='3')
    t.brush(cls, targetname='lift', size=(64, 64, 16), at=(x, 0, 56), tex='666MURMETAL', origin=True, toptrack='top',
            bottomtrack='bot', train='tt', speed='64', height='64')


@S.test('func_trackchange: the track it carries the train to is removed on the way: both arrive, the train started '
        'there stops at once; back up it goes as any elevator', doc='FGD Trackchange', players=1,
        covers=('func_trackchange.bottomtrack', 'func_trackchange.toptrack'))
def trackchange_arrival(t):
    lift(t, 'func_trackchange')
    kill(t, 'bot')
    alive(t)
    t.wait(2.5)                     # Find runs 2 s after the start
    t.snap('up', 'tt', 'origin')
    t.snap('up', 'lift', 'origin')
    t.fire('lift', activator='player1')
    t.wait(0.4)
    t.fire('kill_bot')
    t.wait(1.2)
    t.snap('down', 'tt', 'origin')
    t.snap('down', 'lift', 'origin')
    t.fire('tt', use='on')
    t.wait(0.3)
    t.snap('stopped', 'tt', 'origin', 'speed', 'velocity')
    t.wait(0.3)
    t.snap('stopped_on', 'tt', 'origin')
    t.fire('lift', activator='player1')
    t.wait(1.5)
    t.snap('up_again', 'lift', 'origin')
    t.fire('after')
    t.wait(0.1)
    t.expect.moved('up', 'down', 'lift', delta=(0, 0, -64), tol=2)
    t.expect.moved('up', 'down', 'tt', delta=(0, 0, -64), tol=2)
    expect_stopped(t, 'stopped', 'stopped_on')
    t.expect.moved('down', 'up_again', 'lift', delta=(0, 0, 64), tol=2)
    t.expect.fired('alive', count=1)


def removed_first_case(cls):
    @S.test('%s: its tracks and the ones behind them are removed: it still goes down and up, the server runs on' % cls,
            doc='FGD Trackchange', players=1, covers=('%s.bottomtrack' % cls, '%s.toptrack' % cls))
    def case(t):
        lift(t, cls)
        kill(t, 'top', 'bot', 'top_next', 'bot_next')
        alive(t)
        t.wait(2.5)
        t.fire('kill_top_next')
        t.fire('kill_bot_next')
        t.wait(0.3)
        t.fire('lift', activator='player1')
        t.wait(1.5)
        t.fire('kill_top')
        t.fire('kill_bot')
        t.wait(0.3)
        t.snap('a', 'lift', 'origin')
        t.fire('lift', activator='player1')
        t.wait(1.5)
        t.snap('b', 'lift', 'origin')
        t.fire('tt', use='on')
        t.wait(0.2)
        t.fire('lift', activator='player1')
        t.fire('lift', activator='tt')
        t.wait(1.5)
        t.fire('after')
        t.wait(0.1)
        t.expect.fired('alive', count=1)
        if cls == 'func_trackchange':       # the auto one moves only when its train drives onto it
            t.expect.moved('a', 'b', 'lift', delta=(0, 0, 64), tol=2)
    case.__name__ = '%s_tracks' % cls.replace('func_', '')
    return case


for _c in ('func_trackchange', 'func_trackautochange'):
    removed_first_case(_c)
