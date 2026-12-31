"""Who is typing in the chat (dlls/chat_typing.cpp). A client says "typing 1" when its chat line has text and "typing 0"
when it is emptied, sent or closed; "Typing" tells everybody who is typing, bit n - 1 = player n. (That a client says
nothing for a line that begins with '/', and what it shows, is the client's: cl_dll/vgui2/hud_chat.cpp.)
Its own suite: the last test ends on another map."""

from etest import Suite

SUITE = Suite('chat_typing', 'Chat: who is typing', players=3)
S = SUITE
SECOND_MAP = 'co_carnage'


def typing(t, player, on):
    t.cmd(player, 'typing', '1' if on else '0')


def mark(t, label):
    """a mark in a frame of its own, for `until` (which counts the mark's own frame)"""
    t.wait_frames(2)
    t.mark(label)
    t.wait_frames(2)


def quiet(t):
    """nobody types, and the last message is long enough ago for the next one to go out at once"""
    for player in ('player1', 'player2', 'player3'):
        typing(t, player, False)
    t.wait(0.6)


@S.test('typing 1 and 0: everybody is told once at the start and once at the end; the command is known', players=3)
def start_stop(t):
    quiet(t)
    t.mark('start')
    typing(t, 'player2', True)
    t.wait(1.0)
    t.mark('stop')
    typing(t, 'player2', False)
    t.wait(1.0)
    t.expect.msg_order('Typing', [{'players': 2}, {'players': 0}], to='player1', after='start')
    t.expect.msg_order('Typing', [{'players': 0}], to='player3', after='stop')
    t.expect.no_msg('TextMsg', to='player2', after='start')      # "Unknown command: typing"


@S.test('three players start one after the other: the message is the whole state each time', players=3)
def three(t):
    quiet(t)
    t.mark('go')
    for player in ('player1', 'player2', 'player3'):
        typing(t, player, True)
        t.wait(0.5)
    typing(t, 'player2', False)
    t.wait(0.5)
    t.expect.msg_order('Typing', [{'players': 1}, {'players': 3}, {'players': 7}, {'players': 5}], to='player1',
                       after='go')


@S.test('a sent line ends it, also without a typing 0', players=3)
def sent(t):
    quiet(t)
    t.mark('go')
    typing(t, 'player1', True)
    t.wait(0.6)
    t.mark('say')
    t.cmd('player1', 'say', 'hello there')
    t.wait(0.6)
    t.expect.msg_order('Typing', [{'players': 1}, {'players': 0}], to='player2', after='go')
    t.expect.msg('SayText', to='player2', after='say', min=1, fields={'sender': 1, 'body': 'hello there'})


@S.test('no key for 8 seconds: it ends by itself, not before; a typing 1 in between starts the 8 seconds again',
        players=3)
def timeout(t):
    quiet(t)
    t.mark('go')
    typing(t, 'player1', True)
    t.wait(5.0)
    typing(t, 'player1', True)
    t.wait(7.5)
    mark(t, 'before')
    t.wait(1.5)
    t.expect.msg_order('Typing', [{'players': 1}], to='player2', after='go', until='before')
    t.expect.msg_order('Typing', [{'players': 0}], to='player2', after='before')


@S.test('the player leaves while typing: it ends; a new player in his slot does not type', players=3)
def leaves(t):
    quiet(t)
    t.console('test_player add leaver')
    t.wait(1.0)
    t.mark('go')
    t.console('test_cmd leaver typing 1')
    t.wait(0.6)
    t.mark('left')
    t.console('test_player remove leaver')
    t.wait(0.6)
    t.console('test_player add next')
    t.wait(1.0)
    t.console('test_player remove next')
    t.expect.msg('Typing', to='player1', after='go', min=1, fields={'players': 8})
    t.expect.msg('Typing', to='player1', after='left', min=1, fields={'players': 0})
    t.expect.msg('Typing', after='left', min=0, max=0, fields={'players': 8})


@S.test('a late joiner is told who types, and also when nobody does (the client then knows the server has it)',
        players=3)
def late(t):
    quiet(t)
    t.mark('none')
    t.console('test_player add early')
    t.wait(1.0)
    t.console('test_player remove early')
    t.wait(0.3)
    mark(t, 'some')
    typing(t, 'player1', True)
    typing(t, 'player3', True)
    t.wait(0.5)
    t.mark('join')
    t.console('test_player add late')
    t.wait(1.0)
    t.console('test_player remove late')
    t.expect.msg_order('Typing', [{'players': 0}], after='none', until='some')
    t.expect.msg_order('Typing', [{'players': 5}], after='join')


