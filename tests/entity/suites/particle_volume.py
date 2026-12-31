"""func_particlevolume (docs/AURORA.md "Particles in a brush", sdk/syndicate.fgd): its "Aurora" state message decoded field
by field (on / off, brush model, Density, place, parent), the use types, the resend at a HUD re-initialization
(fullupdate), the downloads, Move with, values that are not usable, keys written while the map runs. What the client
draws: tests/aurora (offline) and pictures."""

from etest import Suite

SUITE = Suite('particle_volume', 'func_particlevolume: Aurora particles in a brush (server side)', players=1)
S = SUITE
SUITE.server_args = ('+developer', '1')    # the entity's console lines (ALERT)
DOC = 'AURORA.md#particles-in-a-brush'
AUR = 'aurora/steamvent.aur'       # names sprites/steam1.spr
TRIGGER = 'AAATRIGGER'
METAL = '666MURMETAL'
ON, OFF = 'On', 'Off'


def volume(t, name=None, at=(0, 0, 32), size=(64, 64, 64), **kv):
    if name:
        kv['targetname'] = name
    kv.setdefault('message', AUR)
    return t.brush('func_particlevolume', size=size, at=at, tex=TRIGGER, **kv)


def fullupdate(t, mark):
    t.mark(mark)
    t.cmd('player1', 'fullupdate')
    t.wait(1.0)


def near(v, tol=0.01):
    return [{'range': (c - tol, c + tol)} for c in v]


ZERO = near((0, 0, 0))      # a brush without an origin brush: the map's origin


@S.test('no name: always on; a HUD re-initialization (fullupdate) sends its state: on, a volume with its brush model, '
        'density 1, no parent, no turn, the script; the script and its sprites are downloads', players=1, doc=DOC,
        covers=('func_particlevolume', 'func_particlevolume.message'))
def unnamed_on(t):
    volume(t, at=(-100, 0, 32), density='7')        # 7: which one it is among the suite's volumes
    volume(t, 'plain')
    fullupdate(t, 'fu')
    t.expect.msg('Aurora', to='player1', count=1, after='fu',
                 fields={'on': 1, 'follow': 0, 'oneshot': 0, 'volume': 1, 'origin': ZERO, 'angles': [0, 0, 0],
                         'model': {'range': (2, 2000)}, 'density': 7, 'script': AUR})
    t.expect.msg('Aurora', to='player1', count=1, after='fu', fields={'ent': 'index:plain', 'density': 1})
    t.expect.precached(AUR, kind='generic')
    t.expect.precached('sprites/steam1.spr', kind='generic')


@S.test('a name without Start On starts off (state Off); each trigger toggles it (On, Off), sent to everybody at once; '
        'On when on and Off when off change nothing', players=1, doc=DOC, covers=('func_particlevolume.targetname',))
def named_toggle(t):
    volume(t, 'p')
    fullupdate(t, 'fu')
    t.snap('s0', 'p', 'ent_state')
    t.mark('go')
    t.fire('p')
    t.wait(0.3)
    t.snap('s1', 'p', 'ent_state')
    t.mark('on2')
    t.fire('p', use='on')
    t.wait(0.3)
    t.mark('off')
    t.fire('p', use='off')
    t.wait(0.3)
    t.snap('s2', 'p', 'ent_state')
    t.mark('off2')
    t.fire('p', use='off')
    t.wait(0.3)
    t.mark('on3')
    t.fire('p', use='on')
    t.wait(0.3)
    t.expect.msg('Aurora', to='player1', count=1, after='fu', within=(0, 0.9),
                 fields={'on': 0, 'volume': 1, 'ent': 'index:p'})
    t.expect.msg('Aurora', count=1, after='go', within=(0, 0.2), fields={'on': 1, 'volume': 1, 'script': AUR})
    t.expect.no_msg('Aurora', after='on2', within=(0, 0.25))
    t.expect.msg('Aurora', count=1, after='off', within=(0, 0.2), fields={'on': 0, 'volume': 1})
    t.expect.no_msg('Aurora', after='off2', within=(0, 0.25))
    t.expect.msg('Aurora', count=1, after='on3', within=(0, 0.2), fields={'on': 1})
    t.expect.value('s0', 'p', 'ent_state', OFF)
    t.expect.value('s1', 'p', 'ent_state', ON)
    t.expect.value('s2', 'p', 'ent_state', OFF)


@S.test('flag 1 Start On with a name: on at the start; without a name the flag changes nothing (always on)',
        players=1, doc=DOC, covers=('func_particlevolume:1',))
