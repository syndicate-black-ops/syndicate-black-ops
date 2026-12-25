"""Shared clicks on world screens (docs/WORLD_SCREENS.md, "Everybody sees the same screen"; vgui_screen_click, the
"WScreen" CLICK and RESET): a click goes to every player with the player's number and the click's, in the order the
server got them; what a player who joins later gets; a refused click; the limits; a new round. The players' side (own
clicks before the server's answer): tests/worldscreen_clicks. The game's client is not here: a test sends the commands
the client would."""

from etest import Suite

SUITE = Suite('screen_clicks', 'vgui_screen: clicks shown to every player (server side)', players=16)
S = SUITE
SUITE.server_args = ('+developer', '1')    # console notes
DOC = 'WORLD_SCREENS.md#everybody-sees-the-same-screen'
DEFINE, STATE, CONTROL, CLICK, RESET = 0, 1, 2, 4, 5
F_ACTIVE, F_NOINPUT = 1, 8
C_TEXT, C_ENABLED, C_VISIBLE, C_ANIM = 0, 1, 2, 3
BURST, RATE = 14, 5         # vgui_screen_shared.h: WSCREEN_CLICK_BURST_SERVER, WSCREEN_CLICK_RATE
SCREEN = {'ent': 'index:scr'}


def _layout(buttons):
    out = ['"et.res"', '{', '"WorldScreen" { "ControlName" "EditablePanel" "wide" "256" "tall" "128" }',
           '"Display" { "ControlName" "Label" "fieldName" "Display" "labelText" "" }']
    for section, command, field in buttons:
        out.append('"%s" { "ControlName" "Button" %s "labelText" "x" "command" "%s" }' % (
            section, '"fieldName" "%s"' % field if field else '', command))
    return '\n'.join(out + ['}', '']).encode()


SUITE.add_file('ui/scripts/screens/et_pad.res', _layout([
    ('Key1', 'anim:key1', 'Key1'), ('Key2', 'anim:key2', 'Key2'), ('Enter', 'anim:done, door', 'Enter'),
    ('Lamp', 'light', 'Lamp'), ('Section', 'anim:named', 'Named'), ('Unnamed', 'anim:unnamed', None),
    ('Two', 'door,light', 'Two'), ('Bad Name', 'anim:bad', 'Bad Name')]))
SUITE.add_file('ui/scripts/screens/et_nobuttons.res', _layout([]))


def screen(t, name='scr', at=(0, 100, 40), **kv):
    """a screen in front of a player at the room's middle"""
    kv.setdefault('panelname', 'et_pad')
    t.point('vgui_screen', targetname=name, at=at, angles='0 270 0', width='64', height='32', **kv)


def stand(t, players, y=0):
    for i, p in enumerate(players):
        t.flags(p, '+FL_NOTARGET')
        t.teleport(p, (-60 + 40 * i, y, 0), yaw=90)
    t.wait(0.5)


def click(t, player, button, number, name='scr'):
    t.cmd(player, 'vgui_screen_click', 'index:' + t.name(name), button, number)


def clicks(*rows):
    return [dict(player=p, number=n, button=b) for p, b, n in rows]


@S.test('sixteen players click five times a second for 30 seconds: every click goes to everybody, and what is sent in '
        'one frame stays far under what Valve\'s engine takes (4000 bytes)', players=16, doc=DOC)
