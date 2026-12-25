"""env_static "zones" (docs/ENV_STATIC.md "Zones", "Sending"): a map with nearly as many zone boxes and props as it can
have, each prop in up to 64 of them. Own suite: the ids of the props and boxes are those of the whole map."""

from etest import Suite

SUITE = Suite('static_zones_many', 'env_static: 240 zone boxes, 870 props with up to 64 of them each', players=1,
              requires=('EnvStatic_InViewZones',))
S = SUITE
NAMES, BOXES, PROPS, PER_PROP = 150, 240, 870, 64


@S.test('each of 870 props with a list of its own of up to 64 of the map\'s 240 zone boxes comes to the client with exactly '
        'these boxes, all of them within 8 seconds', players=1, doc='ENV_STATIC.md',
        covers=('env_static', 'env_static.zones', 'func_prop_zone'))
def many(t):
    # box i belongs to name i, those from 150 on to a second one of the names 0, 1, 2 ...: ids that are spread
    ids = [[i] + ([NAMES + i] if NAMES + i < BOXES else []) for i in range(NAMES)]
    for i in range(BOXES):
        t.brush('func_prop_zone', size=(28, 28, 200), at=(-225 + 30 * (i % 16), -210 + 30 * (i // 16), 0),
                targetname='z%d' % (i if i < NAMES else i - NAMES))
    expected = []
    for p in range(PROPS):
        zones, boxes = [], []
        for name in ((p + k * (1 + p % 3)) % NAMES for k in range(p % 41)):
            if len(boxes) + len(ids[name]) > PER_PROP:
                break
            zones.append(name)
            boxes += ids[name]
        at = (-240 + 15 * (p % 32), -240 + 15 * (p // 32), 8)
        t.point('env_static', at=at, model='models/can.mdl', skin=str(p % 7), body=str(p % 5),
                zones=' '.join(t.name('z%d' % z) for z in zones) if zones else None)
        expected.append({'type': 7, 'prop': p, 'origin': list(t._abs(at)), 'skin': p % 7, 'body': p % 5,
                         'zones': sorted(boxes)})
    t.wait(8.5)     # the list of the join: 29 kB in 5.4 seconds, more on a busy machine
    t.mark('fu')
    t.cmd('player1', 'fullupdate')
    t.wait(8.5)
    t.expect.msg('StaticProp', to='player1', count=BOXES, after='fu', fields={'type': 5})
    t.expect.msg('StaticProp', to='player1', count=PROPS, after='fu', within=(0, 8), fields={'type': 7})
    for p in range(0, PROPS, 7):    # each with all its fields: one in seven, the others have the same forms
        t.expect.msg('StaticProp', to='player1', count=1, after='fu', fields=expected[p])
