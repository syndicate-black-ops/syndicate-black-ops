"""trigger_objective flag 4 "Stay hidden until triggered" (docs/OBJECTIVES.md "Groups"): a part that doesn't show with its
group, only on its own first trigger. The group's number counts the parts that show, its completion all of them. Its own
suite: a map holds at most 32 objectives. The round reset of such a part is in objectives_round."""

from etest import Suite

SUITE = Suite('objectives_hidden', 'trigger_objective: Stay hidden until triggered (flag 4)', players=1,
              requires=('Objective_SendQueued',))
S = SUITE
DOC = 'OBJECTIVES.md#trigger_objective-point-entity'
HIDDEN, ACTIVE, COMPLETED = 0, 1, 2
HIDDEN_PART = '4'


def obj(t, name, text, **kv):
    t.point('trigger_objective', targetname=name, message=text, **kv)


@S.test('flag 4 Stay hidden until triggered: a trigger on the group shows it with its part without the flag, not the flagged '
        'one, and counts only the shown one (0/1); at 1/1 the group stays open; the flagged part shows on its own first trigger '
        'with its own notice (1/2), and when it is done the group is (2/2). A group whose parts have no flag shows both', players=1, doc=DOC,
        covers=('trigger_objective', 'trigger_objective:4', 'trigger_objective.partof'))
def hidden_part(t):
    obj(t, 'g', 'T01 open the gate', target='gate')
    obj(t, 'p1', 'T01 find the panel', partof='g', order='1')
    obj(t, 'p2', 'T01 find the fuse', partof='g', order='2', spawnflags=HIDDEN_PART)
    t.point('info_target', targetname='gate')
    obj(t, 'k', 'T01 plain group')
    obj(t, 'k1', 'T01 plain one', partof='k')
    obj(t, 'k2', 'T01 plain two', partof='k')
    t.wait(0.3)
    t.mark('show')
    t.fire('g', activator='player1')
    t.fire('k', activator='player1')
    t.wait(0.2)
    t.mark('p1done')
    t.fire('p1', activator='player1')
    t.wait(0.2)
    t.mark('late')
    t.cmd('player1', 'fullupdate')
    t.wait(1.5)
    t.mark('found')
    t.fire('p2', activator='player1')
    t.wait(0.2)
    t.mark('late2')
    t.cmd('player1', 'fullupdate')
    t.wait(1.5)
    t.mark('p2done')
    t.fire('p2', activator='player1')
    t.wait(0.3)
    gate, panel, fuse = 'T01 open the gate', 'T01 find the panel', 'T01 find the fuse'
    # the group's trigger
    t.expect.msg('Objective', count=1, after='show', within=(0, 0.15),
                 fields={'text': gate, 'state': ACTIVE, 'new': True, 'count': 0, 'target': 1, 'parent': -1})
    t.expect.msg('Objective', count=1, after='show', within=(0, 0.15),
                 fields={'text': panel, 'state': ACTIVE, 'new': False})
    t.expect.msg('Objective', count=1, after='show', within=(0, 0.15),
                 fields={'text': 'T01 plain group', 'state': ACTIVE, 'new': True, 'count': 0, 'target': 2})
    for text in ('T01 plain one', 'T01 plain two'):
        t.expect.msg('Objective', count=1, after='show', within=(0, 0.15),
                     fields={'text': text, 'state': ACTIVE, 'new': False})
    # the shown part done: 1/1 and still open; nothing about the hidden one, also for a client that gets the list now
    t.expect.msg('Objective', count=1, after='p1done', within=(0, 0.15),
                 fields={'text': gate, 'state': ACTIVE, 'count': 1, 'target': 1, 'counted': True, 'done': False})
    t.expect.msg('Objective', count=1, after='late', within=(0, 1.4), to='player1',
                 fields={'text': gate, 'state': ACTIVE, 'count': 1, 'target': 1})
    t.expect.msg('Objective', count=1, after='late', within=(0, 1.4), to='player1',
                 fields={'text': panel, 'state': COMPLETED})
    t.expect.msg('Objective', count=0, after='show', within=(0, 1.9), fields={'text': fuse})
    # its own trigger: shown under the group, with its notice; the group is sent again, now 1/2
    t.expect.msg('Objective', count=1, after='found', within=(0, 0.15),
                 fields={'text': fuse, 'state': ACTIVE, 'new': True, 'silent': False, 'order': 2})
    t.expect.msg('Objective', count=0, after='show', fields={'text': fuse, 'parent': -1})
    t.expect.msg('Objective', count=1, after='found', within=(0, 0.15),
                 fields={'text': gate, 'state': ACTIVE, 'new': False, 'done': False, 'count': 1, 'target': 2})
    t.expect.msg('Objective', count=1, after='late2', within=(0, 1.4), to='player1',
                 fields={'text': gate, 'state': ACTIVE, 'count': 1, 'target': 2})
    t.expect.msg('Objective', count=1, after='late2', within=(0, 1.4), to='player1',
                 fields={'text': fuse, 'state': ACTIVE, 'new': False})
    t.expect.not_used('gate', after='show', within=(0, 3.6))
    # completed: so is the group
    t.expect.msg('Objective', count=1, after='p2done', within=(0, 0.15), fields={'text': fuse, 'state': COMPLETED, 'done': True})
    t.expect.msg('Objective', count=1, after='p2done', within=(0, 0.15),
                 fields={'text': gate, 'state': COMPLETED, 'done': True, 'count': 2, 'target': 2})
    t.expect.used('gate', caller='g', activator='player1', count=1, after='p2done', within=(0, 0.15))


