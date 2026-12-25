"""func_prop_zone and the "zones" key of env_model and env_static (docs/ENV_STATIC.md "Zones"). An env_model with zones goes
only to players whose view is in one of them (AddToFullPack; fullpack:player1 is what the player's next update holds of
the entity: -1 not sent, else its renderfx). For env_static the clients do the test, with the zone boxes and each prop's
list from the StaticProp messages."""

from etest import Suite

SUITE = Suite('prop_zones', 'func_prop_zone: the zones of env_model and env_static', players=2,
              requires=('EnvStatic_SetView',))
SUITE.server_args = ('+developer', '1')     # console notes
S = SUITE
DOC = 'ENV_STATIC.md'
SENT, NOT_SENT = 0, -1
EAST, GAP, WEST = (150, 0, 0), (0, 0, 0), (-150, 0, 0)


def _areas(t):
    """zone_e and zone_w with a gap of 100 units between them (the room's center)."""
    t.brush('func_prop_zone', size=(200, 400, 250), at=EAST, targetname='zone_e')
    t.brush('func_prop_zone', size=(200, 400, 250), at=WEST, targetname='zone_w')


@S.test('env_model with zones: sent to a player who has not been in any zone yet, then only while his view is in one of its '
        'zones; in a gap between zones the last ones count; a list of two names is both areas; without zones, and with a '
        'name no func_prop_zone has, it is always sent', players=1, doc=DOC, covers=('env_model.zones', 'func_prop_zone'))
def model_zones(t):
    _areas(t)
    models = {'east': 'zone_e', 'both': 'zone_e zone_w', 'none': None, 'wrong': 'no_such_zone'}
    for i, (name, zones) in enumerate(models.items()):
        t.point('env_model', targetname=name, at=(-90 + 60 * i, 200, 40), model='models/barney.mdl',
                zones=zones and ' '.join(t.name(z) for z in zones.split()))
    expect = [('new', GAP, SENT), ('east', EAST, SENT), ('gap_east', GAP, SENT), ('west', WEST, NOT_SENT),
              ('gap_west', GAP, NOT_SENT), ('east2', EAST, SENT)]
    for label, where, _ in expect:
        t.teleport('player1', where)
        t.wait(0.2)
        for name in models:
            t.snap(label + '_' + name, name, 'fullpack:player1')
    for label, _, sent in expect:
        for name in models:
            t.expect.value(label + '_' + name, name, 'fullpack:player1', sent if name == 'east' else SENT)
    t.expect.console('): no func_prop_zone named "%s"' % t.name('no_such_zone'))


@S.test('a trigger_camera into another area: while it runs the view is the camera\'s, so the env_model of that area is sent '
        'and the player\'s own area\'s is not, and the sky is that of the camera\'s zone', players=1, doc=DOC,
        covers=('env_model.zones', 'env_sky.zones'))
def camera_view(t):
    _areas(t)
    t.point('env_model', targetname='east', at=(200, 100, 40), model='models/barney.mdl', zones=t.name('zone_e'))
    t.point('env_model', targetname='west', at=(-200, 100, 40), model='models/barney.mdl', zones=t.name('zone_w'))
    t.point('env_sky', targetname='zsky', at=(150, 150, 200), zones=t.name('zone_e'))
    t.point('trigger_camera', targetname='cam', at=(120, 0, 120), target='look', wait='2', spawnflags='0')
    t.point('info_target', targetname='look', at=(200, 100, 40))
    t.fullpack('player1')
    t.teleport('player1', WEST)
    t.wait(0.3)
    for name in ('east', 'west'):
        t.snap('own_' + name, name, 'fullpack:player1')
    t.mark('cam')
    t.fire('cam', activator='player1')
    t.wait(0.5)
    for name in ('east', 'west'):
        t.snap('cam_' + name, name, 'fullpack:player1')
    t.wait(2)
    for name in ('east', 'west'):
        t.snap('back_' + name, name, 'fullpack:player1')
    t.expect.msg('SetSky', to='player1', min=1, after='cam', within=(0, 0.4),
                 fields={'mode': 1, 'origin': list(t._abs((150, 150, 200)))})
    for label, east, west in (('own', NOT_SENT, SENT), ('cam', SENT, NOT_SENT), ('back', NOT_SENT, SENT)):
        t.expect.value(label + '_east', 'east', 'fullpack:player1', east)
        t.expect.value(label + '_west', 'west', 'fullpack:player1', west)


@S.test('env_static with zones: a player who joins gets the zone boxes (StaticProp ZONE) and each prop with the boxes it '
        'belongs to; a prop without zones, or with a name no func_prop_zone has, has no such list', players=1,
        doc=DOC, covers=('env_static.zones', 'func_prop_zone'))
def static_zones(t):
    _areas(t)
    for i, zones in enumerate(('zone_e zone_w', 'zone_w', None, 'no_such_zone')):
        t.point('env_static', at=(-90 + 60 * i, 200, 40), model='models/barney.mdl', skin=str(i),
                zones=zones and ' '.join(t.name(z) for z in zones.split()))
    t.mark('join')
    t.console('test_player add latejoin')
    t.wait(3)
    t.console('test_player remove latejoin')
    # the brush model's bounds: a unit more to each side than the brush
    for at in (EAST, WEST):
        x, y, z = t._abs(at)
        t.expect.msg('StaticProp', after='join', count=1, fields={
            'type': 5, 'mins': [x - 101, y - 201, z - 1], 'maxs': [x + 101, y + 201, z + 251]})
    t.expect.msg('StaticProp', after='join', count=4, fields={'type': 7})
    for skin, boxes in enumerate((2, 1, 0, 0)):
        t.expect.msg('StaticProp', after='join', count=1, fields={'type': 7, 'skin': skin, 'nzones': boxes})


@S.test('a spectator who watches a player gets the models of the area the player is in; a roaming one those of the area his '
        'own camera is in', players=2, doc=DOC, covers=('env_model.zones',))
def spectator_view(t):
    _areas(t)
    t.point('env_model', targetname='east', at=(200, 100, 40), model='models/barney.mdl', zones=t.name('zone_e'))
    t.teleport('player1', EAST)
    t.teleport('player2', WEST)
    t.wait(0.2)
    t.snap('playing', 'east', 'fullpack:player2')
    t.cmd('player2', 'spectate')
    t.wait(0.5)
    t.cmd('player2', 'specmode', '4')
    t.wait(0.5)
    t.snap('watch_east', 'east', 'fullpack:player2')
    t.teleport('player1', WEST)
    t.wait(0.3)
    t.snap('watch_west', 'east', 'fullpack:player2')
    t.cmd('player2', 'specmode', '3')
    t.wait(0.3)
    t.teleport('player2', EAST)
    t.wait(0.3)
    t.snap('roam_east', 'east', 'fullpack:player2')
    t.expect.value('playing', 'east', 'fullpack:player2', NOT_SENT)
    t.expect.value('watch_east', 'east', 'fullpack:player2', SENT)
    t.expect.value('watch_west', 'east', 'fullpack:player2', NOT_SENT)
    t.expect.value('roam_east', 'east', 'fullpack:player2', SENT)
