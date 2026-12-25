"""Mover prediction (docs/MOVER_PREDICTION.md): what AddToFullPack sends of a moving pusher's move.

The fields are read with `test_snap <label> <ref> mover` (the test layer fills an entity_state_t with the same
MoverPrediction_FillState the server sends; fake clients get no AddToFullPack). Keys: mover_basevelocity (velocity),
mover_startpos (angular velocity), mover_fuser1 (linear stop: stop point . direction), mover_fuser2 (angular
stop: the angle still to turn on the fastest axis), mover_iuser1 (1 linear stop, 2 angular stop, 3 linear stop that
ends the turn too; + 4 a train on path_tracks, + 8 that pitches along them), mover_endpos (velocity after the
linear stop: a func_train corner it goes straight on through), mover_impacttime / mover_starttime (the engine's own two:
always 0. With one of them set, the engine stops interpolating a pusher that shows a model).
"""

from etest import Suite

SUITE = Suite('mover', 'Mover prediction: the move sent for pushers')
S = SUITE

ZERO = [0, 0, 0]


def expect_engine_times_unused(t, label, ent):
    for f in ('mover_impacttime', 'mover_starttime'):
        t.expect.value(label, ent, f, 0)


def expect_nothing_sent(t, label, ent):
    for f in ('mover_basevelocity', 'mover_startpos', 'mover_endpos'):
        t.expect.value(label, ent, f, ZERO)
    for f in ('mover_fuser1', 'mover_fuser2', 'mover_iuser1'):
        t.expect.value(label, ent, f, 0)
    expect_engine_times_unused(t, label, ent)


@S.test('func_door moving: velocity and its linear stop; nothing once open', doc='MOVER_PREDICTION.md#entity_state_t-fields-for-pushers-deltalst')
def door(t):
    # up 96 - 8 = 88 units at 200 u/s (0.44 s); wait -1: stays open. No ORIGIN brush: the stop is (0, 0, 88)
    t.brush('func_door', size=(64, 16, 96), at=(0, 64, 0), tex='666MURMETAL', targetname='door', angles='-90 0 0',
            speed='200', wait='-1', lip='8')
    t.snap('closed', 'door', 'mover')
    t.fire('door')
    t.wait(0.2)
    t.snap('moving', 'door', 'mover')
    t.wait(0.6)
    t.snap('open', 'door', 'mover')
    expect_nothing_sent(t, 'closed', 'door')
    t.expect.value('moving', 'door', 'mover_basevelocity', [0, 0, 200], tol=0.5)
    t.expect.value('moving', 'door', 'mover_iuser1', 1)
    t.expect.value('moving', 'door', 'mover_fuser1', 88, tol=0.1)
    t.expect.value('moving', 'door', 'mover_fuser2', 0)
    expect_engine_times_unused(t, 'moving', 'door')
    t.expect.value('moving', 'door', 'mover_startpos', ZERO)
    t.expect.value('moving', 'door', 'mover_endpos', ZERO)
    expect_nothing_sent(t, 'open', 'door')


@S.test('func_door_rotating moving: angular velocity and its angular stop; nothing once open')
def door_rotating(t):
    # 90 degrees about yaw at 90 deg/s (1 s); wait -1: stays open
    t.brush('func_door_rotating', size=(96, 8, 96), at=(0, 64, 0), tex='666MURMETAL', origin=True,
            targetname='rdoor', speed='90', distance='90', wait='-1')
    t.fire('rdoor')
    t.wait(0.4)
    t.snap('moving', 'rdoor', 'mover')
    t.wait(1.0)
    t.snap('open', 'rdoor', 'mover')
    t.expect.value('moving', 'rdoor', 'mover_startpos', [0, 90, 0], tol=0.5)
    t.expect.value('moving', 'rdoor', 'mover_iuser1', 2)
    t.expect.value('moving', 'rdoor', 'mover_fuser2', 70, op='<')     # the angle still to turn: 90 - 36
    t.expect.value('moving', 'rdoor', 'mover_fuser2', 40, op='>')
    t.expect.value('moving', 'rdoor', 'mover_fuser1', 0)
    expect_engine_times_unused(t, 'moving', 'rdoor')
    t.expect.value('moving', 'rdoor', 'mover_basevelocity', ZERO)
    expect_nothing_sent(t, 'open', 'rdoor')