@S.test('flag 4: a flagged part triggered while its group is hidden shows the group (one notice, the group\'s) and the '
        'part without the flag (0/2); the other flagged part stays hidden and uncounted. With a counter it counts that trigger (1/3)',
        players=1, doc=DOC, covers=('trigger_objective', 'trigger_objective:4', 'trigger_objective.count'))
def hidden_part_first(t):
    obj(t, 'g', 'T02 start the engine')
    obj(t, 'p1', 'T02 fill the tank', partof='g')
    obj(t, 'p2', 'T02 collect 3 plugs', partof='g', count='3', spawnflags=HIDDEN_PART)
    obj(t, 'p3', 'T02 turn the key', partof='g', spawnflags=HIDDEN_PART)
    t.wait(0.3)
    t.mark('show')
    t.fire('p2', activator='player1')
    t.wait(0.3)
    t.expect.msg('Objective', count=1, after='show', within=(0, 0.2),
                 fields={'text': 'T02 start the engine', 'state': ACTIVE, 'new': True, 'count': 0, 'target': 2})
    t.expect.msg('Objective', count=1, after='show', within=(0, 0.2),
                 fields={'text': 'T02 collect 3 plugs', 'state': ACTIVE, 'new': False, 'count': 1, 'target': 3})
    t.expect.msg('Objective', count=1, after='show', within=(0, 0.2),
                 fields={'text': 'T02 fill the tank', 'state': ACTIVE, 'new': False})
    t.expect.msg('Objective', count=0, after='show', fields={'text': 'T02 turn the key'})


@S.test('flag 4: a group active at map start has its part without the flag active too, the flagged one hidden until its '
        'own trigger: 0/1, then 0/2', players=1, doc=DOC, covers=('trigger_objective', 'trigger_objective:4', 'trigger_objective.state=1'))
def hidden_part_at_start(t):
    obj(t, 'g', 'T03 leave the base', state='1')
    obj(t, 'p1', 'T03 get the pass', partof='g')
    obj(t, 'p2', 'T03 warn the others', partof='g', spawnflags=HIDDEN_PART)
    t.wait(0.3)
    t.mark('late')
    t.cmd('player1', 'fullupdate')
    t.wait(1.5)
    t.mark('go')
    t.fire('p2', activator='player1')
    t.wait(0.2)
    t.expect.msg('Objective', count=1, after='late', within=(0, 1.4), to='player1',
                 fields={'text': 'T03 leave the base', 'state': ACTIVE, 'count': 0, 'target': 1})
    t.expect.msg('Objective', count=1, after='late', within=(0, 1.4), to='player1',
                 fields={'text': 'T03 get the pass', 'state': ACTIVE})
    t.expect.msg('Objective', count=0, after='late', within=(0, 1.4), fields={'text': 'T03 warn the others'})
    t.expect.msg('Objective', count=1, after='go', within=(0, 0.15),
                 fields={'text': 'T03 warn the others', 'state': ACTIVE, 'new': True})
    t.expect.msg('Objective', count=1, after='go', within=(0, 0.15),
                 fields={'text': 'T03 leave the base', 'state': ACTIVE, 'count': 0, 'target': 2, 'new': False, 'done': False})


