"""env_overlay and who sees it (docs/ENV_OVERLAY.md): "All Players" and "Start On" are for everybody in the game (alive,
dead, waiting, spectating), not for a player in the join menus or a Game Master, and nothing may stay on a screen once it
is off. The activator's own overlay is for a player in play: he loses it at once when he leaves play. Its own suite:
players die, spectate, join late and become Game Master, and a Start On overlay (channel 8) is on for the whole suite."""

from etest import Suite

SUITE = Suite('overlay_play', 'env_overlay: all players (dead, waiting, spectating), the activator\'s own, nothing stays',
              players=3, requires=('Overlay_StartFrame', 'GmMode_RoundStart'))
S = SUITE
DOC = 'ENV_OVERLAY.md'
SPR = 'sprites/640_logo.spr'
ALL = ('player1', 'player2', 'player3')
LATE = '=player4'       # the player "late" that a test adds: the slot after the suite's players
TOGGLE = 3.2            # SPECTATE_TOGGLE_DELAY: "spectate" is refused for 3 s after the last one


def restart(t):
    """everybody back in play (a spectator has left the mode before)"""
    t.console('test_round restart')
    t.wait(TOGGLE)  # the next test can use "spectate" at once, and spawn protection (2 s) is over


def on(t, who, channel, after, n=1, **kw):
    t.expect.msg('Overlay', to=who, count=n, after=after, fields={'channel': channel, 'on': 1}, **kw)


def off(t, who, channel, after, n=1, **kw):
    t.expect.msg('Overlay', to=who, count=n, after=after, fields={'channel': channel, 'on': 0}, **kw)


@S.test('Start On (lasting, channel 8): players got it when they entered play; a fullupdate resends it', players=1,
        doc=DOC, covers=('env_overlay', 'env_overlay:4', 'env_overlay.channel=8'))
def start_on(t):
    t.point('env_overlay', targetname='starton', spawnflags='4', sprite=SPR, channel='8', fadein='0.5')
    t.wait(0.5)
    t.mark('fu')
    t.cmd('player1', 'fullupdate')
    t.wait(0.3)
    t.expect.msg('Overlay', to='player1', count=1, after='fu',
                 fields={'channel': 8, 'on': 1, 'stay': 1, 'elapsed': {'range': (0.3, 600)}})


@S.test('activator mode: a dead activator gets nothing; All Players: the living and the dead get it; Start On stays when '
        'he dies and comes again with his next life', players=2, doc=DOC,
        covers=('env_overlay', 'env_overlay:1', 'env_overlay:4'))
def dead(t):
    t.point('env_overlay', targetname='one', sprite=SPR, channel='2', holdtime='3')
    t.point('env_overlay', targetname='all', spawnflags='1', sprite=SPR, channel='3', holdtime='3')
    t.wait(2.5)     # spawn protection (2 s) from the round start is over
    t.mark('die')
    t.damage('player2', 1000)
    t.wait(0.5)
    t.mark('go')
    t.fire('one', activator='player2')
    t.fire('all')
    t.wait(0.3)
    t.expect.no_msg('Overlay', to='player2', after='die', within=(0, 0.45))
    on(t, 'player2', 2, 'go', n=0)
    for who in ALL[:t.players]:     # just turned on, not the one sent again with his next life
        t.expect.msg('Overlay', to=who, count=1, after='go', fields={'channel': 3, 'on': 1, 'elapsed': 0})
    t.mark('spawn')
    restart(t)
    on(t, 'player2', 8, 'spawn')


@S.test('leaving play: a player who dies loses his own overlay at once (off, no fade), and the All Players one it '
        'covered on that channel comes back', players=1, doc=DOC, covers=('env_overlay', 'env_overlay:1'))
def leave_play(t):
    t.point('env_overlay', targetname='ov', sprite=SPR, channel='5', fadeout='2')
    t.point('env_overlay', targetname='own', sprite=SPR, channel='6', scale='2')
    t.point('env_overlay', targetname='all', spawnflags='1', sprite=SPR, channel='6')
    t.fire('ov', activator='player1')
    t.fire('all')
    t.wait(0.2)
    t.fire('own', activator='player1')
    t.wait(0.3)
    t.mark('die')
    t.damage('player1', 1000)
    t.wait(0.3)
    t.mark('off')
    t.fire('all', use='off')
    t.wait(0.2)
    t.expect.msg('Overlay', to='player1', count=1, after='die', fields={'channel': 5, 'on': 0, 'now': 1})
    t.expect.msg('Overlay', to='player1', count=1, after='die', fields={'channel': 6, 'on': 0, 'now': 1})
    on(t, 'player1', 6, 'die')
    off(t, 'player1', 6, 'off')
    off(t, 'player1', 8, 'die', n=0)
    restart(t)


