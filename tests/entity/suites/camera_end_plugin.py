"""A trigger_camera that a map turns on at the mission end ("Ignore Hold Time"), on a server whose vote plugin calls
StartObserver for every living player 4.5 s after the result and holds the map end: the camera lets go of them and
never takes the view again. Its own suite: a mission ends once per map."""

from etest import Suite

SUITE = Suite('camera_end_plugin', 'trigger_camera at the mission end, players moved by a plugin')
S = SUITE
DOC = 'SPECTATOR.md#a-camera-at-the-end-of-the-map'
FREEZE, ALL_PLAYERS, IGNORE_HOLD_TIME = 4, 8, 512
OBS_ROAMING, FL_FROZEN = 3, 4096


@S.test('StartObserver for the living at 4.5 s: their own view and free flight; the running camera, its end and a new '
        'start never take the view again', players=2, doc=DOC,
        covers=('trigger_camera', 'trigger_camera:512', 'trigger_camera:8', 'trigger_camera:4', 'game_end'))
def plugin_end(t):
    t.point('info_target', targetname='look', at=(200, 0, 40))
    t.point('trigger_camera', targetname='=game_mission_success', at=(-150, -200, 100), target='look', wait='1',
            spawnflags=str(FREEZE | ALL_PLAYERS | IGNORE_HOLD_TIME))
    t.point('game_end', targetname='outcome')
    t.console('mp_missionendtime 60')   # the plugin blocks the intermission
    t.wait(0.3)
    t.mark('result')
    t.fire('outcome', activator='player1')
    t.wait_for_round(5, 3)
    t.wait(4.2)
    t.mark('moved')
    for p in ('player1', 'player2'):
        t.console('test_observe %s' % p)
        t.cmd(p, 'specmode', str(OBS_ROAMING))
    t.wait(8.0)
    for p in ('player1', 'player2'):
        t.teleport(p, (-200, 0, 150), yaw=0)
        t.wait(0.3)
        t.snap('a', p, 'origin', 'flags', 'iuser1')
        t.walk(p, 200, 0, 1.0)
        t.snap('b', p, 'origin')
    t.mark('off')
    t.fire('=game_mission_success', use='off')
    t.wait(0.5)
    t.fire('=game_mission_success', use='on')
    t.wait(1.0)
    for p in ('player1', 'player2'):
        t.expect.setview(p, '=game_mission_success', count=1, after='result', within=(0, 1))
        t.expect.setview(p, p, count=1, after='moved', within=(0, 0.3))
        t.expect.setview(p, '=game_mission_success', count=0, after='moved')
        t.expect.value('a', p, 'flags', FL_FROZEN, op='!&')
        t.expect.value('a', p, 'iuser1', OBS_ROAMING)
        t.expect.moved('a', 'b', p, min_dist=100)
