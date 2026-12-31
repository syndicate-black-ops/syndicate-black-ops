"""point_camera and the key "camera" of vgui_screen (sdk/syndicate.fgd): what the server sends of a camera (WScreen CAMERA:
place, angles, field of view, framerate, on or off) and of the screen that shows it (its number); the camera switched, removed, on a
parent; the screen changed to another camera. Then the entities of the camera's place in a player's update (test_fullpack):
marked as the camera's (kRenderFxCameraEntityBit), and only while he can see the screen. The picture itself is made by the
client. A camera that is moved while a player watches it: suite cameras_moved. A map's screens show at most 8 cameras:
suite cameras_limit."""

from etest import Suite

SUITE = Suite('cameras', 'point_camera: a camera\'s live picture on a vgui_screen (server side)', players=1)
S = SUITE
SUITE.server_args = ('+developer', '1')    # console notes
DEFINE, STATE, CAMERA, SHOW = 0, 1, 6, 7
F_ACTIVE, F_NOINPUT = 1, 8
ON, PARENT = 1, 2
CAMERA_BIT = 0x40       # kRenderFxCameraEntityBit


def far(t, at):
    """a place in the room of a neighboring test: sealed off, never in the player's PVS"""
    return (at[0] + (640 if t.room[0] < 0 else -640), at[1], at[2])


@S.test('a screen with Camera: the camera\'s place, angles and field of view are sent, and the screen has a camera\'s number, '
        'no panel layout and takes no input', players=1,
        covers=('point_camera', 'point_camera.targetname', 'point_camera.angles', 'point_camera.FOV', 'vgui_screen.camera'))
def define(t):
    t.point('point_camera', targetname='cam', at=(50, -100, 128), angles='10 90 0', FOV='75')
    t.point('vgui_screen', at=(0, 250, 64), angles='0 270 0', camera='cam', width='96', height='72')
    t.mark('fu')
    t.cmd('player1', 'fullupdate')
    t.wait(1.0)
    t.expect.msg('WScreen', to='player1', count=1, after='fu',
                 fields={'op': CAMERA, 'flags': ON, 'fov': 75, 'framerate': 15, 'origin': list(t._abs((50, -100, 128))), 'angles': [1820, 16384, 0]})
    t.expect.msg('WScreen', to='player1', count=1, after='fu',
                 fields={'op': DEFINE, 'origin': list(t._abs((0, 250, 64))), 'panel': 'camera', 'flags': F_ACTIVE | F_NOINPUT,
                         'width': 96, 'height': 72})
    t.expect.msg('WScreen', count=0, after='fu',
                 fields={'op': DEFINE, 'origin': list(t._abs((0, 250, 64))), 'camera': 0})
    t.expect.not_precached('ui/scripts/screens/camera.res')
    t.expect.not_precached('ui/scripts/screens/example_screen.res')


@S.test('Field of view: empty, 0, less than 0 or no number is 90; below 5 it is 5, above 140 it is 140', players=1,
        covers=('point_camera.FOV',))
def fov(t):
    cases = (('none', None, 90), ('zero', '0', 90), ('neg', '-20', 90), ('text', 'wide', 90), ('nan', 'nan', 90),
             ('inf', 'inf', 140), ('small', '1', 5), ('big', '500', 140), ('own', '33.5', 33.5))
    for i, (name, value, _want) in enumerate(cases):
        t.point('point_camera', targetname=name, at=(-200 + 40 * i, 0, 100), FOV=value)
    t.wait(0.1)
    for name, _value, want in cases:
        t.snap('s', name, 'kv:FOV')
        t.expect.value('s', name, 'kv:FOV', want)


@S.test('Framerate: empty, 0 or no number is 15; below 1 it is 1, above 60 it is 60, each with a console line', players=1,
        covers=('point_camera.framerate',))
def framerate(t):
    cases = (('none', None, 15), ('zero', '0', 15), ('text', 'fast', 15), ('nan', 'nan', 15), ('thirty', '30', 30),
             ('one', '1', 1), ('sixty', '60', 60), ('low', '0.2', 1), ('neg', '-5', 1), ('high', '144', 60))
    for i, (name, value, _want) in enumerate(cases):
        t.point('point_camera', targetname=name, at=(-200 + 40 * i, 0, 100), framerate=value)
    t.wait(0.1)
    for name, _value, want in cases:
        t.snap('s', name, 'kv:framerate')
        t.expect.value('s', name, 'kv:framerate', want)
    for name, value, want in (('low', '0.2', 1), ('neg', '-5', 1), ('high', '144', 60)):
        t.expect.console('point_camera "%s": Framerate %s is not between 1 and 60, so it is %d' % (t.name(name), value, want))
    for name in ('zero', 'text', 'thirty', 'one', 'sixty'):
        t.expect.no_console('point_camera "%s": Framerate' % t.name(name))


@S.test('Framerate 30 is sent with the camera; trigger_changevalue: the new one goes to everybody at once, a value out of '
        'range as its limit, the same value again too', players=1, covers=('point_camera.framerate', 'trigger_changevalue'))
