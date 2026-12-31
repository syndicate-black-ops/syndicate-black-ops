"""env_model at the end of a sequence (docs/ENV_MODEL.md): "Freeze when sequence ends" stands on the last frame, and "a
frozen one sends nothing after its state change". The clients play a sequence on by themselves from the last frame,
animtime and framerate they got, so a frozen model must keep all three: sent again, its last frames play again and again.

The model is made here: one block (20 units wide) on one bone that moves 100 units along Y, solid by its hitbox."""

import struct

from etest import Suite

SUITE = Suite('model_end', 'env_model: the end of a sequence')
S = SUITE
DOC = 'ENV_MODEL.md'
MODEL = 'models/et_slide.mdl'
STATE = ('sequence', 'frame', 'framerate', 'kv:animtime')
WAY = 100
#         name     frames fps  made to loop, comes back
SEQS = (('there',   21,  20, 0, 0),         # 1 second
        ('back',    21,  20, 0, 1),
        ('round',   21,  20, 1, 0),
        ('pose',     1,   1, 0, 0),
        ('pose_l',   1,  20, 1, 0),
        ('short',    2,  30, 0, 0),
        ('slow',    21,   1, 0, 0),         # 20 seconds: less than one of 256 frames in 0.05 s
        ('photo',   21,   0, 0, 0))
THERE, BACK, ROUND, POSE, POSE_L, SHORT, SLOW, PHOTO = range(len(SEQS))