def start_on(t):
    volume(t, 'p', at=(-100, 0, 32), spawnflags='1')
    volume(t, at=(100, 0, 32), spawnflags='1', density='8')
    fullupdate(t, 'fu')
    t.expect.msg('Aurora', to='player1', count=1, after='fu', fields={'on': 1, 'ent': 'index:p'})
    t.expect.msg('Aurora', to='player1', count=1, after='fu', fields={'on': 1, 'density': 8})


@S.test('flag 2 and "target" (env_particle\'s Spawn Use and Move with entity) mean nothing here: a trigger toggles it, '
        'no copy, no target looked for', players=1, doc=DOC, covers=('func_particlevolume:1',))
def no_spawn_use(t):
    volume(t, 'p', spawnflags='3', target='nobody')
    t.wait(0.3)
    t.mark('go')
    t.fire('p', activator='player1')
    t.wait(1.5)
    t.expect.msg('Aurora', count=1, after='go', fields={'on': 0, 'oneshot': 0, 'volume': 1})
    t.expect.msg('Aurora', count=1, after='go')


@S.test('Density: 0.5 and 4 are sent; 0, a negative number and 0.001 give 0.01; 1000 and 1e999 give 100; words, nan '
        'and an empty key give 1; each of those with a console line', players=1, doc=DOC,
        covers=('func_particlevolume.density',))
def density(t):
    cases = (('0.5', 0.5), ('4', 4), ('0', 0.01), ('-3', 0.01), ('0.001', 0.01), ('1000', 100), ('1e999', 100),
             ('much', 1), ('nan', 1))
    for i, (value, _) in enumerate(cases):
        volume(t, 'd%d' % i, at=(-160 + 40 * i, 0, 32), size=(16, 16, 16), density=value)
    volume(t, 'none', at=(0, 100, 32), size=(16, 16, 16))
    for i, (_, sent) in enumerate(cases):
        t.wait(0.3)
        t.mark('m%d' % i)
        t.fire('d%d' % i, use='on')
        t.wait(0.3)
        t.expect.msg('Aurora', count=1, after='m%d' % i, within=(0, 0.25), fields={'on': 1, 'density': sent})
        bad = '%s": density is a number from 0.01 to 100, %g is used' % (t.name('d%d' % i), sent)
        if i > 1:
            t.expect.console(bad)
        else:
            t.expect.no_console(bad)
    t.wait(0.3)
    t.mark('none')
    t.fire('none', use='on')
    t.wait(0.3)
    t.expect.msg('Aurora', count=1, after='none', fields={'on': 1, 'density': 1})


@S.test('no usable script (empty, "..", too long): nothing is sent, state Off, console line; a script that is not there: '
        'console line, the state is sent', players=1, doc=DOC, covers=('func_particlevolume.message',))
def bad_script(t):
    volume(t, 'dots', at=(-100, 0, 32), message='../liblist.gam')
    volume(t, 'long', at=(0, 0, 32), message='aurora/' + 'x' * 60 + '.aur')
    volume(t, 'gone', at=(100, 0, 32), message='aurora/not_there.aur', spawnflags='1')
    fullupdate(t, 'fu')
    t.mark('go')
    t.fire('dots', use='on')
    t.fire('long', use='on')
    t.wait(0.4)
    t.snap('s', 'dots', 'ent_state')
    t.expect.msg('Aurora', to='player1', count=1, after='fu', within=(0, 0.9), fields={'on': 1, 'script': 'aurora/not_there.aur'})
    t.expect.no_msg('Aurora', after='go')
    t.expect.value('s', 'dots', 'ent_state', OFF)
    t.expect.not_precached('../liblist.gam')
    t.expect.console('func_particlevolume "%s": no usable particle script' % t.name('dots'))
    t.expect.console('func_particlevolume "%s": no usable particle script' % t.name('long'))
    t.expect.console('func_particlevolume "%s": particle script aurora/not_there.aur not found' % t.name('gone'))


@S.test('an "angles" key does not turn the brush, a point entity of this class (no brush) sends nothing, console line',
        players=1, doc=DOC, covers=('func_particlevolume',))
def angles_and_no_brush(t):
    volume(t, 'p', at=(-100, 0, 32), angles='0 90 0', spawnflags='1')
    t.point('func_particlevolume', targetname='q', at=(100, 0, 64), message=AUR, spawnflags='1', density='9')
    fullupdate(t, 'fu')
    t.expect.msg('Aurora', to='player1', count=1, after='fu',
                 fields={'on': 1, 'angles': [0, 0, 0], 'origin': ZERO, 'ent': 'index:p'})
    t.expect.msg('Aurora', to='player1', count=0, after='fu', fields={'density': 9})
    t.expect.console('func_particlevolume "%s": it has no brush' % t.name('q'))