@S.test('func_train: the next segment is sent through a corner without a wait, not at a wait corner')
def train(t):
    # c0 -> c1 (no wait: straight on) -> c2 (wait 1: stops) -> c3 -> c0; 100 u/s, 256 units a side (2.56 s)
    t.brush('func_train', size=(32, 32, 8), at=(-128, -128, 60), tex='666MURMETAL', targetname='train',
            target='c0', speed='100', dmg='0')
    t.point('path_corner', at=(-128, -128, 64), targetname='c0', target='c1', wait='0')
    t.point('path_corner', at=(128, -128, 64), targetname='c1', target='c2', wait='0')
    t.point('path_corner', at=(128, 128, 64), targetname='c2', target='c3', wait='1')
    t.point('path_corner', at=(-128, 128, 64), targetname='c3', target='c0', wait='0')
    t.fire('train')
    t.wait(1.0)
    t.snap('to_c1', 'train', 'mover')
    t.wait(2.6)
    t.snap('to_c2', 'train', 'mover')
    t.expect.value('to_c1', 'train', 'mover_basevelocity', [100, 0, 0], tol=0.5)
    t.expect.value('to_c1', 'train', 'mover_iuser1', 1)
    t.expect.value('to_c1', 'train', 'mover_endpos', [0, 100, 0], tol=0.5)     # goes straight on to c2
    expect_engine_times_unused(t, 'to_c1', 'train')
    t.expect.value('to_c2', 'train', 'mover_basevelocity', [0, 100, 0], tol=0.5)
    t.expect.value('to_c2', 'train', 'mover_iuser1', 1)
    t.expect.value('to_c2', 'train', 'mover_endpos', ZERO)                     # c2 waits: a stop


def track(t, flags='3', **p2):
    # p1 -> p2 -> p3, a corner of 90 degrees, 100 units/s and 50 from p2 on; it goes on to the next track 0.1 s before p2
    t.point('path_track', at=(-200, 0, 32), targetname='p1', target='p2')
    t.point('path_track', at=(0, 0, 32), targetname='p2', target='p3', speed='50', **p2)
    t.point('path_track', at=(0, 200, 32), targetname='p3')
    t.brush('func_tracktrain', size=(64, 32, 32), at=(-200, 0, 32), origin=True, targetname='tt', target='p1',
            speed='100', height='4', wheels='16', bank='0', spawnflags=flags)
    t.wait(0.5)


@S.test('func_tracktrain: the next track is sent before it goes on to it, with the speed set there, then the end')
def tracktrain(t):
    track(t)
    t.snap('stands', 'tt', 'mover')
    t.fire('tt', use='on')
    t.wait(1.0)
    t.snap('to_p2', 'tt', 'mover')
    t.wait(2.0)
    t.snap('to_p3', 'tt', 'origin', 'mover')
    t.wait(5.0)
    t.snap('end', 'tt', 'mover')
    expect_nothing_sent(t, 'stands', 'tt')
    t.expect.value('to_p2', 'tt', 'mover_basevelocity', [100, 0, 0], tol=0.5)
    t.expect.value('to_p2', 'tt', 'mover_startpos', ZERO, tol=0.5)
    t.expect.value('to_p2', 'tt', 'mover_iuser1', 5)                            # a linear stop, a train on tracks
    t.expect.value('to_p2', 'tt', 'mover_fuser1', t._abs((-10, 0, 0))[0], tol=0.5)    # 0.1 s before p2
    t.expect.value('to_p2', 'tt', 'mover_fuser2', 16)                           # how far ahead it points
    t.expect.value('to_p2', 'tt', 'mover_endpos', [2.5, 49.9, 0], tol=0.5)      # to p3, at the speed of p2
    expect_engine_times_unused(t, 'to_p2', 'tt')
    # to p3 from where it left the track to p2: up to one server frame later than 0.1 s before p2
    t.expect.heading('to_p3', 'tt', 'mover_basevelocity', (0, 200, 36), 50)
    t.expect.value('to_p3', 'tt', 'mover_iuser1', 5)
    t.expect.value('to_p3', 'tt', 'mover_endpos', ZERO)                         # the track ends at p3
    expect_nothing_sent(t, 'end', 'tt')


