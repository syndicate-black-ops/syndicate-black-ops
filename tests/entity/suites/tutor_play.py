"""env_tutor and who gets it (docs/TUTOR_PORT.md): a message for all players goes to everybody in the game: alive, dead,
waiting and spectating, not to a player in the join menus or a Game Master. It stays when a player dies or spectates, and
nothing may stay on a screen once it is over: each test ends with every window closed. "Activator only" is for a player
in play. Its own suite: players die, spectate, join late and become Game Master."""

from etest import Suite

SUITE = Suite('tutor_play', 'env_tutor: all players (dead, waiting, spectating), activator only, nothing stays', players=3,
              requires=('Tutor_StartFrame', 'GmMode_RoundStart'))
S = SUITE
DOC = 'TUTOR_PORT.md'
ALL = ('player1', 'player2', 'player3')
LATE = '=player4'       # the player "late" that a test adds: the slot after the suite's players
OBS_ROAMING, OBS_IN_EYE = 3, 4
TOGGLE = 3.2            # SPECTATE_TOGGLE_DELAY: "spectate" is refused for 3 s after the last one


def tutor(t, name, **kw):
    kw.setdefault('spawnflags', '8')        # all players, repeatable
    kw.setdefault('message', name)
    kw.setdefault('holdtime', '0')
    return t.point('env_tutor', targetname=name, **kw)


def restart(t):
    """everybody back in play (a spectator has left the mode before)"""
    t.console('test_round restart')
    t.wait(TOGGLE)  # the next test can use "spectate" at once, and spawn protection (2 s) is over
    for who in ALL[:t.players]:
        t.snap('alive', who, 'iuser1')
        t.expect.value('alive', who, 'iuser1', 0)


def shown(t, who, text, after, n=1, **kw):
    t.expect.msg('TutorText', to=who, count=n, after=after, fields={'text': text}, **kw)


def closed(t, who, after, n=1, **kw):
    t.expect.msg('TutorClose', to=who, count=n, after=after, **kw)


@S.test('all players: the living, a dead player and a spectator (free look, first person) get it once each, and Off '
        'closes it for each', players=3, doc=DOC, covers=('env_tutor', 'env_tutor:8', 'env_tutor.holdtime'))
def all_states(t):
    tutor(t, 'a')
    tutor(t, 'b')
    t.wait(2.5)
    t.damage('player2', 1000)
    t.cmd('player3', 'spectate')
    t.wait(1.0)
    for name, mode in (('a', OBS_ROAMING), ('b', OBS_IN_EYE)):
        t.cmd('player3', 'specmode', str(mode))
        t.wait(0.3)
        t.snap(name, 'player3', 'iuser1')
        t.mark(name + '_on')
        t.fire(name, use='on')
        t.wait(0.3)
        t.mark(name + '_off')
        t.fire(name, use='off')
        t.wait(0.3)
        t.expect.value(name, 'player3', 'iuser1', mode)
        for who in ALL:
            shown(t, who, name, name + '_on')
            closed(t, who, name + '_off', within=(0, 0.25))
    t.wait(TOGGLE)
    t.cmd('player3', 'spectate')
    restart(t)


@S.test('a player in the join menus gets nothing; with his loadout chosen he waits for the round and gets it; one who '
        'reconnects starts without a window', players=2, doc=DOC, covers=('env_tutor', 'env_tutor:8'))
def joining(t):
    tutor(t, 'j')
    t.console('test_player add late')
    t.wait(1.0)
    t.mark('menu')
    t.fire('j', use='on')
    t.wait(0.3)
    t.fire('j', use='off')
    t.wait(0.3)
    t.console('test_join late')
    t.wait(0.5)
    t.mark('on')
    t.fire('j', use='on')
    t.wait(0.5)
    t.mark('back')
    t.console('test_player remove late')
    t.wait(0.5)
    t.console('test_player add late')
    t.wait(1.0)
    t.mark('off')
    t.fire('j', use='off')
    t.wait(0.3)
    t.console('test_player remove late')
    t.wait(0.3)
    shown(t, 'player1', 'j', 'menu', within=(0, 0.25))
    t.expect.no_msg('TutorText', to=LATE, after='menu', within=(0, 0.6))
    shown(t, LATE, 'j', 'on', within=(0, 0.4))
    t.expect.no_msg('TutorText', to=LATE, after='back')
    closed(t, 'player1', 'off')


@S.test('he dies in the middle of a message: it stays for the rest of its time, the waiting one follows, both close; '
        'target and closetarget fire only for players in play', players=2, doc=DOC,
        covers=('env_tutor', 'env_tutor.holdtime', 'env_tutor.target', 'env_tutor.closetarget'))
