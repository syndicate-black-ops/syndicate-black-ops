"""The limits of env_static and func_prop_zone (docs/ENV_STATIC.md "Zones" and "Limits"): 64 zone boxes per prop, 256
boxes and 1024 props per map. A prop whose zones do not fit is shown everywhere, never hidden in the boxes that are left
out, and the mapper is told in the server console, also without developer 1 (this suite's server runs without it). Own
suite: the limits per map count every test's entities, in the order of the tests (71 boxes in the first one, the rest up
to 256 and three more in the second, the 1024 props in the third)."""

from etest import Suite

SUITE = Suite('static_limits', 'env_static, env_model, env_sky: more zone boxes or props than fit', players=1,
              requires=('EnvStatic_SetView',))
S = SUITE
DOC = 'ENV_STATIC.md'
SENT, NOT_SENT = 0, -1
PER_PROP, PER_MAP, PROPS = 64, 256, 1024
MANY = 70
SKY_BOXES = 20
TABLE = 16      # seconds until a player has all boxes and props of the map (9 s, more on a busy machine)


@S.test('zones with 70 boxes: an env_model and an env_static with them are shown everywhere (the env_model is sent, the '
        'env_static has no zones), with one console line per "zones" value; another env_model keeps its zone', players=1, doc=DOC,
        covers=('env_model.zones', 'env_static.zones', 'func_prop_zone'))
def many_boxes(t):
    grid = [(-230 + (i % 10) * 48, -150 + (i // 10) * 48, 0) for i in range(MANY)]
    for at in grid:
        t.brush('func_prop_zone', size=(48, 48, 250), at=at, targetname='many')
    t.brush('func_prop_zone', size=(40, 40, 250), at=(230, 230, 0), targetname='corner')
    t.point('env_model', targetname='mdl', at=(0, 200, 40), model='models/barney.mdl', zones=t.name('many'))
    t.point('env_model', targetname='ctl', at=(60, 200, 40), model='models/barney.mdl', zones=t.name('corner'))
    t.point('env_static', at=(0, 200, 80), model='models/barney.mdl', zones=t.name('many'), skin='1')
    t.point('env_static', at=(60, 200, 80), model='models/barney.mdl', zones=t.name('many') + ' ' + t.name('corner'), skin='2')
    t.fullpack('player1')
    for label, at in (('corner', (230, 230, 0)), ('first', grid[0]), ('last', grid[-1])):
        t.teleport('player1', at)
        t.wait(0.3)
        for name in ('mdl', 'ctl'):
            t.snap(label + '_' + name, name, 'fullpack:player1')
    t.wait(TABLE)       # player1's own ones
    t.mark('join')
    t.console('test_player add latejoin')
    t.wait(TABLE)       # the third test counts what the next one in this slot gets
    t.console('test_player remove latejoin')
    for label in ('corner', 'first', 'last'):
        t.expect.value(label + '_mdl', 'mdl', 'fullpack:player1', SENT)
        t.expect.value(label + '_ctl', 'ctl', 'fullpack:player1', SENT if label == 'corner' else NOT_SENT)
    for prop, skin in ((0, 1), (1, 2)):
        t.expect.msg('StaticProp', after='join', count=1, fields={'type': 7, 'prop': prop, 'skin': skin, 'zones': []})
    line = '%s at (%.0f %.0f %.0f): its zones "%s" have more than %d func_prop_zone boxes'
    many, both = t.name('many'), t.name('many') + ' ' + t.name('corner')
    # the props' zones are looked up before the env_model's (ServerActivate)
    t.expect.console(line % (('env_static',) + tuple(t._abs((0, 200, 80))) + (many, PER_PROP)))
    t.expect.console(line % (('env_static',) + tuple(t._abs((60, 200, 80))) + (both, PER_PROP)))
    t.expect.no_console(line % (('env_model',) + tuple(t._abs((0, 200, 40))) + (many, PER_PROP)))


@S.test('a map with more than 256 boxes: an env_model of an area with a box that is left out is sent everywhere, one of an '
        'area whose boxes all fit only in it; an env_sky with 20 boxes is seen in the last of them', players=1, doc=DOC,
        covers=('env_model.zones', 'env_sky.zones', 'func_prop_zone'))
def map_boxes(t):
    near, half, half2 = (-160, -160, 0), (160, -160, 0), (160, 160, 0)
    t.brush('func_prop_zone', size=(150, 150, 250), at=near, targetname='near')
    t.brush('func_prop_zone', size=(150, 150, 250), at=half, targetname='half')
    sky = [(-228 + i * 24, 0, 0) for i in range(SKY_BOXES)]
    for at in sky:
        t.brush('func_prop_zone', size=(24, 60, 250), at=at, targetname='strip')
    for _ in range(PER_MAP - (MANY + 1) - 2 - SKY_BOXES):
        t.point('func_prop_zone', at=(0, 200, 0), targetname='fill', model='models/player.mdl')
    # the map's 257th, 258th and 259th box
    t.brush('func_prop_zone', size=(150, 150, 250), at=half2, targetname='half')
    t.brush('func_prop_zone', size=(40, 40, 250), at=(-230, 230, 0), targetname='gone')
    t.brush('func_prop_zone', size=(40, 40, 250), at=(-180, 230, 0), targetname='gone')
    models = {'near': 'near', 'half': 'half', 'mixed': 'near gone', 'gone': 'gone'}
    for i, (name, zones) in enumerate(models.items()):
        t.point('env_model', targetname='m_' + name, at=(-90 + 60 * i, 200, 40), model='models/barney.mdl',
                zones=' '.join(t.name(z) for z in zones.split()))
    t.point('env_sky', targetname='zsky', at=(0, 200, 200), zones=t.name('strip'))
    t.fullpack('player1')
    for label, at in (('near', near), ('half', half)):
        t.teleport('player1', at)
        t.wait(0.3)
        for name in models:
            t.snap(label + '_' + name, 'm_' + name, 'fullpack:player1')
    t.mark('strip')
    t.teleport('player1', sky[-1])
    t.wait(0.5)
    for label in ('near', 'half'):
        for name in models:
            t.expect.value(label + '_' + name, 'm_' + name, 'fullpack:player1',
                           NOT_SENT if (label, name) == ('half', 'near') else SENT)
    t.expect.msg('SetSky', to='player1', count=1, after='strip',
                 fields={'mode': 1, 'origin': list(t._abs((0, 200, 200)))})
    x, y, z = t._abs(half2)
    t.expect.console('more than %d func_prop_zone boxes: "%s" at (%.0f %.0f %.0f) and the boxes after it are left out' % (
        PER_MAP, t.name('half'), x, y, z + 125))


@S.test('a map with more than 1024 env_static: the first 1024 are sent, the console names the first one that is left out',
        players=1, doc=DOC, covers=('env_static',))
def props(t):
    spots = [(-240 + (i % 32) * 15, -240 + (i // 32) * 15, 8) for i in range(PROPS + 4)]
    for at in spots:
        t.point('env_static', at=at, model='models/can.mdl')
    t.mark('join')
    t.console('test_player add latejoin')
    t.wait(TABLE)
    t.console('test_player remove latejoin')
    t.expect.msg('StaticProp', after='join', count=PROPS, fields={'type': 7})
    x, y, z = t._abs(spots[PROPS - 2])      # the first test has two props
    t.expect.console('more than %d env_static props: the one at (%.0f %.0f %.0f), "models/can.mdl", and the props after it '
                     'are left out' % (PROPS, x, y, z))
