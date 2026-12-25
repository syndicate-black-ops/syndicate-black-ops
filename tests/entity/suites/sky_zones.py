"""env_sky "zones" (docs/ENV_SKY.md "Each player's sky by area"): a player whose view point is inside one of the
named func_prop_zone boxes gets that sky; in another zone, the map's sky again; in no zone at all he keeps the one he
has. Checked on the server every frame (SetupVisibility), so a teleport needs no trigger. Off: the zone sky is not
shown, On again: it is. Own suite: the sky is map-wide state (the map's sky is the first test's map_sky)."""

from etest import Suite

SUITE = Suite('sky_zones', 'env_sky: each player\'s sky by area (zones)', players=2,
              requires=('EnvSky_UpdateView',))
S = SUITE
DOC = 'ENV_SKY.md'


@S.test('a player walks into the zones of a zoned env_sky: its SetSky; into another zone: the map\'s sky; triggered Off '
        'while he is inside: the map\'s sky, On again: the zone sky', players=1, doc=DOC,
        covers=('env_sky', 'env_sky.zones', 'func_prop_zone'))
def enter_leave(t):
    t.point('env_sky', targetname='=map_sky', at=(-150, 150, 200))
    t.point('env_sky', targetname='zsky', at=(150, 150, 200), zones=t.name('zone_e'))
    t.brush('func_prop_zone', size=(200, 400, 250), at=(150, 0, 0), targetname='zone_e')
    t.brush('func_prop_zone', size=(200, 400, 250), at=(-150, 0, 0), targetname='zone_w')
    t.fullpack('player1')       # SetupVisibility runs for this test player every frame
    t.teleport('player1', (-150, 0, 0))
    t.wait(0.5)
    t.mark('in')
    t.teleport('player1', (150, 0, 0))
    t.wait(0.5)
    t.mark('out')
    t.teleport('player1', (-150, 0, 0))
    t.wait(0.5)
    t.teleport('player1', (150, 0, 0))
    t.wait(0.5)
    t.mark('off')
    t.fire('zsky', use='off')
    t.wait(0.5)
    t.mark('on')
    t.fire('zsky', use='on')
    t.wait(0.5)
    zorg = list(t._abs((150, 150, 200)))
    morg = list(t._abs((-150, 150, 200)))
    t.expect.msg('SetSky', to='player1', min=1, after='in', within=(0, 0.4), fields={'mode': 1, 'origin': zorg})
    t.expect.msg('SetSky', to='player1', min=1, after='out', within=(0, 0.4), fields={'mode': 1, 'origin': morg})
    t.expect.msg('SetSky', to='player1', min=1, after='off', within=(0, 0.4), fields={'mode': 1, 'origin': morg})
    t.expect.msg('SetSky', to='player1', min=1, after='on', within=(0, 0.4), fields={'mode': 1, 'origin': zorg})


@S.test('out of the top of the zone and back (a jump), and in a gap between two zones: the sky stays; in a zone that no '
        'env_sky lists: the map\'s sky, and that stays in the gap too; triggered Off in the gap: the map\'s sky',
        players=1, doc=DOC, covers=('env_sky.zones', 'func_prop_zone'))
def gaps(t):
    t.point('env_sky', targetname='zsky', at=(150, 150, 200), zones=t.name('zone_e'))
    t.brush('func_prop_zone', size=(200, 400, 100), at=(150, 0, 0), targetname='zone_e')
    t.brush('func_prop_zone', size=(200, 400, 100), at=(-150, 0, 0), targetname='zone_w')
    t.fullpack('player1')
    t.teleport('player1', (150, 0, 0))
    t.wait(0.5)
    t.mark('jump')
    t.teleport('player1', (150, 0, 60))
    t.wait(0.1)
    t.teleport('player1', (150, 0, 0))
    t.wait(0.3)
    t.teleport('player1', (0, 0, 0))
    t.wait(0.3)
    t.mark('jump_end')
    t.wait(0.1)
    t.mark('west')
    t.teleport('player1', (-150, 0, 0))
    t.wait(0.3)
    t.teleport('player1', (0, 0, 0))
    t.wait(0.3)
    t.mark('west_end')
    t.wait(0.1)
    t.teleport('player1', (150, 0, 0))
    t.wait(0.3)
    t.teleport('player1', (0, 0, 0))
    t.wait(0.3)
    t.mark('off')
    t.fire('zsky', use='off')
    t.wait(0.5)
    zorg = list(t._abs((150, 150, 200)))
    t.expect.no_msg('SetSky', to='player1', after='jump', until='jump_end')
    for a, b in (('west', 'west_end'), ('off', None)):
        t.expect.msg('SetSky', to='player1', count=1, after=a, until=b)
        t.expect.msg('SetSky', to='player1', min=0, count=0, after=a, until=b, fields={'origin': zorg})
        t.expect.msg('SetSky', to='player1', count=1, after=a, until=b, fields={'mode': 1})


