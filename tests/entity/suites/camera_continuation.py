"""trigger_camera "Movement continuation" (movement_continuation; Featureful b2bc686d): what it does with its path
when it is used a second time. The path: c1 (the camera passes it when it starts, as in Half-Life), c2 100 units
north of the camera, c3 300 units east of c2. Its hold time (1.2 s) ends on the way to c3."""

from etest import Suite

SUITE = Suite('camera_continuation', 'trigger_camera Movement continuation: path start, restart, continue', players=1)
S = SUITE
DOC = 'LOGIC_ENTITIES.md'
START, C2, C3 = (-150, -100, 100), (-150, 0, 100), (150, 0, 100)
FRAME = 51      # the camera's way in the longest frame (200 units a second; the engine caps a frame at 0.25 s)


def path_camera(t, **kv):
    """Freeze Player (4) and Instant Move (64): it flies straight at the path's speed."""
    t.point('info_target', targetname='look', at=(200, 200, 40))
    for n, at, to in (('c1', (150, -200, 100), 'c2'), ('c2', C2, 'c3'), ('c3', C3, '')):
        t.point('info_target', targetname='pass_' + n)
        t.point('path_corner', targetname=n, at=at, target=to, speed='200', message='pass_' + n)
    t.point('trigger_camera', targetname='cam', at=START, target='look', moveto='c1', wait='1.2',
            spawnflags=str(4 | 64), speed='200', acceleration='500', deceleration='500', **kv)
    t.point('info_target', targetname='start', at=START)
    t.point('info_target', targetname='end', at=C3)


def use_twice(t):
    """Snapshots: 'off' after the first run, 'on' just after the second one started; the mark 'again' between them."""
    t.fire('cam', activator='player1')
    t.wait(1.8)
    t.snap('off', 'cam', 'origin')
    t.mark('again')
    t.fire('cam', activator='player1')
    t.wait_frames(1)
    t.snap('on', 'cam', 'origin', 'movedir')
    t.snap('on', 'start', 'origin')


@S.test('trigger_camera without the key: used again it flies from where it is into the start of its path, to c2 '
        '(Half-Life)', players=1, doc=DOC, covers=('trigger_camera', 'trigger_camera.moveto'))
def key_absent(t):
    path_camera(t)
    use_twice(t)
    t.wait(0.5)
    t.expect.moved('off', 'on', 'cam', delta=(0, 0, 0), tol=FRAME)
    t.expect.value('on', 'cam', 'movedir', [-1, 0, 0], tol=0.2)
    t.expect.used('pass_c1', count=1, after='again')


@S.test('trigger_camera "Movement continuation" 0, Move to path start and continue: the same as without the key',
        players=1, doc=DOC, covers=('trigger_camera', 'trigger_camera.movement_continuation=0'))
def path_start(t):
    path_camera(t, movement_continuation='0')
    use_twice(t)
    t.wait(0.5)
    t.expect.moved('off', 'on', 'cam', delta=(0, 0, 0), tol=FRAME)
    t.expect.value('on', 'cam', 'movedir', [-1, 0, 0], tol=0.2)
    t.expect.used('pass_c1', count=1, after='again')


@S.test('trigger_camera "Movement continuation" 1, Restart from initial position: used again it is back where it was '
        'and flies the path from its start', players=1, doc=DOC,
        covers=('trigger_camera', 'trigger_camera.movement_continuation=1'))
def restart(t):
    path_camera(t, movement_continuation='1')
    use_twice(t)
    t.wait(0.7)
    t.expect.moved('off', 'on', 'cam', min_dist=100)
    t.expect.distance('on', 'cam', 'start', 0, FRAME, flat=False)
    t.expect.value('on', 'cam', 'movedir', [0, 1, 0], tol=0.2)
    t.expect.used('pass_c1', count=1, after='again')
    t.expect.used('pass_c2', count=1, after='again')


@S.test('trigger_camera "Movement continuation" 2, Continue movement from last position: used again it flies on to c3, '
        'without a second pass of c1 and c2; at the end of its path it stays there', players=1, doc=DOC,
        covers=('trigger_camera', 'trigger_camera.movement_continuation=2'))
def go_on(t):
    path_camera(t, movement_continuation='2')
    use_twice(t)
    t.wait(1.8)
    t.snap('end', 'cam', 'origin')
    t.snap('end', 'end', 'origin')
    t.mark('third')
    t.fire('cam', activator='player1')
    t.wait(0.8)
    t.snap('third', 'cam', 'origin')
    t.expect.moved('off', 'on', 'cam', delta=(0, 0, 0), tol=FRAME)
    t.expect.value('on', 'cam', 'movedir', [1, 0, 0], tol=0.2)
    t.expect.not_used('pass_c1', after='again')
    t.expect.not_used('pass_c2', after='again')
    t.expect.used('pass_c3', count=1, after='again')
    # it stops up to two frames short: the first frame counts twice (Use and think), the last one before it is flown
    t.expect.distance('end', 'cam', 'end', 0, 2 * FRAME, flat=False)
    t.expect.moved('end', 'third', 'cam', delta=(0, 0, 0), tol=1)


@S.test('trigger_camera "Movement continuation" 2 whose next path_corner was removed while it was off: it has the view '
        'again and stays where it is', players=1, doc=DOC,
        covers=('trigger_camera', 'trigger_camera.movement_continuation=2'))
def go_on_corner_removed(t):
    path_camera(t, movement_continuation='2')
    t.point('trigger_relay', targetname='rem', killtarget='c3')
    t.fire('cam', activator='player1')
    t.wait(1.5)
    t.fire('rem')
    t.wait(0.3)
    t.snap('off', 'cam', 'origin')
    t.mark('again')
    t.fire('cam', activator='player1')
    t.wait(0.8)
    t.snap('on', 'cam', 'origin')
    t.expect.removed('c3')
    t.expect.setview('player1', 'cam', count=1, after='again')
    t.expect.moved('off', 'on', 'cam', delta=(0, 0, 0), tol=1)