def dies_in_message(t):
    tutor(t, 'one', holdtime='2', closetarget='closed')
    tutor(t, 'two', holdtime='1', target='shown')
    for n in ('shown', 'closed'):
        t.point('info_target', targetname=n)
    t.mark('go')
    t.fire('one', use='on')
    t.fire('two', use='on')
    t.wait(0.5)
    t.damage('player2', 1000)
    t.wait(3.2)
    for who in ('player1', 'player2'):
        shown(t, who, 'one', 'go', within=(0, 0.3))
        shown(t, who, 'two', 'go', within=(1.8, 2.5))
        closed(t, who, 'go', n=0, within=(0, 1.8))
        closed(t, who, 'go', n=2)
    t.expect.used('closed', count=1, activator='player1', after='go')
    t.expect.used('shown', count=1, activator='player1', after='go')
    restart(t)


@S.test('once per player: a dead player who has seen it does not get it again in his next life', players=2, doc=DOC,
        covers=('env_tutor',))
def once(t):
    tutor(t, 'o', spawnflags='0', holdtime='0.3')
    t.damage('player2', 1000)
    t.wait(0.5)
    t.mark('dead')
    t.fire('o', use='on')
    t.wait(0.6)
    restart(t)
    t.mark('alive')
    t.fire('o', use='on')
    t.wait(0.6)
    for who in ('player1', 'player2'):
        shown(t, who, 'o', 'dead')
        closed(t, who, 'dead')
        shown(t, who, 'o', 'alive', n=0)


@S.test('on for everybody without a hold time, while one player dies and changes his loadout and one spectates, over a '
        'round restart: it stays, and Off closes every window', players=3, doc=DOC, covers=('env_tutor', 'env_tutor:8'))
def stays_then_off(t):
    tutor(t, 's')
    t.mark('go')
    t.fire('s', use='on')
    t.wait(0.3)
    t.damage('player2', 1000)
    t.cmd('player3', 'spectate')
    t.wait(1.0)
    t.console('test_join player2 1 2 1 1 1 1 1')
    t.wait(0.5)
    t.console('test_round restart')     # player3 stays a spectator
    t.wait(1.0)
    t.mark('off')
    t.fire('s', use='off')
    t.wait(0.3)
    for who in ALL:
        shown(t, who, 's', 'go')
        closed(t, who, 'go')
        closed(t, who, 'off')
    t.wait(TOGGLE)
    t.cmd('player3', 'spectate')
    restart(t)


@S.test('one after another: turned off while a player is dead, while he spectates, and after he is back: no window '
        'stays open', players=3, doc=DOC, covers=('env_tutor', 'env_tutor:8'))
def one_after_another(t):
    for n in ('d', 'sp', 'b'):
        tutor(t, n)
    t.mark('dead')
    t.fire('d', use='on')
    t.wait(0.2)
    t.damage('player2', 1000)
    t.wait(0.5)
    t.fire('d', use='off')
    t.wait(0.3)
    t.mark('spec')
    t.fire('sp', use='on')
    t.wait(0.2)
    t.cmd('player2', 'spectate')
    t.wait(0.5)
    t.fire('sp', use='off')
    t.wait(0.3)
    t.mark('back')
    t.fire('b', use='on')
    t.wait(TOGGLE)
    t.cmd('player2', 'spectate')
    restart(t)
    t.fire('b', use='off')
    t.wait(0.3)
    for who in ALL:
        for text, mark, end in (('d', 'dead', 0.95), ('sp', 'spec', 0.95), ('b', 'back', 8)):
            shown(t, who, text, mark)
            closed(t, who, mark, within=(0.3, end))


@S.test('the entity is removed (killtarget) while its message shows: every window closes, a dead player\'s and a '
        'spectator\'s too', players=3, doc=DOC, covers=('env_tutor',))
def removed(t):
    tutor(t, 'k')
    t.point('trigger_relay', targetname='rm', killtarget='k')
    t.fire('k', use='on')
    t.wait(0.2)
    t.damage('player2', 1000)
    t.cmd('player3', 'spectate')
    t.wait(0.7)
    t.mark('rm')
    t.fire('rm')
    t.wait(0.3)
    for who in ALL:
        closed(t, who, 'rm', within=(0, 0.25))
    t.wait(TOGGLE)
    t.cmd('player3', 'spectate')
    restart(t)


@S.test('"Activator only": nothing for a dead or spectating activator; a player who dies loses his message and the '
        'waiting one at once, without closetarget', players=2, doc=DOC, covers=('env_tutor:1', 'env_tutor.closetarget'))
