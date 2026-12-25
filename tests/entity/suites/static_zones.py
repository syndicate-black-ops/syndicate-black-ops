"""env_static "zones" (docs/ENV_STATIC.md "Zones", "Sending"): what a client gets when it joins (or asks for everything
again with fullupdate). Own suite: the order of the props and the ids of the zone boxes are those of the whole map."""

from etest import Suite

SUITE = Suite('static_zones', 'env_static: the props of the player\'s zones first', players=1,
              requires=('EnvStatic_InViewZones',))
S = SUITE
MODEL = 'models/barney.mdl'


@S.test('the client gets the func_prop_zone boxes, then the props with the ids of their boxes: those that are drawn where '
        'the player is come first (those without zones too), then the others', players=1, doc='ENV_STATIC.md',
        covers=('env_static', 'env_static.zones', 'func_prop_zone'))
def order(t):
    t.brush('func_prop_zone', size=(100, 100, 200), at=(-150, 150, 0), targetname='zone_a')
    t.brush('func_prop_zone', size=(100, 100, 200), at=(150, 150, 0), targetname='zone_b')
    t.point('env_static', at=(-150, 150, 0), model=MODEL, skin='1', zones=t.name('zone_a'))
    t.point('env_static', at=(-150, 100, 0), model=MODEL, skin='2', zones=t.name('zone_a'))
    t.point('env_static', at=(150, 150, 0), model=MODEL, skin='3', zones='%s %s' % (t.name('zone_a'), t.name('zone_b')))
    t.point('env_static', at=(0, 150, 0), model=MODEL, skin='4')
    t.fullpack('player1')       # SetupVisibility runs for this test player every frame
    t.teleport('player1', (150, 150, 0))
    t.wait(0.5)
    t.mark('fu')
    t.cmd('player1', 'fullupdate')
    t.wait(1.5)
    # the brush models' bounds: a unit more to each side than the brush
    for zone, at in enumerate(((-150, 150, 0), (150, 150, 0))):
        x, y, z = t._abs(at)
        t.expect.msg('StaticProp', to='player1', count=1, after='fu', fields={
            'type': 5, 'zone': zone, 'mins': [x - 51, y - 51, z - 1], 'maxs': [x + 51, y + 51, z + 201]})
    t.expect.msg('StaticProp', to='player1', count=2, after='fu', fields={'type': 5})
    for nth, (skin, zones) in enumerate(((3, [0, 1]), (4, []), (1, [0]), (2, [0]))):
        t.expect.msg('StaticProp', to='player1', count=1, after='fu', fields={
            'type': 7, 'skin': skin, 'nth': nth, 'zones': zones, 'visible': 1})