@S.test('a client that joins between a change and its message has what the others have when the change is taken back',
        players=3)
def late_between(t):
    quiet(t)
    typing(t, 'player1', True)          # the message goes out now, the next one 0.25 s later
    t.wait_frames(2)
    typing(t, 'player2', True)
    t.mark('join')
    t.console('test_player add between')
    t.wait_frames(3)
    typing(t, 'player2', False)
    t.wait(1.0)
    t.console('test_player remove between')
    t.expect.msg_order('Typing', [{'players': 1}], after='join')


@S.test('commands sent in a loop: at most four messages a second, and the last one is right', players=3)
def spam(t):
    quiet(t)
    t.mark('go')
    for i in range(1, 126):             # 2.5 seconds: every combination of the three players in turn
        for n, player in enumerate(('player1', 'player2', 'player3')):
            typing(t, player, i >> n & 1)
        t.wait(0.02)
    quiet(t)
    t.mark('last')
    typing(t, 'player3', True)
    t.wait(0.6)
    t.expect.msg('Typing', to='player1', after='go', within=(0, 2.0), min=6, max=9)
    t.expect.msg_order('Typing', [{'players': 4}], to='player1', after='last')


@S.test('fullupdate (a demo recording starts): the state again', players=3)
def fullupdate(t):
    quiet(t)
    typing(t, 'player3', True)
    t.wait(0.7)
    t.mark('go')
    t.cmd('player1', 'fullupdate')
    t.wait(0.5)
    t.expect.msg_order('Typing', [{'players': 4}], to='player1', after='go')


@S.test('a dead player and a spectator type too', players=3)
def dead_and_spectator(t):
    quiet(t)
    t.damage('player2', 5000)
    t.cmd('player3', 'spectate')
    t.wait(0.7)
    t.snap('state', 'player2', 'deadflag')
    t.snap('state', 'player3', 'iuser1')
    t.mark('go')
    typing(t, 'player2', True)
    typing(t, 'player3', True)
    t.wait(0.5)
    mark(t, 'stop')
    typing(t, 'player2', False)
    typing(t, 'player3', False)
    t.wait(0.6)
    t.expect.value('state', 'player2', 'deadflag', 0, op='>')
    t.expect.value('state', 'player3', 'iuser1', 0, op='>')
    t.expect.msg('Typing', to='player1', after='go', until='stop', min=1, fields={'players': 6})
    t.expect.msg('Typing', to='player1', after='stop', min=1, fields={'players': 0})
    t.cmd('player3', 'spectate')


@S.test('a new round changes nothing: the chat stays open', players=3)
def new_round(t):
    quiet(t)
    typing(t, 'player1', True)
    t.wait(0.6)
    t.mark('round')
    t.console('test_round restart')
    t.wait(2.0)
    mark(t, 'stop')
    typing(t, 'player1', False)
    t.wait(0.6)
    t.expect.msg('Typing', to='player2', after='round', until='stop', min=0, max=0, fields={'players': 0})
    t.expect.msg_order('Typing', [{'players': 0}], to='player2', after='stop')


@S.test('typing counts as activity: it takes the AFK sign off', players=3)
def afk(t):
    quiet(t)
    t.console('mp_afk_time 2')
    t.wait(3.5)
    t.mark('go')
    typing(t, 'player1', True)
    t.wait(0.5)
    mark(t, 'off')
    t.console('mp_afk_time 0')
    t.expect.msg('PlayerAfk', after='go', until='off', count=1, fields={'client': 1, 'on': 0})


@S.test('another map starts with nobody typing', players=3)
def map_change(t):
    quiet(t)
    typing(t, 'player1', True)
    t.wait(0.5)
    t.mark('change')
    t.console('changelevel %s' % SECOND_MAP)
    t.wait_frames(20)
    t.mark('new')
    t.console('test_player add ct1')
    t.wait(1.0)
    mark(t, 'type')
    t.cmd('player1', 'typing', '1')     # at once: the last map's clock no longer counts
    t.wait(0.2)
    t.expect.msg('Typing', to='player1', after='new', until='type', min=1, fields={'players': 0})
    t.expect.msg('Typing', to='player1', after='change', until='type', min=0, max=0, fields={'players': 1})
    t.expect.msg_order('Typing', [{'players': 1}], to='player1', after='type')