def activator_only(t):
    tutor(t, 'own', spawnflags='9', holdtime='5', closetarget='own_closed')
    tutor(t, 'next', spawnflags='9', holdtime='5')
    t.point('info_target', targetname='own_closed')
    t.mark('go')
    t.fire('own', activator='player2', use='on')
    t.fire('next', activator='player2', use='on')
    t.wait(0.5)
    t.mark('die')
    t.damage('player2', 1000)
    t.wait(0.5)
    t.mark('dead')
    t.fire('own', activator='player2', use='on')
    t.wait(0.5)
    t.cmd('player2', 'spectate')
    t.wait(0.5)
    t.fire('own', activator='player2', use='on')
    t.wait(TOGGLE)
    t.cmd('player2', 'spectate')
    restart(t)
    shown(t, 'player2', 'own', 'go', within=(0, 0.3))
    closed(t, 'player2', 'die', within=(0, 0.3))
    t.expect.not_used('own_closed', after='go')
    t.expect.no_msg('TutorText', to='player2', after='die')


@S.test('he dies in the very frame the message is turned off, before or after it, or in the frame it is shown: no window '
        'stays open', players=2, doc=DOC, covers=('env_tutor:1', 'env_tutor:8'))
def dies_at_close(t):
    for flags in ('8', '9'):        # for all players, "Activator only"
        tutor(t, 'm' + flags, spawnflags=flags)
    for n, (flags, order) in enumerate((f, o) for f in '89' for o in ('off_dies', 'dies_off', 'on_dies_off')):
        m, k = 'm' + flags, 'k%d' % n
        if order != 'on_dies_off':
            t.fire(m, activator='player2', use='on')
            t.wait(0.2)
        t.mark(k)
        if order == 'on_dies_off':
            t.fire(m, activator='player2', use='on')
        if order == 'off_dies':
            t.fire(m, activator='player2', use='off')
        t.damage('player2', 1000)
        if order != 'off_dies':
            t.fire(m, activator='player2', use='off')
        t.wait(0.4)
        # never shown, or closed after it was
        closed(t, 'player2', k, n=0 if order == 'on_dies_off' else 1, within=(0, 0.35))
        if order == 'on_dies_off':
            t.expect.no_msg('TutorText', to='player2', after=k, within=(0, 0.35))
        restart(t)


@S.test('"Activator only" without a hold time, and he starts to spectate: the window closes in the same frame', players=2,
        doc=DOC, covers=('env_tutor:1',))
def spectate_closes(t):
    tutor(t, 'own', spawnflags='9')
    t.fire('own', activator='player2', use='on')
    t.wait(0.3)
    t.mark('spec')
    t.cmd('player2', 'spectate')
    t.wait(0.5)
    t.snap('watching', 'player2', 'iuser1')
    t.expect.value('watching', 'player2', 'iuser1', 2.5, tol=1.5)   # any view of a spectator (1 .. 4), not 0
    closed(t, 'player2', 'spec', within=(0, 0.45))
    t.wait(TOGGLE)
    t.cmd('player2', 'spectate')
    restart(t)


@S.test('"Show on player spawn" comes with the spawn that puts him in play, not to a player who waits for the round',
        players=1, doc=DOC, covers=('env_tutor:4',))
def on_spawn(t):
    t.console('test_player add late')
    t.wait(0.5)
    # made now, so the other tests' spawns don't show it
    p = t._abs((0, 0, 50))
    t.console('test_create env_tutor %g %g %g targetname %s spawnflags 4 message spawned holdtime 0.5'
              % (p[0], p[1], p[2], t.name('sp')))
    t.wait(0.2)
    t.mark('wait')
    t.console('test_join late')
    t.wait(1.0)
    t.mark('round')
    restart(t)
    t.expect.no_msg('TutorText', to=LATE, after='wait', within=(0, 0.95))
    shown(t, LATE, 'spawned', 'round')
    closed(t, LATE, 'round')
    t.point('trigger_relay', targetname='rm', killtarget='sp')
    t.fire('rm')
    t.console('test_player remove late')
    t.wait(0.3)


@S.test('Game Master: gets none; becoming one closes what he had', players=2, doc=DOC, covers=('env_tutor',))
def game_master(t):
    t.console('mp_gmmode 1')
    tutor(t, 'g')
    t.fire('g', use='on')
    t.wait(0.3)
    t.mark('gm')
    t.cmd('player1', 'gmon')
    t.wait(0.3)
    t.cmd('player1', 'gm')
    t.wait(0.5)
    t.mark('go')
    t.fire('g', use='off')
    t.wait(0.2)
    t.fire('g', use='on')
    t.wait(0.3)
    t.fire('g', use='off')
    t.wait(0.2)
    closed(t, 'player1', 'gm')
    t.expect.no_msg('TutorText', to='player1', after='gm')
    shown(t, 'player2', 'g', 'go')
    closed(t, 'player2', 'go', n=2)
