"""env_sky flag 2 "Activator only" (docs/ENV_SKY.md "Each player's own sky"), and env_sky entities that are removed while
others are in use. player1 always sees the map's sky, player2 is the one who triggers skies of his own. One suite: the
sky is map-wide state; map_sky of the first test is the map's sky until the last test."""

from etest import Suite

SUITE = Suite('sky_own', 'env_sky: a player\'s own sky; removed skies', players=2, requires=('EnvSky_UpdateView',))
S = SUITE
DOC = 'ENV_SKY.md'
SKY_BIT = 128       # fullpack:playerN: the entity's renderfx in the player's next update, -1 not sent; 128: in the 3D sky


@S.test('"Activator only" without Start off, first in the map: never the sky of the whole map; the ordinary env_sky after '
        'it is', players=2, doc=DOC, covers=('env_sky:2',))
def never_map_sky(t):
    t.point('env_sky', targetname='own', at=(0, 0, 200), spawnflags='2')
    t.point('env_sky', targetname='=map_sky', at=(100, 0, 200))
    t.mark('fu')
    t.cmd('player1', 'fullupdate')
    t.wait(0.5)
    t.expect.msg('SetSky', to='player1', count=1, after='fu',
                 fields={'mode': 1, 'origin': list(t._abs((100, 0, 200)))})
    t.expect.msg('SetSky', to='player1', count=1, after='fu')


@S.test('triggered by a player it is his sky, and nobody else\'s; again: nothing; a fullupdate sends it again; Off: the 2D '
        'sky (mode 0) for him only, kept too; without a player as activator: nothing', players=2, doc=DOC,
        covers=('env_sky:2', 'env_sky.targetname'))
def activator_only(t):
    t.point('env_sky', targetname='own', at=(0, 0, 200), spawnflags='3', frags='16')
    t.mark('on')
    t.fire('own', activator='player2', use='on')
    t.wait(0.3)
    t.mark('again')
    t.fire('own', activator='player2')
    t.fire('own')
    t.wait(0.3)
    t.mark('again_end')
    t.wait(0.1)
    t.mark('fu')
    t.cmd('player2', 'fullupdate')
    t.wait(0.5)
    t.mark('off')
    t.fire('own', activator='player2', use='off')
    t.wait(0.3)
    t.mark('fu2')
    t.cmd('player2', 'fullupdate')
    t.wait(0.5)
    own = {'mode': 1, 'origin': list(t._abs((0, 0, 200))), 'scale': 16}
    t.expect.msg('SetSky', to='player2', count=1, after='on', within=(0, 0.2), fields=own)
    t.expect.no_msg('SetSky', after='again', until='again_end')
    t.expect.msg('SetSky', to='player2', count=1, after='fu', within=(0, 0.4), fields=own)
    t.expect.msg('SetSky', to='player2', count=1, after='off', within=(0, 0.2), fields={'mode': 0})
    t.expect.msg('SetSky', to='player2', count=1, after='fu2', fields={'mode': 0})
    t.expect.no_msg('SetSky', to='player1', after='on')


@S.test('a player with a sky of his own respawns: the map\'s sky again, for him only; the env_sky can be triggered again; the '
        '2D sky (Off) ends with the life too', players=2, doc=DOC, covers=('env_sky:2',))
def respawn(t):
    t.point('env_sky', targetname='own', at=(0, 0, 200), spawnflags='3')
    own = {'mode': 1, 'origin': list(t._abs((0, 0, 200)))}
    for i, use in enumerate(('on', 'off')):
        t.fire('own', activator='player2', use=use)
        t.wait(0.3)
        t.mark('spawn%d' % i)
        t.console('test_spawn player2')
        t.wait(0.5)
        t.mark('end%d' % i)
        t.wait(0.1)
        t.expect.msg('SetSky', to='player2', count=1, after='spawn%d' % i, until='end%d' % i)
        t.expect.msg('SetSky', to='player2', count=1, after='spawn%d' % i, until='end%d' % i, fields={'mode': 1})
        t.expect.msg('SetSky', to='player2', min=0, count=0, after='spawn%d' % i, until='end%d' % i, fields=own)
    t.mark('again')
    t.fire('own', activator='player2', use='on')
    t.wait(0.3)
    t.expect.msg('SetSky', to='player2', count=1, after='again', fields=own)
    t.expect.no_msg('SetSky', to='player1', after='spawn0')


