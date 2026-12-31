"""point_camera: the screens of a map show at most 8 cameras (WSCREEN_MAX_CAMERAS); more: a console line, and that screen
stays black. Its own suite: the numbers are given to the map's cameras once. Then how many entities a player gets for the
cameras: as many as an update has room for besides his own (point_camera.cpp: PointCamera_SetRoom, 256 less 24), new ones
as fast as their size allows (CAMERA_NEW_BYTES). Those tests use the first test's camera cam0, for the map has no other
left, and the entities are in that test's room."""

from etest import Suite

SUITE = Suite('cameras_limit', 'point_camera: more cameras on screens than a map can have, and more entities than an '
              'update has room for', players=2)
S = SUITE
SUITE.server_args = ('+developer', '1')    # console notes
CAMERA_BIT = 0x40       # kRenderFxCameraEntityBit
SEEN = 130              # entities in cam0's view, that nobody in another room sees himself
OWN = 110               # in the last test's room
WORN = 24               # attached to player2


@S.test('10 screens with 10 cameras: 8 cameras are sent, each with its own number, the last two screens have none; a second '
        'screen on a camera takes no number; a removed camera gives its number to nobody; the console names the cameras that '
        'are too many, at the start and on a change, and never says that they are missing', players=1,
        covers=('point_camera', 'vgui_screen.camera'))
def limit(t):
    for i in range(10):
        t.point('point_camera', targetname='cam%d' % i, at=(-225 + 50 * i, -200, 128), FOV=str(40 + i))
        t.point('vgui_screen', targetname='scr%d' % i, at=(-200 + 40 * i, 250, 64), angles='0 270 0', camera='cam%d' % i, width='32')
    t.point('point_camera', targetname='cam10', at=(0, -200, 160), FOV='50')    # no screen shows it at the start
    t.point('vgui_screen', at=(0, 250, 164), angles='0 270 0', camera='cam3', width='33')
    t.point('trigger_relay', targetname='kill', killtarget='cam2')
    t.point('trigger_changevalue', targetname='ninth', target='scr2', m_iszValueName='camera', m_iszNewValue=t.name('cam10'))
    t.mark('fu')
    t.cmd('player1', 'fullupdate')
    t.wait(1.5)
    t.mark('kill')
    t.fire('kill')
    t.wait(0.2)
    t.fire('ninth')
    t.wait(0.2)
    for name in ('cam8', 'cam9', 'cam10'):
        t.expect.console('point_camera "%s": the map\'s screens already show 8 other cameras, so screens set to this one '
                         'stay black' % t.name(name))
    t.expect.no_console('no point_camera named')
    for i in range(8):
        t.expect.msg('WScreen', to='player1', min=1, after='fu', until='kill', fields={'op': 6, 'fov': 40 + i})
    for i in (8, 9, 10):
        t.expect.msg('WScreen', count=0, after='fu', fields={'op': 6, 'fov': 40 + i})
    t.expect.msg('WScreen', to='player1', count=2, after='fu', until='kill', fields={'op': 0, 'camera': 0})
    for n in range(1, 9):
        t.expect.msg('WScreen', to='player1', min=1, after='fu', until='kill', fields={'op': 0, 'camera': n})
    t.expect.msg('WScreen', to='player1', count=1, after='fu', until='kill', fields={'op': 0, 'camera': 4, 'width': 33})
    t.expect.msg('WScreen', count=1, after='kill', fields={'op': 7, 'camera': 0})


def watch(t):
    """a screen with the first test's cam0"""
    t.point('vgui_screen', at=(32, 200, 40), angles='0 270 0', camera='=' + SUITE.tests[0].name('cam0'), width='64', height='48')


def room(t, other, at):
    """a place in the room of another test, for this one's coordinates"""
    return (other.room[0] - t.room[0] + at[0], other.room[1] - t.room[1] + at[1], at[2])


def come(t, seconds):
    """player1 steps from behind the screen, where he watches no camera, in front of it, and stays there for `seconds`"""
    t.teleport('player1', (0, 240, 0), yaw=90)
    t.fullpack('player1')
    t.wait(0.5)
    t.snap('behind', '=' + SUITE.tests[1].name('seen0'), 'fullpack_had:player1')
    t.teleport('player1', (0, 0, 0), yaw=90)
    t.wait(seconds)
    t.expect.value('behind', '=' + SUITE.tests[1].name('seen0'), 'fullpack_had:player1', 0)