@S.test('func_tracktrain: a track disabled, enabled or switched on the way changes what is sent; running backwards it '
        'is sent without a track, stopped not at all')
def tracktrain_changes(t):
    track(t, flags='0', altpath='q3')
    t.point('path_track', at=(0, -200, 32), targetname='q3')
    t.fire('tt', use='on')
    t.wait(0.4)
    t.snap('open', 'tt', 'mover')
    t.fire('p3', use='off')
    t.wait(0.2)
    t.snap('closed', 'tt', 'mover')
    t.fire('p3', use='on')
    t.wait(0.2)
    t.snap('open_again', 'tt', 'mover')
    t.fire('p2')                                # to its alternate path
    t.wait(0.2)
    t.snap('switched', 'tt', 'mover')
    t.fire('tt', use='set', value=-8)           # full speed back
    t.wait(0.2)
    t.snap('back', 'tt', 'mover')
    t.fire('tt', use='set', value=4)            # steered to a stop: speed 0, but the train keeps its velocity
    t.wait(0.2)
    t.snap('stopped', 'tt', 'mover', 'origin', 'velocity')
    t.wait(0.5)
    t.snap('stopped_on', 'tt', 'origin')
    t.expect.value('open', 'tt', 'mover_iuser1', 13)                            # it pitches too (no flag 1)
    t.expect.value('open', 'tt', 'mover_endpos', [5, 99.9, 0], tol=0.7)         # user control: p2 sets no speed
    t.expect.value('closed', 'tt', 'mover_iuser1', 13)
    t.expect.value('closed', 'tt', 'mover_endpos', ZERO)                        # it will end at p2
    t.expect.value('closed', 'tt', 'mover_fuser1', t._abs((0, 0, 0))[0], tol=0.5)
    t.expect.value('open_again', 'tt', 'mover_endpos', [5, 99.9, 0], tol=0.7)
    t.expect.value('switched', 'tt', 'mover_endpos', [5, -99.9, 0], tol=0.7)
    t.expect.value('back', 'tt', 'mover_basevelocity', [-100, 0, 0], tol=0.5)
    t.expect.value('back', 'tt', 'mover_iuser1', 0)
    t.expect.value('back', 'tt', 'mover_endpos', ZERO)
    expect_nothing_sent(t, 'stopped', 'tt')
    t.expect.moved('stopped', 'stopped_on', 'tt', delta=(0, 0, 0), tol=0.1)


@S.test('func_rotating: angular velocity without a stop; a func_wall sends nothing')
def rotating(t):
    t.brush('func_rotating', size=(96, 96, 8), at=(-96, 0, 0), tex='666MURMETAL', origin=True,
            targetname='disc', speed='60')
    t.brush('func_wall', size=(32, 32, 32), at=(128, 0, 0), tex='666MURMETAL', targetname='wall')
    t.fire('disc')
    t.wait(0.5)
    t.snap('spinning', 'disc', 'mover')
    t.snap('wall', 'wall', 'mover')
    t.expect.value('spinning', 'disc', 'mover_startpos', [0, 60, 0], tol=0.5)
    t.expect.value('spinning', 'disc', 'mover_iuser1', 0)
    t.expect.value('spinning', 'disc', 'mover_fuser1', 0)
    t.expect.value('spinning', 'disc', 'mover_fuser2', 0)
    expect_engine_times_unused(t, 'spinning', 'disc')
    expect_nothing_sent(t, 'wall', 'wall')


@S.test('a movewith child sends no move of its own: it is predicted through its parent', players=1,
        doc='MOVER_PREDICTION.md#merging-with-movewith')