def framerate_changed(t):
    t.point('point_camera', targetname='cam', at=(50, -100, 128), framerate='30')
    t.point('vgui_screen', at=(0, 250, 64), angles='0 270 0', camera='cam')
    for name, value in (('to20', '20'), ('to500', '500'), ('to0', '0')):
        t.point('trigger_changevalue', targetname=name, target='cam', m_iszValueName='framerate', m_iszNewValue=value)
    t.mark('fu')
    t.cmd('player1', 'fullupdate')
    t.wait(1.0)
    t.expect.msg('WScreen', to='player1', count=1, after='fu', within=(0, 0.9), fields={'op': CAMERA, 'framerate': 30})
    for name, want in (('to20', 20), ('to500', 60), ('to0', 15)):
        t.mark(name)
        t.fire(name)
        t.wait(0.2)
        t.expect.msg('WScreen', count=1, after=name, within=(0, 0.15), fields={'op': CAMERA, 'flags': ON, 'framerate': want})
        t.snap(name, 'cam', 'kv:framerate')
        t.expect.value(name, 'cam', 'kv:framerate', want)


@S.test('flag 1 Start Off: sent as off; triggered: on, sent to everybody; On while on sends nothing; again: off',
        players=1, covers=('point_camera:1', 'point_camera.targetname'))
def start_off(t):
    t.point('point_camera', targetname='cam', at=(50, -100, 128), spawnflags='1')
    t.point('vgui_screen', at=(0, 250, 64), angles='0 270 0', camera='cam')
    t.mark('fu')
    t.cmd('player1', 'fullupdate')
    t.wait(1.0)
    t.mark('on')
    t.fire('cam')
    t.wait(0.2)
    t.mark('on2')
    t.fire('cam', use='on')
    t.wait(0.2)
    t.mark('off')
    t.fire('cam')
    t.wait(0.2)
    here = list(t._abs((50, -100, 128)))
    t.expect.msg('WScreen', to='player1', count=1, after='fu', within=(0, 0.9), fields={'op': CAMERA, 'flags': 0, 'origin': here})
    t.expect.msg('WScreen', count=1, after='on', within=(0, 0.15), fields={'op': CAMERA, 'flags': ON, 'origin': here})
    t.expect.no_msg('WScreen', after='on2', within=(0, 0.15))
    t.expect.msg('WScreen', count=1, after='off', fields={'op': CAMERA, 'flags': 0, 'origin': here})


@S.test('Camera with a name that no point_camera has: a console line, the screen has no camera; trigger_changevalue gives '
        'it one: the camera is sent, then the screen\'s change; to a name that is none: no camera again', players=1,
        covers=('vgui_screen.camera',))
def change(t):
    t.point('info_target', targetname='notone', at=(-50, -100, 64))
    t.point('point_camera', targetname='cam', at=(50, -100, 128), FOV='60')
    t.point('vgui_screen', targetname='scr', at=(0, 250, 64), angles='0 270 0', camera='notone')
    t.point('trigger_changevalue', targetname='good', target='scr', m_iszValueName='camera', m_iszNewValue=t.name('cam'))
    t.point('trigger_changevalue', targetname='bad', target='scr', m_iszValueName='camera', m_iszNewValue='nobody')
    t.wait(0.2)
    t.mark('good')
    t.fire('good')
    t.wait(0.2)
    t.mark('bad')
    t.fire('bad')
    t.wait(0.2)
    for name in (t.name('notone'), 'nobody'):
        t.expect.console('vgui_screen "%s": no point_camera named "%s", so the screen stays black' % (t.name('scr'), name))
    t.expect.msg('WScreen', count=1, after='good', within=(0, 0.15),
                 fields={'op': CAMERA, 'fov': 60, 'origin': list(t._abs((50, -100, 128)))})
    t.expect.msg('WScreen', count=1, after='good', within=(0, 0.15), fields={'op': SHOW})
    t.expect.msg('WScreen', count=0, after='good', within=(0, 0.15), fields={'op': SHOW, 'camera': 0})
    t.expect.msg('WScreen', count=1, after='bad', fields={'op': SHOW, 'camera': 0})


@S.test('the camera removed (killtarget): it is sent as off, once; the screen removed: STATE inactive', players=1,
        covers=('point_camera', 'vgui_screen.camera'))
def removed(t):
    t.point('point_camera', targetname='cam', at=(50, -100, 128))
    t.point('vgui_screen', targetname='scr', at=(0, 250, 64), angles='0 270 0', camera='cam')
    t.point('trigger_relay', targetname='kill', killtarget='cam')
    t.point('trigger_relay', targetname='kill_scr', killtarget='scr')
    t.wait(0.5)
    t.mark('kill')
    t.fire('kill')
    t.wait(0.3)
    t.mark('kill_scr')
    t.fire('kill_scr')
    t.wait(0.3)
    t.expect.removed('cam')
    t.expect.msg('WScreen', count=1, after='kill', until='kill_scr', fields={'op': CAMERA, 'flags': 0})
    t.expect.msg('WScreen', count=1, after='kill_scr', fields={'op': STATE, 'flags': F_NOINPUT})