def always(t, label, *names):
    """in all of player1's updates since the last t.fullpack"""
    for name in names:
        t.snap(label, name, 'fullpack_had:player1', 'fullpack_missed:player1', 'fullpack_most:player1')
        t.expect.value(label, name, 'fullpack_had:player1', 5, op='>=')
        t.expect.value(label, name, 'fullpack_missed:player1', 0)


@S.test('130 entities that only the camera sees are in the player\'s update 0.8 seconds after he stepped in front of the '
        'screen, all of them, marked as the camera\'s, and stay in every one while he walks', players=1, covers=('point_camera',))
def pieces(t):
    # new ones take 384 bytes every 0.1 seconds at most, one of these about 10: 0.4 seconds
    watch(t)
    for i in range(SEEN):
        t.point('env_model', targetname='seen%d' % i, model='models/w_mini.mdl',
                at=room(t, SUITE.tests[0], (-60 + 30 * (i // 15), -225 + 25 * (i % 3), 60 + 30 * (i // 3 % 5))))
    come(t, 0.8)
    t.fullpack('player1')       # counts from here
    t.snap('stood', 'player1', 'origin')
    t.walk('player1', 0, 200, 0.6)
    t.snap('side', 'player1', 'origin')
    for forward, side in ((0, -200), (-200, 0), (200, 0)):
        t.walk('player1', forward, side, 0.6)
    always(t, 'walked', *['seen%d' % i for i in range(SEEN)])
    t.snap('mark', 'seen%d' % (SEEN - 1), 'fullpack:player1')
    t.expect.moved('stood', 'side', 'player1', min_dist=30)
    t.expect.value('walked', 'seen0', 'fullpack_most:player1', SEEN, op='>=')
    t.expect.value('mark', 'seen%d' % (SEEN - 1), 'fullpack:player1', CAMERA_BIT)


@S.test('a player with 24 things attached to him takes more than new ones may take at once: he still comes, with all of them, '
        'and the 130 entities after him too', players=2, covers=('point_camera',))
def worn(t):
    watch(t)
    for i in range(WORN):
        t.point('env_model', targetname='worn%d' % i, model='models/w_mini.mdl', at=(-200 + 40 * (i % 8), -200 + 40 * (i // 8), 0))
        t.attach('worn%d' % i, 'player2')
    t.teleport('player2', room(t, SUITE.tests[0], (0, -200, 0)), yaw=90)
    come(t, 1.2)
    t.fullpack('player1')       # counts from here
    t.wait(1.0)
    always(t, 'there', 'player2', *['worn%d' % i for i in range(WORN)])
    always(t, 'there', *['=' + SUITE.tests[1].name('seen%d' % i) for i in (0, SEEN - 1)])


@S.test('more than an update has room for: the player comes from the room before, where the camera has 130 for him, into one '
        'with 110 entities of his own. From his first update there he has all of them, the camera only gets what is left, and '
        'no update is larger than the engine\'s 256', players=1, covers=('point_camera',))
def own_first(t):
    watch(t)
    for i in range(OWN):
        t.point('env_model', targetname='own%d' % i, model='models/w_mini.mdl', at=(-225 + 45 * (i % 11), -200 + 40 * (i // 11), 0))
    before = SUITE.tests[1]
    first, last = ('=' + before.name('seen%d' % i) for i in (0, SEEN - 1))
    t.teleport('player1', room(t, before, (0, 0, 0)), yaw=90)
    t.fullpack('player1')
    t.wait(1.5)
    t.snap('before', last, 'fullpack_had:player1')
    t.teleport('player1', (0, 0, 0), yaw=90)
    t.fullpack('player1')       # counts from here
    t.wait(3.0)
    always(t, 'here', *['own%d' % i for i in range(OWN)])
    t.fullpack('player1')
    t.wait(1.0)
    always(t, 'late', first)
    t.snap('late', last, 'fullpack_had:player1')
    t.snap('mark', 'own0', 'fullpack:player1')
    t.expect.value('before', last, 'fullpack_had:player1', 5, op='>=')
    t.expect.value('here', 'own0', 'fullpack_most:player1', 200, op='>=')
    t.expect.value('here', 'own0', 'fullpack_most:player1', 256, op='<=')
    t.expect.value('late', last, 'fullpack_had:player1', 0)
    t.expect.value('mark', 'own0', 'fullpack:player1', 0)