def movewith_child(t):
    # a lift (func_door, up 88 at 100 u/s) with a solid child (func_wall) and a child door (func_door, Move with the
    # lift) that opens sideways while the lift moves; the player watches from beside it
    t.brush('func_door', size=(64, 64, 16), at=(0, 96, 0), tex='666MURMETAL', targetname='lift', angles='-90 0 0',
            speed='100', wait='-1', lip='-72')
    t.brush('func_wall', size=(64, 8, 32), at=(0, 132, 16), tex='666MURMETAL', targetname='rail', movewith='lift')
    t.brush('func_door', size=(8, 48, 32), at=(-28, 96, 16), tex='666MURMETAL', targetname='gate', movewith='lift',
            angles='0 90 0', speed='40', wait='-1', lip='8')
    t.teleport('player1', (-160, 96, 0))
    t.fire('lift')
    t.fire('gate')
    t.wait(0.3)
    for n in ('lift', 'rail', 'gate'):
        t.snap('moving', n, 'mover', 'fullpack_iuser4:player1', 'fullpack_basevelocity:player1')
    x = t.expect
    x.value('moving', 'lift', 'mover_basevelocity', [0, 0, 100], tol=0.5)              # the parent: its move
    x.value('moving', 'lift', 'fullpack_basevelocity:player1', [0, 0, 100], tol=0.5)
    for n in ('rail', 'gate'):
        expect_nothing_sent(t, 'moving', n)                                            # children: none of their own
        x.value('moving', n, 'fullpack_iuser4:player1', 0, op='>')                     # placed on the lift
        x.value('moving', n, 'fullpack_basevelocity:player1', ZERO)


@S.test('a pusher blocked by someone sends no move while it stands, and its move again once free', players=2)
def blocked(t):
    # a func_train driving +x pins player2 against a wall: the engine keeps its velocity while it stands, so the move
    # sent would carry it through him on every client. It starts touching him, he touches the wall: no gap that a
    # short server frame's step would still fit into
    t.brush('func_train', size=(32, 32, 32), at=(38, 200, 0), tex='666MURMETAL', targetname='bt', target='b0',
            speed='100', dmg='0', spawnflags='64')
    t.point('path_corner', at=(38, 200, 16), targetname='b0', target='b1', wait='0')
    t.point('path_corner', at=(150, 200, 16), targetname='b1', target='b0', wait='0')
    t.brush('func_wall', size=(32, 64, 96), at=(102, 200, 0), tex='666MURMETAL', targetname='bwall')
    t.teleport('player2', (70, 200, 0))
    t.fire('bt')
    t.wait(3.0)
    t.snap('held1', 'bt', 'origin', 'mover')
    t.wait(0.5)
    t.snap('held2', 'bt', 'origin', 'mover')
    t.teleport('player2', (-150, -150, 0))
    t.wait(0.5)
    t.snap('free', 'bt', 'mover')
    t.expect.moved('held1', 'held2', 'bt', (0, 0, 0), tol=0.1)                   # it stands
    for lab in ('held1', 'held2'):
        expect_nothing_sent(t, lab, 'bt')                                         # and says so
    t.expect.value('free', 'bt', 'mover_iuser1', 1)                               # moving to its corner again


@S.test('func_platrot: its turn ends at its linear stop (iuser1 3)')
def platrot(t):
    t.brush('func_platrot', size=(64, 64, 16), at=(0, 160, 0), tex='666MURMETAL', origin=True, targetname='pr',
            speed='50', height='64', rotation='90', spawnflags='1')
    t.fire('pr')
    t.wait(0.4)
    t.snap('moving', 'pr', 'mover')
    t.expect.value('moving', 'pr', 'mover_iuser1', 3)
    expect_engine_times_unused(t, 'moving', 'pr')


@S.test('func_door_rotating turning more than 360 degrees: the angle still to turn is sent')
def door_rotating_450(t):
    # 450 degrees at 90 deg/s (5 s); at 0.4 s about 414 are left: the stop angle itself (450) would be read modulo 360
    t.brush('func_door_rotating', size=(96, 8, 96), at=(0, -160, 0), tex='666MURMETAL', origin=True,
            targetname='rdoor450', speed='90', distance='450', wait='-1')
    t.fire('rdoor450')
    t.wait(0.4)
    t.snap('moving', 'rdoor450', 'mover')
    t.expect.value('moving', 'rdoor450', 'mover_iuser1', 2)
    t.expect.value('moving', 'rdoor450', 'mover_fuser2', 440, op='<')
    t.expect.value('moving', 'rdoor450', 'mover_fuser2', 380, op='>')
    expect_engine_times_unused(t, 'moving', 'rdoor450')