@S.test('removed (killtarget): every client is told', players=1, doc=DOC, covers=('func_particlevolume',))
def removed(t):
    volume(t, 'p', spawnflags='1')
    t.point('trigger_relay', targetname='kill', killtarget='p')
    t.wait(0.2)
    t.mark('go')
    t.fire('kill')
    t.wait(0.3)
    t.expect.msg('Aurora', count=1, after='go', fields={'removed': 1})


# ------------------------------------------------------------------------------------------------ Move with

def lift(t, name, at, **kv):
    """a func_door that slides 192 units along x and stays there"""
    return t.brush('func_door', size=(32, 32, 32), at=at, tex=METAL, targetname=name, angles='0 0 0', speed='192',
                   lip=str(32 - 192), wait='-1', **kv)


@S.test('Move with: the message names the parent and the place on it, the clients do the rest: nothing is sent while the '
        'parent moves, and a player who joins afterwards gets the same place', players=1, doc=DOC,
        covers=('func_particlevolume.movewith',))
def move_with(t):
    lift(t, 'lift', (-150, 150, 0))
    volume(t, 'p', at=(-150, 100, 32), spawnflags='1', movewith='lift')
    fullupdate(t, 'fu')
    t.mark('go')
    t.fire('lift')
    t.wait(1.5)
    fullupdate(t, 'fu2')
    for m in ('fu', 'fu2'):
        t.expect.msg('Aurora', to='player1', count=1, after=m, within=(0, 0.9),
                     fields={'on': 1, 'ent': 'index:p', 'follow': 1, 'volume': 1, 'target': 'index:lift', 'attachment': -1, 'origin': ZERO,
                             'angles': [0, 0, 0]})
    t.expect.no_msg('Aurora', after='go', within=(0, 1.4))


@S.test('Move with on a turning parent: the place on it does not change while it turns, nothing is sent', players=1, doc=DOC,
        covers=('func_particlevolume.movewith',))
def move_with_turning(t):
    t.brush('func_rotating', size=(32, 32, 32), at=(0, 0, 0), tex=METAL, origin=True, targetname='wheel', speed='90',
            spawnflags='1')
    volume(t, 'p', at=(80, 0, 0), size=(32, 32, 32), origin=True, spawnflags='1', movewith='wheel')
    fullupdate(t, 'fu')
    t.mark('go')
    t.wait(2)
    fullupdate(t, 'fu2')
    for m in ('fu', 'fu2'):
        t.expect.msg('Aurora', to='player1', count=1, after=m, within=(0, 0.9),
                     fields={'on': 1, 'ent': 'index:p', 'follow': 1, 'origin': near((80, 0, 0), 0.6), 'angles': near((0, 0, 0), 0.3)})
    t.expect.no_msg('Aurora', after='go', within=(0, 1.9))


@S.test('Move with and Axis locks: the server sends its place, at most every 0.1 s and only while it moves; off, '
        'nothing is sent, and switching it on sends the place it has then', players=1, doc=DOC,
        covers=('func_particlevolume.parentflags',))
def axis_locks(t):
    lift(t, 'lift', (-150, 150, 0))
    volume(t, 'y', at=(-150, 100, 32), spawnflags='1', movewith='lift', parentflags='4')
    volume(t, 'x', at=(-150, 0, 32), spawnflags='1', movewith='lift', parentflags='2')
    volume(t, 'off', at=(-150, -100, 32), movewith='lift', parentflags='4')
    fullupdate(t, 'fu')
    t.mark('go')
    t.fire('lift')
    t.wait(1.6)
    t.mark('still')
    t.wait(0.5)
    t.mark('on')
    t.fire('off', use='on')
    t.wait(0.5)
    t.expect.msg('Aurora', to='player1', count=1, after='fu', within=(0, 0.9),
                 fields={'on': 1, 'follow': 0, 'ent': 'index:y', 'origin': ZERO})
    t.expect.msg('Aurora', min=7, after='go', within=(0, 1.5), fields={'follow': 0, 'ent': 'index:y'})
    t.expect.msg('Aurora', min=1, after='go', within=(0, 1.5),
                 fields={'follow': 0, 'ent': 'index:y', 'origin': near((192, 0, 0), 0.5)})
    t.expect.msg('Aurora', count=0, after='go', within=(0, 1.5), fields={'ent': 'index:x'})       # locked on x: it stays
    t.expect.msg('Aurora', count=0, after='go', within=(0, 1.5), fields={'ent': 'index:off'})       # off
    t.expect.no_msg('Aurora', after='still', within=(0, 0.45))
    t.expect.msg('Aurora', count=1, after='on', fields={'on': 1, 'ent': 'index:off', 'origin': near((192, 0, 0), 0.5)})


