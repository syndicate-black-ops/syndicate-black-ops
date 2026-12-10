"""Brush entities' "material" key (FGD base BrushMaterial; sound.cpp BrushMaterial_KeyValue / BrushMaterial_Spawn):
a material letter goes in the entity's body as MAT_BRUSH_BODY (tag 4001 << 8 | letter), which every client gets in
the entity state; footsteps (pm_shared.c) and bullet hits (ev_hldm.cpp, sound.cpp) on the entity use it instead of
its textures. The step and hit sounds of the material are precached with the map. Numbers (func_breakable's list,
left on walls and doors in custom maps) are not a material: the key does nothing, as in 1.38."""

from etest import Suite

SUITE = Suite('brush_material', 'Brush entities: "material" key', players=0)
S = SUITE
DOC = 'MATERIALS.md#brush-entities'
TAG = 4001 << 8
# the FGD's choices (materials/types.txt): letter -> name
CHOICES = {'C': 'Concrete', 'M': 'Metal', 'D': 'Dirt', 'V': 'Vent', 'G': 'Grate', 'T': 'Tile', 'S': 'Slosh',
           'W': 'Wood', 'P': 'Computer', 'Y': 'Glass', 'A': 'Grass', 'E': 'Carpet', 'R': 'Gravel', 'N': 'Snow',
           'L': 'Light Snow', 'Z': 'Mud', 'I': 'Tin', 'X': 'Paper', 'K': 'Custom'}


def body(letter):
    return TAG | ord(letter)


@S.test('func_wall "material", every choice: the wall\'s body carries the letter for the clients (tag 4001 << 8 | '
        'letter)', doc=DOC,
        covers=('func_wall.material',) + tuple('func_wall.material=%s' % c for c in CHOICES))