def _model():
    """A studio model (engine/studio.h): header, bone, hitbox, sequences, one sequence group, one empty body part."""
    box = (-10.0, -10.0, 0.0, 10.0, 10.0, 20.0)
    bone = 244
    hitbox = bone + 112
    seqs = hitbox + 32
    group = seqs + 176 * len(SEQS)
    part = group + 104
    submodel = part + 76
    data = submodel + 112
    anims, table = b'', b''
    for name, frames, fps, loops, comes_back in SEQS:
        at = [f * WAY // max(frames - 1, 1) for f in range(frames)]
        if comes_back:
            at.reverse()
        table += struct.pack('<32sf10i3fii3f3fii2i2f2fi5i', name.encode(), fps, loops, 0, 0, 0, 0, frames, 0, 0, 0, 0,
                             0, 0, 0, 0, 0, -10, -10, 0, 10, 10 + WAY, 20, 1, data + len(anims), 0, 0, 0, 0, 0, 0, 0,
                             0, 0, 0, 0, 0)
        anims += struct.pack('<6HBB%dh' % frames, 0, 12, 0, 0, 0, 0, frames, frames, *at)
        anims += b'\0' * (-len(anims) % 4)
    body = struct.pack('<32sii6i6f6f', b'block', -1, 0, *([-1] * 6 + [0.0] * 6 + [1.0] * 6))
    body += struct.pack('<ii6f', 0, 0, *box) + table + struct.pack('<32s64sii', b'default', b'', 0, 0)
    body += struct.pack('<64siii', b'body', 1, 1, submodel) + struct.pack('<64sif10i', b'none', 0, 0.0, *([0] * 10))
    counts = (1, bone, 0, 0, 1, hitbox, len(SEQS), seqs, 1, group, 0, 0, 0, 0, 0, 0, 1, part, 0, 0, 0, 0, 0, 0, 0, 0)
    head = struct.pack('<4si64si15fi26i', b'IDST', 10, b'et_slide.mdl', data + len(anims), *([0.0] * 3),
                       *(box + box), 512, *counts)
    assert len(head) == 244 and len(head + body) == data
    return head + body + anims


S.add_file(MODEL, _model())


def model(t, name='m', at=(0, 60, 0), on='there', off='back', **kv):
    t.point('env_model', targetname=name, at=at, model=MODEL, m_iszSequence_On=on, m_iszSequence_Off=off, **kv)


def stands(t, name='m', since='0', frame=255, framerate=1, sequence=THERE):
    """From here on nothing of its state changes for 1.5 seconds."""
    for i in range(6):
        t.snap(since + str(i), name, *STATE)
        t.wait(0.31)
    for i in range(6):
        t.expect.value(since + str(i), name, 'sequence', sequence)
        t.expect.value(since + str(i), name, 'frame', frame, tol=0.001)
        t.expect.value(since + str(i), name, 'framerate', framerate, tol=0.001)
        t.expect.same(since + '0', since + str(i), name, 'kv:animtime')


def ended_after(t, name, start, end, seconds, tol=0.03):
    """The clients are told when it was on frame 255 of 256: they play on from there to the last frame."""
    t.expect.grew(start, end, name, 'kv:animtime', seconds, tol)


def restart(t):
    t.console('test_round restart')
    t.steps.append('wait_for round 3 10')
    t.duration += 10


@S.test('Freeze (0): stands on its last frame, and its state does not change any more', doc=DOC,
        covers=('env_model', 'env_model.m_iAction_On=0'))
def freeze(t):
    model(t, spawnflags='1')
    t.wait(1.3)
    t.fire('m', use='on')
    t.snap('start', 'm', *STATE)
    t.wait(0.5)
    t.snap('half', 'm', *STATE)
    t.wait(0.8)
    stands(t)
    t.expect.value('start', 'm', 'frame', 0)
    t.expect.value('half', 'm', 'frame', 80, op='>')
    t.expect.value('half', 'm', 'frame', 140, op='<')
    ended_after(t, 'm', 'start', '00', 0.996)


@S.test('Freeze (0) on, off, on, off after the end: each sequence plays from its start and stands at its end', doc=DOC,
        covers=('env_model.m_iAction_On=0', 'env_model.m_iAction_Off=0'))
def freeze_again(t):
    model(t)
    t.wait(1.3)
    for i, use in enumerate(('off', 'on', 'off')):
        t.fire('m', use=use)
        t.snap('start%d' % i, 'm', *STATE)
        t.wait(0.5)
        t.snap('half%d' % i, 'm', *STATE)
        t.wait(0.8)
        stands(t, since='end%d_' % i, sequence=THERE if use == 'on' else BACK)
        t.expect.value('start%d' % i, 'm', 'frame', 0)
        t.expect.value('half%d' % i, 'm', 'frame', 80, op='>')
        t.expect.value('half%d' % i, 'm', 'frame', 140, op='<')
        ended_after(t, 'm', 'start%d' % i, 'end%d_0' % i, 0.996)


@S.test('Freeze (0) with a sequence made to loop: stands on its last frame (framerate 0: the clients would play it '
        'round and round); switched again it plays with its framerate', doc=DOC,
        covers=('env_model.m_iAction_On=0', 'env_model.m_iAction_Off=0', 'env_model.m_flFramerate_Off'))
def freeze_looping_sequence(t):
    model(t, on='round', off='round', m_flFramerate_Off='2')
    t.wait(1.3)
    stands(t, sequence=ROUND, framerate=0)
    t.fire('m', use='off')
    t.wait(0.25)
    t.snap('off', 'm', *STATE)
    t.wait(0.5)
    stands(t, since='off', sequence=ROUND, framerate=0)
    t.expect.value('off', 'm', 'framerate', 2)
    t.expect.value('off', 'm', 'frame', 200, op='<')


@S.test('Freeze (0): one picture, one picture made to loop, two pictures, a sequence without speed (fps 0), no sequence '
        'name', doc=DOC, covers=('env_model.m_iAction_On=0', 'env_model.m_iszSequence_On'))
def freeze_short(t):
    cases = (('pose', POSE, 255, 1), ('pose_l', POSE_L, 255, 0), ('short', SHORT, 255, 1), ('photo', PHOTO, 0, 0),
             ('', THERE, 0, 0))
    for i, case in enumerate(cases):
        model(t, 'm%d' % i, at=(-160 + 80 * i, 60, 0), on=case[0] or None, framerate=None if case[0] else '1')
    t.wait(1.3)
    for n in range(3):
        for i in range(len(cases)):
            t.snap('s%d' % n, 'm%d' % i, *STATE)
        t.wait(0.31)
    for i, (_name, sequence, frame, framerate) in enumerate(cases):
        for n in range(3):
            t.expect.value('s%d' % n, 'm%d' % i, 'sequence', sequence)
            t.expect.value('s%d' % n, 'm%d' % i, 'frame', frame, tol=0.001)
            t.expect.value('s%d' % n, 'm%d' % i, 'framerate', framerate, tol=0.001)
            t.expect.value('s%d' % n, 'm%d' % i, 'kv:animtime', 0, op='>')     # 0: a moving one is not interpolated
            t.expect.same('s0', 's%d' % n, 'm%d' % i, 'kv:animtime')


@S.test('Freeze (0) with a slow sequence (20 seconds): stands on its last frame', doc=DOC,
        covers=('env_model.m_iAction_On=0',))
def freeze_slow(t):
    model(t, on='slow')
    t.wait(20.4)
    stands(t, sequence=SLOW)


@S.test('Freeze (0) backwards (framerate -1, starting frame 255): stands on the first frame', doc=DOC, players=1,
        covers=('env_model.m_iAction_On=0', 'env_model.m_flFramerate_On', 'env_model.frame'))
def freeze_backwards(t):
    # n: switched on it starts at frame 0, where a sequence that runs backwards has ended already
    model(t, frame='255', m_flFramerate_On='-1', round_reset='1')
    model(t, 'n', at=(150, 60, 0), m_flFramerate_On='-1', spawnflags='1')
    restart(t)
    t.snap('a', 'm', *STATE)
    t.fire('n', use='on')
    t.wait(0.5)
    t.snap('b', 'm', *STATE)
    t.wait(0.8)
    stands(t, frame=0, framerate=-1)
    stands(t, 'n', since='n', frame=0, framerate=-1)
    t.expect.value('b', 'm', 'frame', 40, op='>')
    t.expect.value('b', 'm', 'frame', 215, op='<')


@S.test('Solid (model hitboxes): the hitbox is at the end of the way, and nowhere else', doc=DOC,
        covers=('env_model:8', 'env_model.m_iAction_On=0', 'env_model.m_iAction_Off=0'))
def freeze_solid(t):
    model(t, 'm', at=(0, 0, 0), spawnflags='8')
    model(t, 'r', at=(150, 0, 0), on='round', spawnflags='8')
    t.wait(1.3)
    for i in range(3):
        for name in ('m', 'r'):
            t.hitscan('end%d' % i, name, (-50, WAY, 10), (50, WAY, 10))
            t.hitscan('start%d' % i, name, (-50, 0, 10), (50, 0, 10))
        t.wait(0.13)
    for i in range(3):
        for name in ('m', 'r'):
            t.expect.value('end%d' % i, name, 'hit', 1)
            t.expect.value('start%d' % i, name, 'hit', 0)


@S.test('Loop (1): its state goes on', doc=DOC, covers=('env_model.m_iAction_On=1',))
def loop(t):
    model(t, 'm', at=(-60, 60, 0), on='round', m_iAction_On='1')
    model(t, 'n', at=(60, 60, 0), m_iAction_On='1')
    t.wait(2.3)
    for name in ('m', 'n'):
        t.snap('a', name, *STATE)
    t.wait(0.4)
    for name in ('m', 'n'):
        t.snap('b', name, *STATE)
    for name in ('m', 'n'):
        t.expect.grew('a', 'b', name, 'kv:animtime', 0.4, 0.12)
        t.expect.value('b', name, 'framerate', 1)


@S.test('Change state (2) when on, Freeze (0) when off: the on sequence ends -> the off sequence plays and stands; its '
        'behavior set to 2 there: on again', doc=DOC, covers=('env_model.m_iAction_On=2', 'env_model.m_iAction_Off=0'))
def change_state(t):
    model(t, m_iAction_On='2', m_iAction_Off='0', spawnflags='1')
    t.wait(1.3)
    t.fire('m', use='on')
    t.wait(0.5)
    t.snap('on', 'm', *STATE)
    t.wait(1.0)
    t.snap('off', 'm', *STATE)
    t.wait(1.0)
    stands(t, sequence=BACK)
    t.kv('m', 'm_iAction_Off', '2')
    t.wait(0.5)
    t.snap('again', 'm', *STATE)
    t.expect.value('on', 'm', 'sequence', THERE)
    t.expect.value('off', 'm', 'sequence', BACK)
    t.expect.value('off', 'm', 'frame', 200, op='<')
    t.expect.value('again', 'm', 'sequence', THERE)


@S.test('Client-side animation (16): the state stays as at the start of the sequence, also after its end; Change '
        'state (2) changes it at the end', doc=DOC, covers=('env_model:16', 'env_model.m_iAction_On=2'))
def client_side(t):
    model(t, spawnflags='16')
    model(t, 'n', at=(150, 60, 0), m_iAction_On='2', spawnflags='17')
    t.fire('n', use='on')
    t.wait(0.5)
    t.snap('on', 'n', *STATE)
    stands(t, frame=0)
    t.snap('off', 'n', *STATE)
    t.expect.value('on', 'n', 'sequence', THERE)
    t.expect.value('off', 'n', 'sequence', BACK)
    t.expect.value('off', 'n', 'frame', 0)


@S.test('changed at the end (trigger_changevalue): framerate -1 plays it back from there, a new frame plays on from '
        'that frame', doc=DOC, covers=('env_model.m_iAction_On=0',))
def changed_at_the_end(t):
    model(t)
    model(t, 'r', at=(150, 60, 0), on='round')
    t.point('trigger_changevalue', targetname='turn', target='m', m_iszValueName='framerate', m_iszNewValue='-1')
    for name in ('m', 'r'):
        t.point('trigger_changevalue', targetname='again_' + name, target=name, m_iszValueName='frame',
                m_iszNewValue='0')
    t.wait(2.0)
    t.fire('turn')
    t.fire('again_r')
    t.wait(0.5)
    for name in ('m', 'r'):
        t.snap('half', name, *STATE)
    t.wait(0.8)
    stands(t, frame=0, framerate=-1)
    stands(t, 'r', since='r', sequence=ROUND, framerate=0)
    for name in ('m', 'r'):
        t.expect.value('half', name, 'frame', 60, op='>')
        t.expect.value('half', name, 'frame', 200, op='<')


@S.test('Round Reset 1: the sequence plays from its start again and stands at its end again', doc=DOC, players=1,
        covers=('env_model.round_reset', 'env_model.round_reset=1'))
def round_reset(t):
    model(t, round_reset='1')
    model(t, 'r', at=(150, 60, 0), on='round', round_reset='1')
    t.wait(1.3)
    restart(t)
    for name in ('m', 'r'):
        t.snap('start', name, *STATE)
    t.wait(1.4)
    stands(t)
    stands(t, 'r', since='r', sequence=ROUND, framerate=0)
    for name in ('m', 'r'):
        t.expect.value('start', name, 'frame', 200, op='<')
        t.expect.value('start', name, 'framerate', 1)