def crowd(t):
    screen(t)
    players = ['player%d' % (i + 1) for i in range(16)]
    for i, p in enumerate(players):
        t.flags(p, '+FL_NOTARGET')
        t.teleport(p, (-140 + 40 * (i % 8), -48 * (i // 8), 0), yaw=90)
    t.wait(1.0)
    t.mark('go')
    n = 0
    for second in range(30):
        for part in range(5):
            n += 1
            for p in players:
                click(t, p, 'Key%d' % (1 + n % 2), n)
            t.wait(0.21)
    t.wait(0.5)
    t.mark('end')
    t.expect.msg('WScreen', count=16 * n, after='go', until='end', fields=dict(SCREEN, op=CLICK))
    t.expect.msg('WScreen', count=0, after='go', until='end', fields=dict(SCREEN, op=RESET))
    t.expect.msg_bytes('WScreen', 800, after='go', until='end')


@S.test('two players click: every click goes to everybody with the player and the number, in the order the server got '
        'them; a button without an animation too; the buttons\' commands fire the map\'s targets as before', players=2,
        doc=DOC, covers=('vgui_screen',))
def shared(t):
    screen(t, names=('~door', '~light'), **{'~door': 'opened', '~light': 'lit'})
    t.point('info_target', targetname='opened')
    t.point('info_target', targetname='lit')
    stand(t, ('player1', 'player2'))
    t.mark('go')
    click(t, 'player1', 'Key1', 1)
    click(t, 'player2', 'Key2', 200)
    click(t, 'player1', 'Key1', 2)
    click(t, 'player1', 'Enter', 3)
    t.cmd('player1', 'vgui_screen_command', 'index:' + t.name('scr'), 'door')
    click(t, 'player2', 'Lamp', 201)
    t.cmd('player2', 'vgui_screen_command', 'index:' + t.name('scr'), 'light')
    t.wait(0.5)
    t.mark('end')
    for p in ('player1', 'player2'):
        t.expect.msg_order('WScreen', clicks((1, 'Key1', 1), (2, 'Key2', 200), (1, 'Key1', 2), (1, 'Enter', 3), (2, 'Lamp', 201)),
                           where=dict(SCREEN, op=CLICK), to=p, after='go', until='end')
    t.expect.no_msg('WScreen', to='player1', after='end')
    t.expect.fired('opened', activator='player1', count=1, after='go')
    t.expect.fired('lit', activator='player2', count=1, after='go')
    t.expect.msg('WScreen', count=0, after='go', fields=dict(SCREEN, op=RESET))


@S.test('a button has the name of its "fieldName", without one its section\'s; names are found in any case and sent as '
        'the layout has them; a button whose name is not plain: console note, not known', players=1, doc=DOC,
        covers=('vgui_screen.panelname',))
def names(t):
    screen(t)
    stand(t, ('player1',))
    t.mark('go')
    click(t, 'player1', 'named', 1)
    click(t, 'player1', 'Unnamed', 2)
    click(t, 'player1', 'Section', 3)
    t.wait(0.5)
    t.expect.msg_order('WScreen', clicks((1, 'Named', 1), (1, 'Unnamed', 2)), where=dict(SCREEN, op=CLICK, player=1),
                       after='go')
    t.expect.console('the button "Bad Name" of et_pad has no plain name')


@S.test('the DEFINE says whether the clicks are shared: 1 for a layout with buttons; 0 for one without, for a layout the '
        'server does not have (console note), Input Disabled and a movie; a click on those does nothing', players=1,
        doc=DOC, covers=('vgui_screen:2', 'vgui_screen.panelname', 'vgui_screen.moviefilename'))
def define(t):
    kinds = {'scr': {}, 'none': {'panelname': 'et_nobuttons'}, 'missing': {'panelname': 'et_missing'},
             'display': {'spawnflags': '2'}, 'movie': {'moviefilename': 'sbo_sample.ogv'}}
    for name, kv in kinds.items():
        screen(t, name, **kv)
    stand(t, ('player1',))
    t.mark('fu')
    t.cmd('player1', 'fullupdate')
    t.wait(1.5)
    t.mark('go')
    for i, name in enumerate(kinds):
        if name != 'scr':
            click(t, 'player1', 'Key1', i, name)
    t.wait(0.5)
    for name in kinds:
        t.expect.msg('WScreen', to='player1', count=1, after='fu', until='go',
                     fields={'op': DEFINE, 'ent': 'index:' + name, 'clicks': 1 if name == 'scr' else 0})
    t.expect.no_msg('WScreen', after='go')
    t.expect.console('the server has no ui/scripts/screens/et_missing.res')


@S.test('a refused click (too far away, dead, spectating, a screen that is off, a button the layout does not have) goes '
        'to nobody; the player gets the screen again: DEFINE, RESET with the number of that click, what is kept',
        players=5, doc=DOC, covers=('vgui_screen:1',))
def refused(t):
    screen(t)
    screen(t, 'off', at=(0, 140, 40), spawnflags='1')
    stand(t, ('player1', 'player2', 'player3', 'player4', 'player5'))
    click(t, 'player1', 'Key1', 1)
    t.teleport('player2', (0, -220, 0), yaw=90)
    t.damage('player3', 5000)
    t.cmd('player4', 'spectate')
    t.wait(1.0)
    t.mark('go')
    click(t, 'player2', 'Key2', 20)
    click(t, 'player3', 'Key2', 30)
    click(t, 'player4', 'Key2', 40)
    click(t, 'player5', 'Key2', 50, 'off')
    click(t, 'player1', 'Nothing', 10)
    t.wait(1.0)
    t.mark('end')
    t.wait(1.0)
    t.cmd('player4', 'spectate')        # back in the game for the tests after this one (3 seconds after the first)
    t.console('test_round restart')
    t.wait(3)
    t.expect.msg('WScreen', count=0, after='go', until='end', fields={'op': CLICK, 'button': 'Key2'})
    for p, n in ((1, 10), (2, 20), (3, 30), (4, 40)):
        t.expect.msg_order('WScreen', [dict(op=DEFINE), dict(op=RESET, number=n), dict(op=CLICK, player=0, button='Key1')],
                           where=SCREEN, to='player%d' % p, after='go', until='end')
    t.expect.msg_order('WScreen', [dict(op=DEFINE), dict(op=RESET, number=50)], where={'ent': 'index:off'}, to='player5',
                       after='go', until='end')
    t.expect.msg('WScreen', to='player5', count=0, after='go', until='end', fields=SCREEN)


@S.test('a fullupdate right after a refused click: the screens are sent once, with the RESET', players=1, doc=DOC)
def refused_fullupdate(t):
    screen(t)
    stand(t, ('player1',))
    t.wait(1.0)
    t.mark('go')
    click(t, 'player1', 'Nothing', 77)
    t.cmd('player1', 'fullupdate')
    t.wait(1.5)
    t.expect.msg_order('WScreen', [dict(op=DEFINE), dict(op=RESET, number=77)], where=SCREEN, to='player1', after='go')


@S.test('a command that is not what the client sends does nothing: arguments missing or too many, a number that is not 1 '
        'to 255, a name that is not plain, no screen\'s entity', players=1, doc=DOC)
def bad_commands(t):
    screen(t)
    t.point('info_target', targetname='pt')
    stand(t, ('player1',))
    t.wait(1.0)
    t.mark('go')
    scr = 'index:' + t.name('scr')
    for args in ((), (scr,), (scr, 'Key1'), (scr, 'Key1', 1, 1), (scr, 'Key1', 0), (scr, 'Key1', 256), (scr, 'Key1', -1),
                 (scr, 'Key1', 'x'), (scr, 'Key 1', 1), (scr, 'K' * 32, 1), (scr, '%s%n', 1), ('index:' + t.name('pt'), 'Key1', 1),
                 (0, 'Key1', 1), (1, 'Key1', 1), (-5, 'Key1', 1), (99999, 'Key1', 1), ('x', 'Key1', 1)):
        t.cmd('player1', 'vgui_screen_click', *args)
    t.wait(1.0)
    t.expect.no_msg('WScreen', after='go')


@S.test('1000 clicks in one frame: %d go to everybody, the others are refused with one new start of the screen; a second '
        'later %d more' % (BURST, RATE), players=2, doc=DOC)
def flood(t):
    screen(t)
    stand(t, ('player1', 'player2'))
    t.wait(1.0)
    t.mark('go')
    for i in range(1000):
        click(t, 'player1', 'Key%d' % (1 + i % 2), 1 + i % 255)
    t.wait(1.0)
    t.mark('more')
    for i in range(20):
        click(t, 'player1', 'Key1', 1 + i)
    t.wait(1.0)
    t.mark('end')
    t.expect.msg('WScreen', count=BURST, after='go', within=(0, 0.05), fields=dict(SCREEN, op=CLICK, player=1))
    t.expect.msg('WScreen', to='player1', count=1, after='go', within=(0, 0.9), fields=dict(SCREEN, op=RESET))
    t.expect.msg('WScreen', to='player2', count=0, after='go', until='end', fields=dict(SCREEN, op=RESET))
    t.expect.msg('WScreen', min=RATE, max=RATE + 1, after='more', within=(0, 0.05), fields=dict(SCREEN, op=CLICK, player=1))
    t.expect.msg_bytes('WScreen', 800, to='player1', after='go', until='end')


@S.test('clicks and the map\'s changes keep their order for a player who joins later: each button, control state and '
        'state group once, at the place of its last change, with the time since then', players=2, doc=DOC,
        covers=('vgui_control_proxy.mode=5', 'vgui_control_proxy.mode=0'))
def late_join(t):
    screen(t)
    t.point('vgui_control_proxy', targetname='text', screen='scr', controlname='Display', text='code')
    t.point('vgui_control_proxy', targetname='anim', screen='scr', controlname='Grp', mode='5', text='open')
    t.point('vgui_control_proxy', targetname='shot', screen='scr', mode='5', text='clear')
    stand(t, ('player1', 'player2'))
    t.fire('shot')                      # before any click: not kept
    click(t, 'player1', 'Key1', 1)
    t.fire('text')
    click(t, 'player2', 'Key2', 1)
    t.fire('anim')
    t.wait(2.0)
    click(t, 'player1', 'Lamp', 2)      # no animation: not kept
    t.fire('shot')                      # after a click: kept at its place
    click(t, 'player1', 'Key1', 3)
    t.fire('text')
    t.wait(1.0)
    t.mark('fu')
    t.cmd('player2', 'fullupdate')
    t.wait(1.5)
    t.expect.msg_order('WScreen', [
        dict(op=DEFINE), dict(op=CLICK, player=0, number=0, button='Key2', age={'range': (34, 40)}),
        dict(op=CONTROL, cop=C_ANIM, control='Grp', value='open', age={'range': (34, 40)}),
        dict(op=CONTROL, cop=C_ANIM, control='', value='clear', age={'range': (14, 20)}),
        dict(op=CLICK, player=0, number=0, button='Key1', age={'range': (14, 20)}),
        dict(op=CONTROL, cop=C_TEXT, control='Display', value='code')], where=SCREEN, to='player2', after='fu')


@S.test('a new round: every player\'s screen starts again without the clicks; what the map set stays; a screen nobody '
        'clicked on is not sent again', players=2, doc=DOC)
def new_round(t):
    screen(t)
    screen(t, 'calm', at=(0, 140, 40))
    t.point('vgui_control_proxy', targetname='text', screen='scr', controlname='Display', text='code')
    t.point('vgui_control_proxy', targetname='shot', screen='scr', mode='5', text='clear')
    t.point('vgui_control_proxy', targetname='calmtext', screen='calm', controlname='Display', text='calm')
    stand(t, ('player1', 'player2'))
    click(t, 'player1', 'Key1', 9)
    t.fire('text')
    t.fire('shot')
    t.fire('calmtext')
    t.wait(1.0)
    t.mark('round')
    t.console('test_round restart')
    t.wait(3)
    t.mark('fu')
    t.cmd('player1', 'fullupdate')
    t.wait(1.5)
    text = dict(op=CONTROL, cop=C_TEXT, control='Display', value='code')
    t.expect.msg_order('WScreen', [dict(op=DEFINE), dict(op=RESET, number=9), text], where=SCREEN, to='player1',
                       after='round', until='fu')
    t.expect.msg('WScreen', to='player2', count=1, after='round', until='fu', fields=dict(SCREEN, op=RESET))
    t.expect.msg('WScreen', to='player2', count=0, after='round', until='fu', fields=dict(SCREEN, op=CLICK))
    t.expect.msg('WScreen', count=0, after='round', until='fu', fields={'ent': 'index:calm', 'op': RESET})
    t.expect.msg_order('WScreen', [dict(op=DEFINE), text], where=SCREEN, to='player1', after='fu')


@S.test('more than 512 changes on one screen: the oldest are not kept (console note once), the others are sent to a '
        'player who joins later in rounds of at most 800 bytes', players=1, doc=DOC)
def kept_limit(t):
    screen(t)
    t.point('vgui_control_proxy', targetname='p', screen='scr', controlname='c', text='t')
    t.wait(0.2)
    for i in range(520):
        t.kv('p', 'controlname', 'c%d' % i)
        t.fire('p')
        if i % 50 == 49:
            t.wait(0.1)     # what goes to everybody in one frame has to fit into the engine's 4000 bytes
    t.wait(0.5)
    t.mark('fu')
    t.cmd('player1', 'fullupdate')
    t.wait(4.0)
    t.expect.msg('WScreen', to='player1', count=512, after='fu', fields=dict(SCREEN, op=CONTROL))
    t.expect.msg('WScreen', to='player1', count=0, after='fu', fields=dict(SCREEN, op=CONTROL, control='c7'))
    t.expect.msg('WScreen', to='player1', count=1, after='fu', fields=dict(SCREEN, op=CONTROL, control='c8'))
    t.expect.msg_bytes('WScreen', 800, to='player1', after='fu')
    t.expect.console('more than 512 changes, the oldest are not kept')


@S.test('a button with two commands ("door,light") fires both targets; a thousand commands in one frame fire no more '
        'than 8', players=1, doc=DOC, covers=('vgui_screen',))
def two_commands(t):
    screen(t, names=('~door', '~light'), **{'~door': 'opened', '~light': 'lit'})
    t.point('info_target', targetname='opened')
    t.point('info_target', targetname='lit')
    stand(t, ('player1',))
    t.wait(1.0)
    scr = 'index:' + t.name('scr')
    t.mark('go')
    t.cmd('player1', 'vgui_screen_command', scr, 'door')
    t.cmd('player1', 'vgui_screen_command', scr, 'light')
    t.wait(2.0)
    t.mark('flood')
    for i in range(1000):
        t.cmd('player1', 'vgui_screen_command', scr, 'door')
    t.wait(0.5)
    t.expect.fired('opened', activator='player1', count=1, after='go', within=(0, 1.5))
    t.expect.fired('lit', activator='player1', count=1, after='go', within=(0, 1.5))
    t.expect.fired('opened', count=8, after='flood')