def every_choice(t):
    for i, letter in enumerate(CHOICES):
        t.brush('func_wall', targetname='w%s' % letter, size=(16, 16, 16),
                at=(-200 + (i % 7) * 64, -150 + (i // 7) * 100, 0), material=letter)
    t.wait(0.3)
    for letter in CHOICES:
        t.snap('s', 'w%s' % letter, 'body')
    for letter in CHOICES:
        t.expect.value('s', 'w%s' % letter, 'body', body(letter))


@S.test('"material" with a number (func_breakable\'s list, as custom maps leave it on walls) or empty: no material, '
        'the body stays 0 and the textures decide, as in 1.38; a lower-case letter is the letter', doc=DOC,
        covers=('func_wall.material', 'func_wall.material='))
def not_a_material(t):
    t.brush('func_wall', targetname='num', size=(16, 16, 16), at=(-100, 0, 0), material='2')
    t.brush('func_wall', targetname='zero', size=(16, 16, 16), at=(-30, 0, 0), material='0')
    t.brush('func_wall', targetname='empty', size=(16, 16, 16), at=(40, 0, 0), material='')
    t.brush('func_wall', targetname='lower', size=(16, 16, 16), at=(110, 0, 0), material='m')
    t.brush('func_wall', targetname='none', size=(16, 16, 16), at=(180, 0, 0))
    t.wait(0.3)
    for n in ('num', 'zero', 'empty', 'lower', 'none'):
        t.snap('s', n, 'body')
    for n in ('num', 'zero', 'empty', 'none'):
        t.expect.value('s', n, 'body', 0)
    t.expect.value('s', 'lower', 'body', body('M'))


@S.test('"material" Snow on a wall of a map with no snow texture: the snow step and hit sounds are precached with the '
        'map (footsteps and hits on the wall play them)', doc=DOC, covers=('func_wall.material=N',))
def precache(t):
    t.brush('func_wall', targetname='snow', size=(64, 64, 8), at=(0, 0, 0), material='N')
    t.wait(0.3)
    t.snap('s', 'snow', 'body')
    t.expect.value('s', 'snow', 'body', body('N'))
    for n in range(1, 7):
        t.expect.precached('player/pl_snow%d.wav' % n)


@S.test('"material" changed at run time (test_kv, as trigger_changevalue): a material the map loaded is taken; a '
        'value that is no material letter changes nothing', doc=DOC,
        covers=('func_wall.material=W',))
def runtime(t):
    t.brush('func_wall', targetname='rt', size=(16, 16, 16), at=(0, 0, 0), material='W')
    t.brush('func_wall', targetname='other', size=(16, 16, 16), at=(80, 0, 0), material='M')
    t.wait(0.3)
    t.kv('rt', 'material', 'M')
    t.wait(0.1)
    t.snap('a', 'rt', 'body')
    t.expect.value('a', 'rt', 'body', body('M'))
    t.kv('rt', 'material', 'Q')     # not a material letter: ignored
    t.wait(0.1)
    t.snap('b', 'rt', 'body')
    t.expect.value('b', 'rt', 'body', body('M'))


def simple(cls, **kv):
    @S.test('%s "material" Metal: its body carries M for the clients' % cls, doc=DOC,
            covers=('%s.material' % cls, '%s.material=M' % cls))
    def case(t):
        t.brush(cls, targetname='e', size=(32, 32, 32), at=(0, 0, 0), material='M', **kv)
        t.wait(0.5)
        t.snap('s', 'e', 'body')
        t.expect.value('s', 'e', 'body', body('M'))
    case.__name__ = 'class_' + cls
    return case


for _cls in ('func_wall_toggle', 'func_door', 'func_door_rotating', 'func_button', 'func_rot_button',
             'momentary_rot_button', 'momentary_door', 'func_conveyor', 'button_target', 'func_pendulum',
             'func_plat', 'func_platrot'):
    simple(_cls)
simple('func_rotating', origin=True)
simple('func_guntarget')


@S.test('func_train "material" Metal: its body carries M, also while it moves', doc=DOC,
        covers=('func_train.material', 'func_train.material=M'))
def train(t):
    t.point('path_corner', targetname='p1', target='p2', at=(-150, 100, 40))
    t.point('path_corner', targetname='p2', target='p1', at=(150, 100, 40), wait='-1')
    t.brush('func_train', size=(32, 32, 32), at=(-150, 100, 40), targetname='tr', target='p1', speed='100',
            material='M')
    t.wait(0.5)
    t.fire('tr')
    t.wait(1.0)
    t.snap('s', 'tr', 'body', 'velocity')
    t.expect.value('s', 'tr', 'body', body('M'))


@S.test('func_tracktrain "material" Metal: its body carries M', doc=DOC,
        covers=('func_tracktrain.material', 'func_tracktrain.material=M'))
def tracktrain(t):
    t.point('path_track', targetname='t1', target='t2', at=(-200, 100, 0))
    t.point('path_track', targetname='t2', at=(200, 100, 0))
    t.brush('func_tracktrain', targetname='tt', size=(32, 32, 16), at=(-200, 100, 0), target='t1', wheels='8',
            height='0', speed='100', startspeed='0', material='M')
    t.wait(0.5)
    t.snap('s', 'tt', 'body')
    t.expect.value('s', 'tt', 'body', body('M'))


@S.test('func_vehicle "material" Metal: its body carries M', doc=DOC,
        covers=('func_vehicle.material', 'func_vehicle.material=M'))
def vehicle(t):
    t.point('path_track', targetname='v1', target='v2', at=(0, -150, 0))
    t.point('path_track', targetname='v2', target='v1', at=(0, 150, 0))
    t.brush('func_vehicle', size=(128, 128, 16), at=(0, -150, 0), origin=True, targetname='car', target='v1',
            height='8', length='128', width='128', speed='200', acceleration='5', sounds='0', material='M')
    t.wait(0.5)
    t.snap('s', 'car', 'body')
    t.expect.value('s', 'car', 'body', body('M'))


def trackchange(cls):
    @S.test('%s "material" Metal: its body carries M' % cls, doc=DOC,
            covers=('%s.material' % cls, '%s.material=M' % cls))
    def case(t):
        t.point('path_track', targetname='far1', target='far2', at=(-220, -220, 0))
        t.point('path_track', targetname='far2', at=(-120, -220, 0))
        t.brush('func_tracktrain', targetname='tr', size=(32, 32, 16), at=(-220, -220, 0), target='far1',
                wheels='8', height='0', speed='0')
        t.point('path_track', targetname='p_top', at=(0, 60, 72))
        t.point('path_track', targetname='p_bot', at=(0, 60, 8))
        t.brush(cls, targetname='p', size=(48, 48, 16), at=(0, 60, 64), origin=True, toptrack='p_top',
                bottomtrack='p_bot', train='tr', speed='200', height='64', material='M')
        t.wait(0.5)
        t.snap('s', 'p', 'body')
        t.expect.value('s', 'p', 'body', body('M'))
    case.__name__ = 'class_' + cls
    return case


trackchange('func_trackchange')
trackchange('func_trackautochange')