@S.test('Move with: the camera is sent with its parent and its place on it', players=1,
        covers=('point_camera.movewith', 'point_camera.parentflags'))
def parent(t):
    t.brush('func_door', size=(32, 32, 32), at=(-150, -200, 0), targetname='p', angles='0 90 0', speed='192',
            lip=str(32 - 128), wait='-1')
    t.point('point_camera', targetname='cam', at=(-150, -200, 60), angles='0 90 0', FOV='51', movewith='p')
    t.point('point_camera', targetname='kept', at=(-100, -200, 60), angles='0 90 0', movewith='p', parentflags='4')
    t.point('vgui_screen', at=(0, 250, 64), angles='0 270 0', camera='cam')
    t.wait(0.3)
    t.mark('fu')
    t.cmd('player1', 'fullupdate')
    t.wait(1.0)
    t.snap('a', 'cam', 'origin')
    t.snap('a', 'kept', 'origin')
    t.fire('p')
    t.wait(1.2)
    t.snap('b', 'cam', 'origin')
    t.snap('b', 'kept', 'origin')
    t.expect.msg('WScreen', to='player1', count=1, after='fu', fields={'op': CAMERA, 'fov': 51, 'flags': ON | PARENT})
    t.expect.moved('a', 'b', 'cam', (0, 128, 0), tol=3)
    t.expect.moved('a', 'b', 'kept', (0, 0, 0), tol=3)


@S.test('what the camera sees: an entity in a room the player can\'t see is in his update, marked as the camera\'s, and one '
        'behind the camera is not; neither is while the camera is off, the screen is off, the player is behind it or '
        'farther away than its Update distance; what he sees himself is never marked', players=1,
        covers=('point_camera.angles', 'vgui_screen.camera', 'vgui_screen.updatedist'))
def entities(t):
    t.point('point_camera', targetname='cam', at=far(t, (0, -200, 100)), angles='0 90 0', FOV='80')
    t.point('vgui_screen', targetname='scr', at=(32, 200, 40), angles='0 270 0', camera='cam', width='64', height='48',
            updatedist='300')
    t.point('env_model', targetname='seen', at=far(t, (0, 100, 0)), model='models/w_mini.mdl')
    t.point('env_model', targetname='behind', at=far(t, (0, -245, 60)), model='models/w_mini.mdl')
    t.point('env_model', targetname='own', at=(0, 100, 0), model='models/w_mini.mdl')
    t.fullpack('player1')

    def look(label, seen):
        t.wait(0.2)
        for name in ('seen', 'behind', 'own'):
            t.snap(label, name, 'fullpack:player1')
        t.expect.value(label, 'seen', 'fullpack:player1', CAMERA_BIT if seen else -1)
        t.expect.value(label, 'behind', 'fullpack:player1', -1)
        t.expect.value(label, 'own', 'fullpack:player1', 0)

    t.teleport('player1', (0, 0, 0), yaw=90)
    look('front', True)
    t.teleport('player1', (0, 240, 0), yaw=90)
    look('back', False)
    t.teleport('player1', (0, -200, 0), yaw=90)
    look('away', False)
    t.teleport('player1', (0, 0, 0), yaw=90)
    look('again', True)
    t.fire('cam')
    look('cam_off', False)
    t.fire('cam')
    look('cam_on', True)
    t.fire('scr')
    look('scr_off', False)


@S.test('a player in the camera\'s place is in the update as the camera\'s, and with him what is attached to him (a weapon or '
        'a hat that a plugin gives him); behind the camera neither is; what is attached to the watching player himself is in '
        'it too, not marked', players=2, covers=('point_camera.angles',))
def attached(t):
    t.point('point_camera', targetname='cam', at=far(t, (0, -100, 100)), angles='0 90 0', FOV='80')
    t.point('vgui_screen', at=(32, 200, 40), angles='0 270 0', camera='cam', width='64', height='48')
    t.point('env_model', targetname='gun', at=(100, 150, 0), model='models/w_mini.mdl')
    t.point('env_model', targetname='own', at=(-100, 150, 0), model='models/w_mini.mdl')
    t.fullpack('player1')
    t.attach('gun', 'player2')
    t.attach('own', 'player1')
    t.teleport('player1', (0, 0, 0), yaw=90)
    for label, y, want in (('seen', 100, CAMERA_BIT), ('behind', -200, -1), ('again', 100, CAMERA_BIT)):
        t.teleport('player2', far(t, (0, y, 0)), yaw=90)
        t.wait(0.4)
        for name in ('player2', 'gun', 'own'):
            t.snap(label, name, 'fullpack:player1')
        t.expect.value(label, 'player2', 'fullpack:player1', want)
        t.expect.value(label, 'gun', 'fullpack:player1', want)
        t.expect.value(label, 'own', 'fullpack:player1', 0)