@S.test('entering play (a new round): a player back in play gets the All Players overlays that are on, where they are now (a timed '
        'one with its elapsed time); an activator overlay is not given back', players=2, doc=DOC,
        covers=('env_overlay', 'env_overlay:1', 'env_overlay.holdtime'))
def enter_play(t):
    t.point('env_overlay', targetname='all', spawnflags='1', sprite=SPR, channel='6', holdtime='20')
    t.point('env_overlay', targetname='one', sprite=SPR, channel='7')
    t.fire('one', activator='player2')
    t.damage('player2', 1000)
    t.wait(0.3)
    t.fire('all')
    t.wait(1.0)
    t.mark('spawn')
    t.console('test_round restart')
    t.wait(TOGGLE)  # the next test can use "spectate" at once, and spawn protection (2 s) is over
    t.expect.msg('Overlay', to='player2', min=1, after='spawn',
                 fields={'channel': 6, 'on': 1, 'elapsed': {'range': (0.8, 2.5)}})
    t.expect.msg('Overlay', to='player2', count=0, after='spawn', fields={'channel': 7, 'on': 1})
    t.fire('all', use='off')
    t.wait(0.1)


@S.test('spectator: gets the All Players ones, never one as the activator; his own goes when he starts to spectate',
        players=3, doc=DOC, covers=('env_overlay', 'env_overlay:1'))
def spectator(t):
    t.point('env_overlay', targetname='all', spawnflags='1', sprite=SPR, channel='2', holdtime='1')
    t.point('env_overlay', targetname='one', sprite=SPR, channel='3')
    t.fire('one', activator='player3', use='on')
    t.wait(0.3)
    t.mark('spec')
    t.cmd('player3', 'spectate')
    t.wait(1.0)
    t.mark('go')
    t.fire('all')
    t.fire('one', activator='player3', use='on')
    t.wait(0.3)
    t.expect.msg('Overlay', to='player3', count=1, after='spec', fields={'channel': 3, 'on': 0, 'now': 1})
    on(t, 'player3', 3, 'go', n=0)
    for who in ALL:
        on(t, who, 2, 'go')
    t.wait(TOGGLE)
    t.cmd('player3', 'spectate')
    restart(t)


@S.test('turned off, toggled off or removed (killtarget) while one player is dead, one spectates and one has just chosen '
        'his loadout: off on every screen', players=3, doc=DOC, covers=('env_overlay', 'env_overlay:1', 'env_overlay.holdtime'))
def off_for_everybody(t):
    for n, ch in (('a', 2), ('b', 3), ('c', 4)):
        t.point('env_overlay', targetname=n, spawnflags='1', sprite=SPR, channel=str(ch))
    t.point('trigger_relay', targetname='rm', killtarget='c')
    t.mark('go')
    for n in 'abc':
        t.fire(n)
    t.wait(0.3)
    t.damage('player2', 1000)
    t.cmd('player3', 'spectate')
    t.wait(1.0)
    t.console('test_join player2 1 2 1 1 1 1 1')
    t.wait(0.5)
    t.mark('off')
    t.fire('a', use='off')
    t.fire('b')
    t.fire('rm')
    t.wait(0.3)
    t.mark('later')
    t.wait(TOGGLE)
    t.cmd('player3', 'spectate')
    restart(t)
    for ch in (2, 3, 4):
        for who in ALL:
            on(t, who, ch, 'go')
            off(t, who, ch, 'off', within=(0, 0.25))
            on(t, who, ch, 'later', n=0)


@S.test('one after another: turned off while a player is dead, while he spectates, and after a new round: off each time, '
        'and nothing comes back', players=2, doc=DOC, covers=('env_overlay', 'env_overlay:1'))
def one_after_another(t):
    for n, ch in (('a', 2), ('b', 3), ('c', 4)):
        t.point('env_overlay', targetname=n, spawnflags='1', sprite=SPR, channel=str(ch))
    t.mark('go')
    for n in 'abc':
        t.fire(n)
    t.wait(0.3)
    t.damage('player2', 1000)
    t.wait(0.5)
    t.mark('a')
    t.fire('a', use='off')
    t.wait(0.3)
    t.cmd('player2', 'spectate')
    t.wait(0.5)
    t.mark('b')
    t.fire('b', use='off')
    t.wait(TOGGLE)
    t.cmd('player2', 'spectate')
    restart(t)
    t.mark('c')
    t.fire('c', use='off')
    t.wait(0.3)
    for ch, mark in ((2, 'a'), (3, 'b'), (4, 'c')):
        for who in ('player1', 'player2'):
            off(t, who, ch, 'go')
            off(t, who, ch, mark, within=(0, 0.25))
            on(t, who, ch, mark, n=0)


