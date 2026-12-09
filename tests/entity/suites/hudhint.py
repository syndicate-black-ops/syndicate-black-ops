"""env_hudhint (docs-site mapping/entities/env_hudhint, sdk/syndicate.fgd): the HudHint message field by field
(command, message, hold time in tenths of a second), the activator vs All Players, Off, Once per player, Show on player
spawn, master, and no hint for a dead player. The key and the kb_act.lst description are the client's (hud_hint.cpp)."""

from etest import Suite

SUITE = Suite('hudhint', 'env_hudhint: keys and the HudHint message', players=2)
S = SUITE
SUITE.server_args = ('+developer', '1')    # the entity's console line at map start
DOC = 'FGD env_hudhint'


@S.test('the activator only by default; flag 1 All Players: every player in play; command and message sent as typed, '
        'the hold time in tenths of a second (default 5 s)', players=2, doc=DOC,
        covers=('env_hudhint', 'env_hudhint:1', 'env_hudhint.command', 'env_hudhint.message', 'env_hudhint.holdtime'))
def activator_and_all(t):
    t.point('env_hudhint', targetname='one', command='+use', message='Open the door')
    t.point('env_hudhint', targetname='all', spawnflags='1', command='+reload', message='Everybody', holdtime='2.5')
    t.mark('go')
    t.fire('one', activator='player2', use='on')
    t.fire('all', activator='player2', use='on')
    t.wait(0.2)
    t.expect.msg('HudHint', to='player2', count=1, after='go',
                 fields={'show': 1, 'hold': 50, 'command': '+use', 'text': 'Open the door'})
    t.expect.msg('HudHint', to='player1', count=0, after='go', fields={'text': 'Open the door'})
    for p in ('player1', 'player2'):
        t.expect.msg('HudHint', to=p, count=1, after='go',
                     fields={'show': 1, 'hold': 25, 'command': '+reload', 'text': 'Everybody'})


@S.test('command only (the client shows its kb_act.lst description), message only, both; neither: nothing sent '
        '(console line at map start)', players=1, doc=DOC,
        covers=('env_hudhint.command', 'env_hudhint.message'))
def command_message(t):
    t.point('env_hudhint', targetname='cmd', command='+attack')
    t.point('env_hudhint', targetname='msg', message='Look up, %n')
    t.point('env_hudhint', targetname='both', command='impulse 100', message='Light')
    t.point('env_hudhint', targetname='none')
    t.mark('go')
    for n in ('cmd', 'msg', 'both', 'none'):
        t.fire(n, activator='player1', use='on')
    t.wait(0.2)
    t.expect.msg('HudHint', to='player1', count=1, after='go', fields={'show': 1, 'command': '+attack', 'text': ''})
    t.expect.msg('HudHint', to='player1', count=1, after='go', fields={'show': 1, 'command': '', 'text': 'Look up, %n'})
    t.expect.msg('HudHint', to='player1', count=1, after='go',
                 fields={'show': 1, 'command': 'impulse 100', 'text': 'Light'})
    t.expect.msg('HudHint', to='player1', count=3, after='go', fields={'show': 1})
    t.expect.console('has neither a command nor a message')


@S.test('Off hides it (show 0 with the same id); toggle and On show it; hold time 0 = until hidden', players=1,
        doc=DOC, covers=('env_hudhint.holdtime',))
def off_hides(t):
    t.point('env_hudhint', targetname='h', command='+use', holdtime='0')
    t.mark('go')
    t.fire('h', activator='player1', use='toggle')
    t.wait(0.2)
    t.mark('off')
    t.fire('h', activator='player1', use='off')
    t.wait(0.2)
    t.expect.msg('HudHint', to='player1', count=1, after='go', within=(0, 0.2), fields={'show': 1, 'hold': 0})
    t.expect.msg('HudHint', to='player1', count=1, after='off', fields={'show': 0})


@S.test('flag 2 Once per player: a second trigger sends nothing to the player who saw it', players=1, doc=DOC,
        covers=('env_hudhint:2',))
def once(t):
    t.point('env_hudhint', targetname='o', spawnflags='2', message='Only once')
    t.point('env_hudhint', targetname='r', message='Every time')
    t.mark('go')
    for _ in range(3):
        t.fire('o', activator='player1', use='on')
        t.fire('r', activator='player1', use='on')
        t.wait(0.2)
    t.expect.msg('HudHint', to='player1', count=1, after='go', fields={'text': 'Only once'})
    t.expect.msg('HudHint', to='player1', count=3, after='go', fields={'text': 'Every time'})


@S.test('master: nothing while the master is off', players=1, doc=DOC, covers=('env_hudhint.master',))
def master(t):
    t.point('env_state', targetname='st')
    t.point('env_hudhint', targetname='m', message='Mastered', master='st')
    t.mark('locked')
    t.fire('m', activator='player1', use='on')
    t.wait(0.3)
    t.fire('st', use='on')
    t.wait(0.1)
    t.mark('open')
    t.fire('m', activator='player1', use='on')
    t.wait(0.3)
    t.expect.msg('HudHint', to='player1', count=0, after='locked', within=(0, 0.3), fields={'text': 'Mastered'})
    t.expect.msg('HudHint', to='player1', count=1, after='open', fields={'text': 'Mastered'})


@S.test('flag 4 Show on player spawn: each spawn into play sends it to the spawning player only', players=2, doc=DOC,
        covers=('env_hudhint:4',))
def on_spawn(t):
    t.point('env_hudhint', targetname='sp', spawnflags='4', command='+jump', message='Entity test spawn hint')
    t.mark('go')
    t.console('test_spawn player1')
    t.wait(1.0)
    t.console('test_spawn player1')
    t.wait(1.0)
    t.expect.msg('HudHint', to='player1', min=2, after='go', fields={'text': 'Entity test spawn hint'})
    t.expect.msg('HudHint', to='player2', count=0, after='go', fields={'text': 'Entity test spawn hint'})


@S.test('All Players: a dead player gets none, neither does an activator who is dead', players=2, doc=DOC,
        covers=('env_hudhint:1',))
def not_dead(t):
    t.point('env_hudhint', targetname='d', spawnflags='1', message='Alive only')
    t.point('env_hudhint', targetname='da', message='Dead activator')
    t.wait(2.5)     # past the 2 s spawn protection (CCoop::PlayerSpawn)
    t.damage('player1', 5000)
    t.wait(0.5)
    t.mark('go')
    t.fire('d', activator='player2', use='on')
    t.fire('da', activator='player1', use='on')
    t.wait(0.3)
    t.console('test_spawn player1')
    t.wait(0.5)
    t.expect.msg('HudHint', to='player2', count=1, after='go', fields={'text': 'Alive only'})
    t.expect.msg('HudHint', to='player1', count=0, after='go', fields={'text': 'Alive only'})
    t.expect.msg('HudHint', to='player1', count=0, after='go', fields={'text': 'Dead activator'})
