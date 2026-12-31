"""AmmoPickup, the message behind the ammo number that shows when a player picks ammo up (player.cpp GiveAmmo, ammo.cpp
MsgFunc_AmmoPickup): the ammo as a byte, the amount as a short. As a byte it showed 600 as 88. One ammo_reserve crate gives
every kind of ammo the amount the map's Limitator sets; the test player holds none of these weapons, so he gets it whole.
Its own suite: the limits are the map's."""

from etest import Suite

SUITE = Suite('ammo_pickup', 'AmmoPickup: the amount the client is told is the amount that was picked up', players=1)
S = SUITE
AMMO = (('k444m', 'weap2', 1), ('canonm', 'weap3', 255), ('pm66m', 'weap4', 256), ('federalm', 'weap6', 600),
        ('spam', 'weap7', 900))


@S.test('1, 255, 256, 600 and 900 rounds (the most a player carries) from an ammo_reserve crate: each arrives in one '
        'message with its whole amount', players=1, covers=('ammo_reserve', 'Limitator'))
def amounts(t):
    t.point('Limitator', at=(-200, -200, 0), weap1='10', weap5='10', **{w: str(n) for _, w, n in AMMO},
            weap8='2', weap9='3', weap10='4', weap11='5')
    fields = ['ammo:' + a for a, _, _ in AMMO]
    t.snap('before', 'player1', *fields)
    t.point('ammo_reserve', targetname='crate', at=(0, 120, 0))
    t.mark('go')
    t.teleport('player1', (0, 120, 0))
    t.wait(0.5)
    t.snap('after', 'player1', *fields)
    for a, _, n in AMMO:
        t.expect.value('before', 'player1', 'ammo:' + a, 0)
        t.expect.value('after', 'player1', 'ammo:' + a, n)
        t.expect.msg('AmmoPickup', to='player1', count=1, after='go', fields={'amount': n})


@S.test('nothing is sent for ammo the player has no room for, the rest up to 900 with what was added', players=1,
        covers=('ammo_reserve',))
def full(t):
    t.point('ammo_reserve', targetname='crate', at=(0, 120, 0))
    t.mark('go')
    t.teleport('player1', (0, 120, 0))
    t.wait(0.5)
    t.snap('after', 'player1', 'ammo:federalm', 'ammo:spam')
    t.expect.value('after', 'player1', 'ammo:federalm', 900)
    t.expect.value('after', 'player1', 'ammo:spam', 900)
    t.expect.msg('AmmoPickup', to='player1', count=1, after='go', fields={'amount': 300})
    t.expect.msg('AmmoPickup', to='player1', count=0, after='go', fields={'amount': 900})
    t.expect.msg('AmmoPickup', to='player1', count=0, after='go', fields={'amount': 0})
