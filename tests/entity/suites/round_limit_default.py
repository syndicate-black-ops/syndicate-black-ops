"""max_round without nbmaxround (maxround.cpp): the limit is 5, the default in the FGD, on every load of the map. The limit
is a global of the game, so a map must not get the one of the map before it: the server's first map (1.38: 0, the first
lost round failed the mission), the map after one with 3 (1.38: 3; here a max_round made on the suite's own map before
it is loaded again: the global knows no maps), and once more. The scoreboard's round line (SboModeInfo: type 1, the
round, the round limit) tells it.

The test changes the map; nothing else is in this suite."""

from etest import Suite

SUITE = Suite('round_limit_default', 'max_round without nbmaxround: 5 rounds on every load, not the last map\'s limit')
S = SUITE
MAP = SUITE.map_prefix + 'et_' + SUITE.name


def next_map(t):
    """The suite's map again, as a map change; the test player is dropped (fake clients are) and added again."""
    t.console('changelevel ' + MAP)
    t.duration += 20            # a map load is slow on a busy machine (the server's time limit)
    t.wait_frames(20)
    t.console('test_player add et1')
    t.wait_frames(2)
    t.console('test_join player1')
    t.wait(0.5)


def limit(t, label, rounds):
    """The round limit the scoreboard of a client gets now."""
    t.mark(label)
    t.cmd('player1', 'fullupdate')
    t.wait(1.1)                 # a client gets one fullupdate a second
    t.mark(label + '_end')      # not a time in seconds: each load's clock starts again
    t.expect.msg('SboModeInfo', to='player1', count=1, after=label, until=label + '_end',
                 fields={'type': 1, 'value2': rounds})


@S.test('max_round without nbmaxround: 5 rounds on the server\'s first map (8 with mp_easymode 1), after a map with 3, '
        'and on the next load', players=1, covers=('max_round', 'max_round.nbmaxround'))
def every_load(t):
    t.point('max_round')
    t.wait(0.2)
    limit(t, 'first_easy', 8)               # mp_easymode 1, the default: 1.5 times, rounded up
    t.console('mp_easymode 0')
    t.wait(0.2)
    limit(t, 'first', 5)

    t.console('test_create max_round 0 0 0 0 nbmaxround 3')
    t.wait(0.2)
    limit(t, 'own', 3)
    next_map(t)
    limit(t, 'after_three', 5)
    next_map(t)
    limit(t, 'again', 5)