@S.test('triggered inside the zones of an env_sky with zones: he keeps seeing the zone\'s sky, also when a key of his own '
        'one changes, and gets his own when he leaves the zone', players=2, doc=DOC,
        covers=('env_sky:2', 'env_sky.zones'))
def inside_a_zone(t):
    t.point('env_sky', targetname='zsky', at=(150, 150, 200), zones=t.name('zone_e'))
    t.point('env_sky', targetname='own', at=(0, -150, 200), spawnflags='3')
    t.point('trigger_changevalue', targetname='cv', target='own', m_iszValueName='frags', m_iszNewValue='7')
    t.brush('func_prop_zone', size=(200, 400, 250), at=(150, 0, 0), targetname='zone_e')
    t.brush('func_prop_zone', size=(200, 400, 250), at=(-150, 0, 0), targetname='zone_w')
    t.fullpack('player2')       # SetupVisibility runs for this test player every frame
    t.teleport('player2', (150, 0, 0))
    t.wait(0.5)
    t.mark('own')
    t.fire('own', activator='player2', use='on')
    t.wait(0.3)
    t.fire('cv')
    t.wait(0.3)
    t.mark('leave')
    t.teleport('player2', (-150, 0, 0))
    t.wait(0.5)
    own = {'mode': 1, 'origin': list(t._abs((0, -150, 200))), 'scale': 7}
    # exactly one from the trigger to the end of the test
    t.expect.msg('SetSky', to='player2', count=1, after='own')
    t.expect.msg('SetSky', to='player2', count=1, after='leave', within=(0, 0.4), fields=own)


@S.test('an env_sky that is off is removed (killtarget): the sky that is on stays, nobody is told anything', players=2,
        doc=DOC, covers=('env_sky',))
def remove_one_that_is_off(t):
    t.point('env_sky', targetname='spare', at=(100, 0, 200), spawnflags='1')
    t.point('trigger_relay', targetname='kill', killtarget='spare')
    t.mark('kill')
    t.fire('kill')
    t.wait(0.5)
    t.expect.removed('spare', after='kill')
    t.expect.no_msg('SetSky', after='kill')


@S.test('a player\'s own sky is removed: the 2D sky for him, nothing for the player on the map\'s sky', players=2, doc=DOC,
        covers=('env_sky:2',))
def remove_own(t):
    t.point('env_sky', targetname='own', at=(0, 0, 200), spawnflags='3')
    t.point('trigger_relay', targetname='kill', killtarget='own')
    t.fire('own', activator='player2', use='on')
    t.wait(0.3)
    t.mark('kill')
    t.fire('kill')
    t.wait(0.5)
    t.expect.msg('SetSky', to='player2', count=1, after='kill', fields={'mode': 0})
    t.expect.no_msg('SetSky', to='player1', after='kill')


# Three sealed sky rooms, each its own test room, for the last tests
@S.test('sky room A (an env_sky that is never on)', players=2, doc=DOC)
def room_a(t):
    t.point('env_sky', targetname='=sky_a', at=(0, 0, 100), spawnflags='1')
    t.point('trigger_relay', targetname='=kill_a', killtarget='=sky_a')
    t.expect.present('=sky_a')


@S.test('sky room B (the map\'s sky from here on) with a sprite', players=2, doc=DOC)
def room_b(t):
    t.point('env_sky', targetname='=sky_b', at=(0, 0, 100), spawnflags='1')
    t.point('env_sprite', targetname='=sun_b', at=(120, 120, 120), model='sprites/glow01.spr', rendermode='5',
            renderamt='255', spawnflags='1')
    t.expect.present('=sky_b')