@S.test('two players in the areas of two env_sky with zones: each gets his area\'s sky; when one goes to the other\'s area, '
        'only he gets a new one', players=2, doc=DOC, covers=('env_sky.zones',))
def two_players(t):
    t.point('env_sky', targetname='za', at=(150, 150, 200), zones=t.name('zone_e'))
    t.point('env_sky', targetname='zb', at=(-150, 150, 200), zones=t.name('zone_w'))
    t.brush('func_prop_zone', size=(200, 400, 250), at=(150, 0, 0), targetname='zone_e')
    t.brush('func_prop_zone', size=(200, 400, 250), at=(-150, 0, 0), targetname='zone_w')
    t.fullpack('player1', 'player2')
    t.mark('in')
    t.teleport('player1', (150, 0, 0))
    t.teleport('player2', (-150, 0, 0))
    t.wait(0.5)
    t.mark('go')
    t.teleport('player2', (150, 60, 0))
    t.wait(0.5)
    a, b = list(t._abs((150, 150, 200))), list(t._abs((-150, 150, 200)))
    t.expect.msg('SetSky', to='player1', count=1, after='in', fields={'mode': 1, 'origin': a})
    t.expect.msg('SetSky', to='player2', min=1, after='in', until='go', fields={'mode': 1, 'origin': b})
    t.expect.msg('SetSky', to='player2', count=1, after='go', fields={'mode': 1, 'origin': a})
    t.expect.no_msg('SetSky', to='player1', after='go')


@S.test('"zones" written at run time (trigger_changevalue) on the env_sky that is the map\'s sky: nothing changes, it stays '
        'the sky of the map', players=2, doc=DOC, covers=('env_sky.zones',))
def zones_at_run_time(t):
    t.brush('func_prop_zone', targetname='room', at=(0, 0, 0), size=(500, 500, 250))
    t.point('trigger_changevalue', targetname='chg', target='=map_sky', m_iszValueName='zones',
            m_iszNewValue=t.name('room'), m_iszValueType='0')
    t.fullpack('player1', 'player2')
    t.wait(0.5)
    t.fire('chg')
    t.wait(0.5)
    t.mark('fu')
    t.cmd('player1', 'fullupdate')
    t.cmd('player2', 'fullupdate')
    t.wait(0.5)
    for player in ('player1', 'player2'):
        t.expect.msg('SetSky', to=player, count=1, after='fu')
        t.expect.msg('SetSky', to=player, count=1, after='fu', fields={'mode': 1})


@S.test('a spectator who goes to a player in a gap between two zones gets the sky that player has, the one of the area he '
        'came from; to a bot there: the map\'s sky (the engine asks for a client\'s view only, so a bot\'s last area is not '
        'known)', players=2, doc=DOC, covers=('env_sky.zones', 'func_prop_zone'))
def watched_in_a_gap(t):
    t.point('env_sky', targetname='zsky', at=(150, 150, 200), zones=t.name('zone_e'))
    t.brush('func_prop_zone', size=(200, 400, 250), at=(150, 0, 0), targetname='zone_e')
    t.brush('func_prop_zone', size=(200, 400, 250), at=(-150, 0, 0), targetname='zone_w')
    t.fullpack('player1', 'player2')
    t.teleport('player1', (150, 0, 0))
    t.wait(0.3)
    t.teleport('player1', (0, 0, 0))
    t.cmd('player2', 'spectate')
    t.wait(0.5)

    def step(name):     # a window ends a moment before the next one: what a step sends goes out in the mark's own frame
        t.wait(0.5)
        t.mark('to_' + name)
        t.wait(0.1)
        t.mark(name)

    def roam_west():
        t.cmd('player2', 'specmode', '3')
        t.wait(0.2)
        t.teleport('player2', (-150, 0, 0))
    roam_west()
    step('player')
    t.cmd('player2', 'specmode', '4')
    step('west')
    roam_west()
    t.flags('player1', '+8192')     # FL_FAKECLIENT
    step('bot')
    t.cmd('player2', 'specmode', '4')
    t.wait(0.4)
    t.snap('watch', 'player2', 'iuser1')
    step('end')
    t.flags('player1', '-8192')
    zorg = {'mode': 1, 'origin': list(t._abs((150, 150, 200)))}
    t.expect.msg('SetSky', to='player2', count=1, after='player', until='to_west', fields=zorg)
    t.expect.msg('SetSky', to='player2', count=1, after='west', until='to_bot')
    t.expect.msg('SetSky', to='player2', min=0, count=0, after='west', until='to_end', fields=zorg)
    t.expect.value('watch', 'player2', 'iuser1', 4)     # he watches the bot