@S.test('a timed one that ends while he is dead: nothing is sent again in his next life; two on one channel: the first '
        'one\'s Off leaves the second, and the second\'s Off ends it for the dead player too', players=2, doc=DOC,
        covers=('env_overlay', 'env_overlay:1', 'env_overlay.holdtime', 'env_overlay.channel=6'))
def ends_while_dead(t):
    t.point('env_overlay', targetname='timed', spawnflags='1', sprite=SPR, channel='5', holdtime='1')
    t.point('env_overlay', targetname='x', spawnflags='1', sprite=SPR, channel='6')
    t.point('env_overlay', targetname='y', spawnflags='1', sprite=SPR, channel='6', scale='2')
    t.fire('timed')
    t.fire('x')
    t.wait(0.2)
    t.damage('player2', 1000)
    t.wait(0.3)
    t.fire('y')
    t.wait(0.3)
    t.mark('x')
    t.fire('x', use='off')
    t.wait(0.3)
    t.mark('y')
    t.fire('y', use='off')
    t.wait(1.5)
    t.mark('spawn')
    restart(t)
    for who in ('player1', 'player2'):
        off(t, who, 6, 'x', n=0, within=(0, 0.25))
        off(t, who, 6, 'y')
        on(t, who, 5, 'spawn', n=0)
        on(t, who, 6, 'spawn', n=0)


@S.test('a player in the join menus gets nothing; with his loadout chosen he gets those that are on, with the time they '
        'have been on, and Off reaches him; one who reconnects in between gets none that is off', players=1, doc=DOC,
        covers=('env_overlay', 'env_overlay:1', 'env_overlay:4'))
def joining(t):
    t.point('env_overlay', targetname='all', spawnflags='1', sprite=SPR, channel='4')
    t.mark('join')
    t.console('test_player add late')
    t.wait(1.0)
    t.fire('all')
    t.wait(1.0)
    t.mark('ready')
    t.console('test_join late')
    t.wait(0.5)
    t.mark('off')
    t.fire('all', use='off')
    t.wait(0.3)
    t.fire('all', use='on')
    t.wait(0.3)
    t.console('test_player remove late')
    t.wait(0.3)
    t.fire('all', use='off')
    t.wait(0.3)
    t.mark('again')
    t.console('test_player add late')
    t.wait(0.5)
    t.console('test_join late')
    t.wait(0.5)
    t.console('test_player remove late')
    t.wait(0.3)
    t.expect.no_msg('Overlay', to=LATE, after='join', within=(0, 1.9))
    t.expect.msg('Overlay', to=LATE, count=1, after='ready', within=(0, 0.45),
                 fields={'channel': 4, 'on': 1, 'elapsed': {'range': (0.8, 1.6)}})
    on(t, LATE, 8, 'ready', within=(0, 0.45))
    off(t, LATE, 4, 'off', within=(0, 0.25))
    on(t, LATE, 4, 'again', n=0)
    on(t, LATE, 8, 'again')


@S.test('Game Master: never gets one (All Players); becoming GM drops what he had', players=2, doc=DOC,
        covers=('env_overlay', 'env_overlay:1'))
def game_master(t):
    t.console('mp_gmmode 1')
    t.point('env_overlay', targetname='all', spawnflags='1', sprite=SPR, channel='4')
    t.fire('all')
    t.wait(0.3)
    t.mark('gm')
    t.cmd('player1', 'gmon')
    t.wait(0.3)
    t.cmd('player1', 'gm')
    t.wait(0.5)
    t.mark('go')
    t.fire('all', use='off')
    t.wait(0.1)
    t.fire('all', use='on')
    t.wait(0.3)
    t.expect.msg('Overlay', to='player1', count=1, after='gm', fields={'channel': 4, 'on': 0, 'now': 1})
    t.expect.msg('Overlay', to='player1', count=0, after='go', fields={'channel': 4, 'on': 1})
    t.expect.msg('Overlay', to='player2', count=1, after='go', fields={'channel': 4, 'on': 1})
