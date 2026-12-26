"""A trigger_camera that a map turns on at the mission end ("Ignore Hold Time", docs/SPECTATOR.md "A camera at the end
of the map"), stock end (mp_missionendtime 5): the camera keeps the living players' view through the intermission and
goes on moving; nothing on the server gives the view back. The client then draws it behind the scoreboard
(V_CalcIntermissionRefdef). Its own suite: a mission ends once per map. The held end and a vote plugin's end: suites
camera_end_held and camera_end_plugin."""

from etest import Suite

SUITE = Suite('camera_end_stock', 'trigger_camera at the mission end, then the intermission')
S = SUITE
DOC = 'SPECTATOR.md#a-camera-at-the-end-of-the-map'
ALL_PLAYERS, IGNORE_HOLD_TIME, NO_SLOW_DOWN = 8, 512, 8192


@S.test('the living player keeps the camera\'s view through the intermission, and the camera goes on along its path; a '
        'dead player and a spectator never get it; the camera removed then: the player\'s own view', players=3, doc=DOC,
        covers=('trigger_camera', 'trigger_camera:512', 'trigger_camera:8', 'game_end'))
def stock_end(t):
    t.point('info_target', targetname='look', at=(200, 0, 40))
    t.point('path_corner', targetname='p1', at=(-150, -200, 100), target='p2', speed='10')
    t.point('path_corner', targetname='p2', at=(-150, 200, 100), speed='10')
    t.point('trigger_camera', targetname='=game_mission_success', at=(-150, -200, 100),
            target='look', moveto='p1', speed='10', wait='1',
            spawnflags=str(ALL_PLAYERS | IGNORE_HOLD_TIME | NO_SLOW_DOWN))
    t.point('game_end', targetname='outcome')
    t.point('trigger_relay', targetname='rm', killtarget='=game_mission_success')
    t.console('mp_missionendtime 5')
    t.console('mp_chattime 120')
    t.wait(2.5)                         # past the 2 s spawn protection
    t.cmd('player3', 'spectate')
    t.damage('player2', 5000)
    t.wait(8.0)                         # the death animation, then the observer
    t.mark('result')
    t.fire('outcome', activator='player1')
    t.wait_for_round(5, 3)
    t.wait(4.0)
    t.mark('before')
    t.wait(3.0)
    t.snap('c1', '=game_mission_success', 'origin')
    t.wait(3.0)
    t.snap('c2', '=game_mission_success', 'origin')
    t.mark('removed')
    t.fire('rm')
    t.wait(0.5)
    t.expect.msg('svc:30', count=1, after='before')     # SVC_INTERMISSION
    t.expect.setview('player1', '=game_mission_success', count=1, after='result')
    t.expect.setview('player1', 'player1', count=1, after='result')            # the one after "removed"
    t.expect.setview('player1', 'player1', count=1, after='removed')
    for p in ('player2', 'player3'):
        t.expect.setview(p, '=game_mission_success', count=0)
    t.expect.moved('c1', 'c2', '=game_mission_success', min_dist=15)