@S.test('sky room C ("Activator only") with a sprite', players=2, doc=DOC)
def room_c(t):
    t.point('env_sky', targetname='=sky_c', at=(0, 0, 100), spawnflags='3')
    t.point('env_sprite', targetname='=sun_c', at=(120, 120, 120), model='sprites/glow01.spr', rendermode='5',
            renderamt='255', spawnflags='1')
    t.expect.present('=sky_c')


@S.test('the map\'s sky B and the own sky C of player2: each player gets the entities of the sky room he sees, and no '
        'others; an env_sky that comes before them in the map is removed: the same', players=2, doc=DOC,
        covers=('env_sky', 'env_sky:2'))
def rooms_after_a_removal(t):
    t.teleport('player1', (-60, 0, 0))
    t.teleport('player2', (60, 0, 0))
    t.fire('=sky_b')
    t.fire('=sky_c', activator='player2', use='on')
    t.wait(1.3)
    for w in ('before', 'after'):
        if w == 'after':
            t.fire('=kill_a')
            t.wait(2.3)     # the sky rooms are listed again every second
        for room, one, two in (('b', SKY_BIT, -1), ('c', -1, SKY_BIT)):
            t.snap(w + '_' + room, '=sun_' + room, 'fullpack:player1', 'fullpack:player2')
            t.expect.value(w + '_' + room, '=sun_' + room, 'fullpack:player1', one)
            t.expect.value(w + '_' + room, '=sun_' + room, 'fullpack:player2', two)


@S.test('the HLTV proxy (FL_PROXY), which gets every entity, gets those of every sky room marked for the 3D sky, not only '
        'those of the map\'s sky', players=2, doc=DOC, covers=('env_sky', 'env_sky:2'))
def proxy(t):
    t.wait(0.2)
    t.flags('player1', '+1048576')
    for room in ('b', 'c'):
        t.snap(room, '=sun_' + room, 'fullpack:player1')
        t.expect.value(room, '=sun_' + room, 'fullpack:player1', SKY_BIT)
    t.flags('player1', '-1048576')


@S.test('a spectator who watches a player sees that player\'s own sky: when the player triggers it, when he starts to '
        'watch him, and the map\'s sky again when he roams and when the player respawns', players=2, doc=DOC,
        covers=('env_sky:2',))
def spectator(t):
    t.point('env_sky', targetname='own', at=(0, 0, 200), spawnflags='3')
    t.console('test_spawn player2')     # no sky of his own from the tests before
    t.fullpack('player1', 'player2')
    t.cmd('player2', 'spectate')
    t.wait(0.5)
    t.cmd('player2', 'specmode', '4')

    def step(name):     # a window ends a moment before the next one: what a step sends goes out in the mark's own frame
        t.wait(0.5)
        t.mark('to_' + name)
        t.wait(0.1)
        t.mark(name)

    step('own')
    t.fire('own', activator='player1', use='on')
    step('roam')
    t.cmd('player2', 'specmode', '3')
    step('watch')
    t.cmd('player2', 'specmode', '4')
    step('spawn')
    t.console('test_spawn player1')
    t.wait(0.5)
    own = {'mode': 1, 'origin': list(t._abs((0, 0, 200)))}
    t.expect.msg('SetSky', to='player1', count=1, after='own', until='to_spawn', fields=own)
    t.expect.msg('SetSky', to='player1', count=1, after='own', until='to_spawn')
    t.expect.msg('SetSky', to='player1', count=1, after='spawn')
    for a, b, n in (('own', 'to_roam', 1), ('roam', 'to_watch', 0), ('watch', 'to_spawn', 1), ('spawn', None, 0)):
        t.expect.msg('SetSky', to='player2', count=1, after=a, until=b, fields={'mode': 1})
        t.expect.msg('SetSky', to='player2', min=n, count=n, after=a, until=b, fields=own)
