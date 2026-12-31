"""point_camera: a camera far from the map's middle, and one that is moved while a player watches it. The clients move one on a parent that they have; any other
movement is sent (WScreen CAMERA). Its own suite: a map's screens show at most 8 cameras, and suite cameras has 8.

How many messages: point_camera.cpp looks at the place every 0.08 s of the server's time (CAMERA_MOVE_TIME), so a second of
movement has 12 or 13 on a quiet machine. The tests run on a time scale and beside other work: then the server makes fewer
and longer frames, each check waits for the next one, and 7 have been seen in a good run. The upper limit, 15, is the
point: it is what the cameras may cost. The lower one, 6, only says that the movement is sent again and again and not
once at its end; where the camera stops is asked for by its place."""

from etest import Suite

SUITE = Suite('cameras_moved', 'point_camera: a camera that is moved is sent to the players', players=1)
S = SUITE
CAMERA = 6
ON, PARENT, FAR = 1, 2, 4


def watched(t):
    """player1 in front of a screen with the camera "cam", so that its movement is sent"""
    t.point('vgui_screen', targetname='scr', at=(32, 200, 40), angles='0 270 0', camera='cam', width='64', height='48')
    t.fullpack('player1')
    t.teleport('player1', (0, 0, 0), yaw=90)
    t.cmd('player1', 'fullupdate')
    t.wait(1.0)


@S.test('a place that a coord of a message can hold (-4096 to 4095.875) is sent as it always was; one beyond that, on any '
        'axis, also as floats; so is one on a parent, with its place on it, and one that is moved out of the range; back in '
        'it: without', players=1, covers=('point_camera', 'point_camera.movewith'))
def far_place(t):
    # the compiler lets nothing be outside of the map: they are moved there
    t.brush('func_wall_toggle', size=(32, 32, 32), at=(-150, -200, 0), targetname='p')
    cases = (('near', '4095.5 -4096 100', '61', {'framerate': '30'}), ('out', '4096 5000.25 -4096.5', '62', {}),
             ('child', '200 -6000 100', '63', {'movewith': 'p'}))
    for i, (name, place, fov, keys) in enumerate(cases):
        t.point('point_camera', targetname=name, at=(50 * i, -100, 100), FOV=fov, **keys)
        t.point('vgui_screen', at=(0, 250, 64), angles='0 270 0', camera=name)
        t.point('trigger_changevalue', targetname='place', target=name, m_iszValueName='origin', m_iszNewValue=place)
    t.point('trigger_changevalue', targetname='go', target='near', m_iszValueName='origin', m_iszNewValue='100 -4097 100')
    t.point('trigger_changevalue', targetname='back', target='near', m_iszValueName='origin', m_iszNewValue='100 -4096 100')
    t.wait(0.3)
    t.fire('place')
    t.wait(0.3)
    t.mark('fu')
    t.cmd('player1', 'fullupdate')
    t.wait(1.0)
    t.mark('go')
    t.fire('go')
    t.wait(0.2)
    t.mark('back')
    t.fire('back')
    t.wait(0.2)
    t.expect.msg('WScreen', to='player1', count=1, after='fu', until='go',
                 fields={'op': CAMERA, 'flags': ON, 'fov': 61, 'framerate': 30, 'origin': [4095.5, -4096, 100], 'exact': None})
    t.expect.msg('WScreen', to='player1', count=1, after='fu', until='go',
                 fields={'op': CAMERA, 'flags': ON | FAR, 'fov': 62, 'framerate': 15, 'exact': [4096, 5000.25, -4096.5]})
    t.expect.msg('WScreen', to='player1', count=1, after='fu', until='go',
                 fields={'op': CAMERA, 'flags': ON | PARENT | FAR, 'fov': 63, 'exact': [200, -6000, 100]})
    t.expect.msg('WScreen', count=1, after='go', until='back', fields={'op': CAMERA, 'flags': ON | FAR, 'exact': [100, -4097, 100]})
    t.expect.msg('WScreen', count=1, after='back', fields={'op': CAMERA, 'flags': ON, 'origin': [100, -4096, 100], 'exact': None})


