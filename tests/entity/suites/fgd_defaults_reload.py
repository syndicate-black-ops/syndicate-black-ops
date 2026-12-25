"""The FGD defaults of SBO 2.x classes whose code reads a left-out key as something else (cbase.cpp, s_FgdDefaults) on
every load of a map, not only on the server's first one. The same entities, with those keys left out, are read on the
suite's first load, then after "changelevel" to the same map, "restart", and after another map in between. A key the
map gives keeps its value, and a key set after the spawn brings no defaults with it, on a later load too. ("map" typed
on a running HLDS ends the server while it starts Steam again, with plain Half-Life too: not tested here.)

The engine starts a new map's entities with the serial numbers the last map's had, so a mark "this entity has its
defaults" must not outlive the map. The test changes the map; nothing else is in this suite."""

from etest import Suite

SUITE = Suite('fgd_defaults_reload', 'FGD defaults of left-out keys on every load of a map (changelevel, restart)')
S = SUITE
MAP = SUITE.map_prefix + 'et_' + SUITE.name
OTHER_MAP = 'co_carnage'        # a stock map

# what the FGD says for the keys the entities leave out
MARKER = [255, 200, 40]         # info_waypoint rendercolor
WAVE = [188, 220, 255]          # env_shockwave rendercolor


def rejoin(t):
    """After a map load: the test player is dropped (fake clients are) and added again."""
    t.wait_frames(20)
    t.console('test_player add et1')
    t.wait_frames(2)
    t.console('test_join player1')
    t.wait(0.5)
    t.console('test_round start')
    t.console('wait_for alive player1 20')
    t.wait(0.5)


def check(t, load):
    """The values on this load; the marker is sent to a client whose HUD starts."""
    t.snap(load, 'wp', 'rendercolor')
    t.snap(load, 'wave', 'rendercolor')
    t.snap(load, 'glass', 'rendermode', 'renderamt')
    t.snap(load, 'sensor', 'save')
    t.snap(load, 'wp_own', 'rendercolor')
    t.kv('wave_own', 'renderamt', '77')         # after its spawn: the key alone, no defaults
    t.snap(load, 'wave_own', 'rendercolor', 'renderamt')
    t.mark(load + '_hud')
    t.cmd('player1', 'fullupdate')
    t.wait(1.0)

    t.expect.value(load, 'wp', 'rendercolor', MARKER)
    t.expect.value(load, 'wave', 'rendercolor', WAVE)
    t.expect.value(load, 'glass', 'rendermode', 2)
    t.expect.value(load, 'glass', 'renderamt', 100)
    t.expect.value(load, 'sensor', 'save.m_radius', 192)
    t.expect.value(load, 'wp_own', 'rendercolor', [10, 20, 30])
    t.expect.value(load, 'wave_own', 'rendercolor', [1, 2, 3])
    t.expect.value(load, 'wave_own', 'renderamt', 77)


@S.test('keys left out have their FGD defaults on the first load and after changelevel, restart and another map '
        'in between; the map\'s own keys stay; a key set after the spawn brings no defaults', players=1,
        doc='INFO_WAYPOINT.md#keys',
        covers=('info_waypoint.rendercolor', 'env_shockwave.rendercolor', 'env_mirror.rendermode',
                'env_mirror.renderamt', 'trigger_sensor.radius'))
def every_load(t):
    t.point('info_waypoint', at=(-100, 50, 64), targetname='wp', message='LEFT OUT', spawnflags='2')
    t.point('info_waypoint', at=(100, 50, 64), targetname='wp_own', message='OWN', spawnflags='2',
            rendercolor='10 20 30')
    t.point('env_shockwave', at=(-100, 100, 16), targetname='wave')
    t.point('env_shockwave', at=(100, 100, 16), targetname='wave_own', rendercolor='1 2 3')
    t.brush('env_mirror', targetname='glass', size=(8, 64, 64), at=(200, 0, 32))
    t.point('trigger_sensor', at=(0, 200, 40), targetname='sensor')

    t.wait(0.5)
    check(t, 'first')
    for load, commands in (('changelevel', ('changelevel ' + MAP,)), ('restart', ('restart',)),
                           ('back', ('changelevel ' + OTHER_MAP, 'changelevel ' + MAP))):
        for command in commands:
            t.console(command)
            rejoin(t)
        check(t, load)

    # what the clients got: never black, and on the last load once in its color (a window in seconds can't tell the
    # earlier loads apart: each map's clock starts again)
    marker = {'on': 1, 'label': 'LEFT OUT'}
    t.expect.msg('Waypoint', count=0, fields=dict(marker, color=[0, 0, 0]))
    t.expect.msg('Waypoint', to='player1', count=1, after='back_hud', within=(0, 0.9),
                 fields=dict(marker, color=MARKER))