@S.test('a parent the clients are not sent (it is hidden): the server sends the place itself, and the parent again once it '
        'is shown', players=1, doc=DOC, covers=('func_particlevolume.movewith',))
def hidden_parent(t):
    t.brush('func_wall_toggle', size=(64, 64, 32), at=(-150, 150, 0), tex=METAL, targetname='hid', spawnflags='1')
    volume(t, 'p', at=(-150, 100, 32), spawnflags='1', movewith='hid')
    fullupdate(t, 'fu')
    t.mark('show')
    t.fire('hid')
    t.wait(0.5)
    t.expect.msg('Aurora', to='player1', count=1, after='fu', within=(0, 0.9), 
                 fields={'on': 1, 'follow': 0, 'origin': ZERO, 'ent': 'index:p'})
    t.expect.msg('Aurora', count=1, after='show', fields={'on': 1, 'follow': 1, 'origin': ZERO})


@S.test('trigger_changeparent: the new parent is sent once, no parent once; the parent killed: the volume stays where it is',
        players=1, doc=DOC, covers=('func_particlevolume.movewith',))
def change_parent(t):
    lift(t, 'a', (-150, 150, 0))
    lift(t, 'b', (-150, -150, 0))
    volume(t, 'p', at=(-150, 100, 32), spawnflags='1')
    volume(t, 'q', at=(-150, 0, 32), spawnflags='1', movewith='b')
    t.point('trigger_changeparent', targetname='give', target='p', m_iszNewParent='a')
    t.point('trigger_changeparent', targetname='drop', target='p')
    t.point('trigger_relay', targetname='kill', killtarget='b')
    t.wait(0.3)
    t.mark('give')
    t.fire('give')
    t.wait(0.5)
    t.fire('a')
    t.wait(1.5)
    t.mark('drop')
    t.fire('drop')
    t.wait(0.5)
    t.fire('b')
    t.wait(1.5)
    t.mark('kill')
    t.fire('kill')
    t.wait(0.5)
    t.expect.msg('Aurora', count=1, after='give', within=(0, 1.9), fields={'follow': 1, 'ent': 'index:p', 'origin': ZERO})
    t.expect.msg('Aurora', count=1, after='drop', within=(0, 1.9),
                 fields={'follow': 0, 'ent': 'index:p', 'origin': near((192, 0, 0), 0.5)})
    t.expect.msg('Aurora', count=1, after='kill', fields={'follow': 0, 'ent': 'index:q', 'origin': near((192, 0, 0), 0.5)})


# ------------------------------------------------------------------------------------------------ run-time keys

@S.test('trigger_changevalue: density and message are sent with the new value; a density outside 0.01 to 100 is cut to it '
        '(a word is 0 for trigger_changevalue), a script name that is not usable keeps the one before', players=1, doc=DOC,
        covers=('func_particlevolume.density', 'func_particlevolume.message'))
def runtime_keys(t):
    volume(t, 'p', spawnflags='1')
    for name, key, value in (('d5', 'density', '5'), ('d0', 'density', '-1'), ('d9', 'density', '99999'),
                             ('dx', 'density', 'x'), ('mist', 'message', 'aurora/mist.aur'),
                             ('bad', 'message', 'aurora/' + 'y' * 300)):
        t.point('trigger_changevalue', targetname=name, target='p', m_iszValueName=key, m_iszNewValue=value)
    t.wait(0.3)
    for name, sent in (('d5', {'density': 5}), ('d0', {'density': 0.01}), ('d9', {'density': 100}), ('dx', {'density': 0.01}),
                       ('mist', {'script': 'aurora/mist.aur', 'density': 0.01}), ('bad', {'script': 'aurora/mist.aur'})):
        t.mark(name)
        t.fire(name)
        t.wait(0.4)
        t.expect.msg('Aurora', count=1, after=name, within=(0, 0.35), fields=dict(sent, on=1, volume=1, ent='index:p'))
    t.expect.console('func_particlevolume "%s": no usable particle script, aurora/mist.aur stays' % t.name('p'))