@S.test('flag 4 on every part: the group shows without a number until the first one shows (then 0/1); a part completed by '
        'the trigger that shows it (count 1) counts at once (1/2)', players=1, doc=DOC,
        covers=('trigger_objective', 'trigger_objective:4', 'trigger_objective.count'))
def hidden_parts_all(t):
    obj(t, 'g', 'T04 search the ship')
    obj(t, 'p1', 'T04 the bridge', partof='g', spawnflags=HIDDEN_PART)
    obj(t, 'p2', 'T04 the hold', partof='g', spawnflags=HIDDEN_PART, count='1')
    t.wait(0.3)
    text = 'T04 search the ship'
    for label, name in (('show', 'g'), ('one', 'p1'), ('two', 'p2'), ('last', 'p1')):
        t.mark(label)
        t.fire(name, activator='player1')
        t.wait(0.2)
    t.expect.msg('Objective', count=1, after='show', within=(0, 0.15),
                 fields={'text': text, 'state': ACTIVE, 'new': True, 'count': 0, 'target': 0})
    t.expect.msg('Objective', count=1, after='one', within=(0, 0.15), fields={'text': text, 'state': ACTIVE, 'count': 0, 'target': 1})
    t.expect.msg('Objective', count=1, after='two', within=(0, 0.15), fields={'text': text, 'state': ACTIVE, 'count': 1, 'target': 2})
    t.expect.msg('Objective', count=1, after='last', within=(0, 0.15),
                 fields={'text': text, 'state': COMPLETED, 'done': True, 'count': 2, 'target': 2})


@S.test('without flag 4 nothing changes: a part that completes itself while its group is hidden shows the group at 1/3 with '
        'its other parts; one that becomes active shows it at 0/2', players=1, doc=DOC,
        covers=('trigger_objective', 'trigger_objective.partof', 'trigger_objective.count'))
def plain_groups(t):
    obj(t, 'g', 'T05 clear the deck')
    obj(t, 'p1', 'T05 ring the bell', partof='g', count='1')
    obj(t, 'p2', 'T05 cut the ropes', partof='g')
    obj(t, 'p3', 'T05 lift the plank', partof='g')
    obj(t, 'k', 'T05 other group')
    obj(t, 'k1', 'T05 other one', partof='k')
    obj(t, 'k2', 'T05 other two', partof='k')
    t.wait(0.3)
    t.mark('done')
    t.fire('p1', activator='player1')
    t.wait(0.2)
    t.mark('active')
    t.fire('k1', activator='player1')
    t.wait(0.2)
    t.expect.msg('Objective', count=1, after='done', within=(0, 0.15),
                 fields={'text': 'T05 ring the bell', 'state': COMPLETED, 'done': True})
    t.expect.msg('Objective', count=1, after='done', within=(0, 0.15),
                 fields={'text': 'T05 clear the deck', 'state': ACTIVE, 'new': True, 'count': 1, 'target': 3})
    for text in ('T05 cut the ropes', 'T05 lift the plank'):
        t.expect.msg('Objective', count=1, after='done', within=(0, 0.15), fields={'text': text, 'state': ACTIVE, 'new': False})
    t.expect.msg('Objective', count=1, after='active', within=(0, 0.15),
                 fields={'text': 'T05 other group', 'state': ACTIVE, 'new': True, 'count': 0, 'target': 2})
    for text in ('T05 other one', 'T05 other two'):
        t.expect.msg('Objective', count=1, after='active', within=(0, 0.15), fields={'text': text, 'state': ACTIVE, 'new': False})
