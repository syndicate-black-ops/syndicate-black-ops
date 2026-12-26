"""A trigger_camera that a map turns on at the mission end, and a mission end held longer than 5 s (mp_missionendtime, a
map vote): after 5 s the game makes the living observers, and the camera lets go of them for good, although it runs on
("Ignore Hold Time"). Its own suite: a mission ends once per map."""

from etest import Suite

SUITE = Suite('camera_end_held', 'trigger_camera at a held mission end')
S = SUITE
DOC = 'SPECTATOR.md#a-camera-at-the-end-of-the-map'
FREEZE, ALL_PLAYERS, IGNORE_HOLD_TIME = 4, 8, 512
OBS_ROAMING, FL_FROZEN = 3, 4096


@S.test('after 5 s the player has their own view and flies as fast as an observer who never had the camera; the camera '
        'still runs, and never takes the view again, also when it is turned off and on', players=2, doc=DOC,
        covers=('trigger_camera', 'trigger_camera:512', 'trigger_camera:8', 'trigger_camera:4', 'game_end'))
def held_end(t):
    t.point('info_target', targetname='look', at=(200, 0, 40))
    t.point('trigger_camera', targetname='=game_mission_success', at=(-150, -200, 100), target='look', wait='1',
            spawnflags=str(FREEZE | ALL_PLAYERS | IGNORE_HOLD_TIME))
    t.point('game_end', targetname='outcome')
    t.console('mp_missionendtime 60')
    t.wait(2.5)                         # past the 2 s spawn protection
    t.damage('player2', 5000)           # an observer without a camera, to compare the speed
    t.wait(8.0)
    t.mark('result')
    t.fire('outcome', activator='player1')
    t.wait_for_round(5, 3)
    t.wait(1.0)
    t.snap('camera', 'player1', 'flags', 'iuser1')
    t.wait(5.0)
    t.mark('observers')
    for p in ('player1', 'player2'):
        t.cmd(p, 'specmode', str(OBS_ROAMING))
        t.teleport(p, (-200, 0, 150), yaw=0)
        t.wait(0.3)
        t.snap('a', p, 'origin', 'flags', 'iuser1')
        t.walk(p, 200, 0, 1.0)
        t.snap('b', p, 'origin')
    t.fire('=game_mission_success', use='off')
    t.wait(0.5)
    t.fire('=game_mission_success', use='on')
    t.wait(1.0)
    t.expect.setview('player1', '=game_mission_success', count=1, after='result', within=(0, 1))
    t.expect.value('camera', 'player1', 'flags', FL_FROZEN, op='&')
    t.expect.setview('player1', 'player1', count=1, after='result', within=(4.5, 6))
    t.expect.setview('player1', '=game_mission_success', count=0, after='observers')
    t.expect.setview('player2', '=game_mission_success', count=0)
    t.expect.value('a', 'player1', 'flags', FL_FROZEN, op='!&')
    t.expect.value('a', 'player1', 'iuser1', OBS_ROAMING)
    for p in ('player1', 'player2'):
        t.expect.moved('a', 'b', p, min_dist=100)