@S.test('trigger_changeparent on a watched camera: it is sent with its new parent; the parent hidden: sent again without one; '
        'shown: with it; removed: without it; a camera that stands still is not sent again', players=1,
        covers=('point_camera.movewith', 'trigger_changeparent'))
def new_parent(t):
    t.brush('func_wall_toggle', size=(32, 32, 32), at=(-150, -200, 0), targetname='p')
    t.point('point_camera', targetname='cam', at=(-150, -200, 60), angles='0 90 0')
    t.point('trigger_changeparent', targetname='link', target='cam', m_iszNewParent='p')
    t.point('trigger_relay', targetname='gone', killtarget='p')
    watched(t)
    alone, linked = {'op': CAMERA, 'flags': ON}, {'op': CAMERA, 'flags': ON | PARENT}
    t.mark('still')
    t.wait(0.5)
    for mark, fire, want, other in (('link', 'link', linked, alone), ('hide', 'p', alone, linked),
                                    ('show', 'p', linked, alone), ('gone', 'gone', alone, linked)):
        t.mark(mark)
        t.fire(fire)
        t.wait(0.5)
        t.expect.msg('WScreen', count=1, after=mark, within=(0, 0.4), fields=want)
        t.expect.msg('WScreen', count=0, after=mark, within=(0, 0.4), fields=other)
    t.expect.no_msg('WScreen', after='still', within=(0, 0.4))


@S.test('a watched camera whose parentflags keep its angles, on a moving door: sent without a parent, again and again while it '
        'moves, at most 13 times a second, the last time where it stops; nobody watches: not sent', players=1,
        covers=('point_camera.parentflags',))
def locked(t):
    t.brush('func_door', size=(32, 32, 32), at=(-150, -200, 0), targetname='p', angles='0 90 0', speed='128',
            lip=str(32 - 128), wait='-1')
    t.point('point_camera', targetname='cam', at=(-150, -200, 60), angles='0 90 0', movewith='p', parentflags='112')
    watched(t)
    t.mark('go')
    t.fire('p')
    t.wait(1.5)
    t.mark('stop')
    t.wait(0.4)
    t.teleport('player1', (0, 240, 0), yaw=90)      # behind the screen
    t.wait(0.7)
    t.mark('alone')
    t.fire('p')
    t.wait(1.5)
    t.expect.msg('WScreen', count=0, after='go', fields={'op': CAMERA, 'flags': ON | PARENT})
    t.expect.msg('WScreen', min=6, max=15, after='go', until='stop', fields={'op': CAMERA, 'flags': ON, 'angles': [0, 16384, 0]})
    t.expect.msg('WScreen', count=1, after='go', until='stop',
                 fields={'op': CAMERA, 'origin': list(t._abs((-150, -72, 60)))})
    t.expect.no_msg('WScreen', after='stop')


@S.test('a watched camera that a motion_manager keeps on a moving train is sent while it moves', players=1,
        covers=('point_camera', 'motion_manager'))
def motion(t):
    t.point('path_corner', targetname='c1', at=(-200, -200, 100), target='c2')
    t.point('path_corner', targetname='c2', at=(200, -200, 100), target='c1')
    t.brush('func_train', size=(32, 32, 32), at=(-200, -200, 100), origin=True, targetname='tr', target='c1', speed='200')
    t.point('point_camera', targetname='cam', at=(0, -150, 100), angles='0 90 0')
    t.point('motion_manager', targetname='mm', target='cam', m_iszPosition='tr', m_iPosMode='0', names=('m_iszPosition',))
    watched(t)
    t.mark('go')
    t.fire('mm', use='on')
    t.fire('tr', use='on')
    t.wait(1.0)
    t.mark('end')
    t.expect.msg('WScreen', min=6, max=15, after='go', until='end', fields={'op': CAMERA, 'flags': ON})
