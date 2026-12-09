"""Featureful fixes ported in feat/featureful-2026-12 (upstream halflife-featureful after 984ce4996f): multisource
non-member warning, env_shake "Affect in air", path_tracks at one origin, func_tanklaser without its env_laser,
env_modeltrain / env_model visibility box, motion_manager with a moving reference, trigger_changevalue Mod,
trigger_entity_iterator keys."""

from etest import Suite

SUITE = Suite('featureful_fixes', 'Featureful fixes: multisource warning, env_shake in air, path_track loop, '
              'func_tanklaser, model boxes, motion_manager, changevalue Mod, entity iterator', players=1)
SUITE.server_args = ('+developer', '1')    # the multisource and path_track messages are developer messages
S = SUITE


# ------------------------------------------------------------------------------------------------------- multisource

@S.test('multisource Used by an entity that is not a member: warns "Used by non member" and still fires its target '
        '(Featureful e203550e)', covers=('multisource', 'multisource.target'))
def multisource_non_member_warns(t):
    t.point('multisource', targetname='lock', target='out')
    t.point('trigger_relay', targetname='key', target='lock')      # its only member, never fired
    t.point('info_target', targetname='out')
    t.wait(0.3)                                                    # the multisource registers its members
    t.mark('go')
    t.fire('lock')                                                 # caller: the world, not a member
    t.wait(0.2)
    t.expect.used('out', after='go', count=1)
    t.expect.console('MultiSrc:Used by non member worldspawn')


@S.test('multisource whose only member is a delayed trigger_relay that removes itself on fire (co_spells): it fires '
        'its target and prints no "Used by non member" warning for the DelayedUse', covers=('multisource',))
def multisource_delayed_member_removed(t):
    t.point('multisource', targetname='lock2', target='out2')
    t.point('trigger_relay', targetname='key2', target='lock2', delay='0.5', spawnflags='1')   # Remove On fire
    t.point('info_target', targetname='out2')
    t.wait(0.3)
    t.mark('go')
    t.fire('key2')
    t.wait(1.0)
    t.expect.used('out2', after='go', count=1)
    t.expect.no_console('MultiSrc:Used by non member DelayedUse')


# --------------------------------------------------------------------------------------------------------- env_shake

@S.test('env_shake "Affect in air" (4): a player in the air shakes; without the flag he does not (Featureful 39f463d7)',
        doc='env_shake', players=1, covers=('env_shake', 'env_shake:4', 'env_shake:1'))
def shake_in_air(t):
    t.point('env_shake', targetname='air', spawnflags='5', amplitude='4', duration='1', frequency='2.5')
    t.point('env_shake', targetname='ground', spawnflags='1', amplitude='4', duration='1', frequency='2.5')
    t.teleport('player1', (0, 0, 180))                             # in the air, falling
    t.wait_frames(2)
    t.mark('go')
    t.fire('ground')
    t.fire('air')
    t.wait(0.1)
    t.expect.msg('ScreenShake', to='player1', after='go', count=1)  # only the "Affect in air" one


# -------------------------------------------------------------------------------------------------------- path_track

@S.test('path_track: two path_tracks at one origin that point at each other no longer hang the server: the look-ahead '
        'gives up and says "looped sequence with zero-distance" (Featureful dd351ba1)',
        covers=('path_track', 'path_track.target'))
def path_track_same_origin(t):
    t.point('path_track', at=(0, 0, 32), targetname='p1', target='p2')
    t.point('path_track', at=(0, 0, 32), targetname='p2', target='p1')
    t.brush('func_tracktrain', size=(64, 32, 32), at=(0, 0, 32), origin=True, targetname='tt', target='p1',
            speed='100', height='0', wheels='16', bank='0', spawnflags='2')
    t.wait(0.5)
    t.fire('tt', use='on')                                         # Next: LookAhead with move
    t.wait(1.0)
    t.expect.console('looped sequence with zero-distance')        # the run reaching its end = no hang


# ---------------------------------------------------------------------------------------------------- func_tanklaser

@S.test('func_tanklaser whose env_laser was killtargeted: the player at the controls keeps firing and the server does '
        'not crash; the tank stays (Featureful 26a0a7c2)', players=1,
        covers=('func_tanklaser', 'func_tanklaser:32', 'func_tanklaser.laserentity'))
def tanklaser_laser_killed(t):
    t.brush('func_tanklaser', size=(32, 32, 32), at=(0, -120, 40), origin=True, targetname='tk', spawnflags='32',
            angles='0 90 0', yawrate='60', yawrange='30', pitchrate='30', pitchrange='30', barrel='24',
            firerate='4', laserentity='beam')
    t.point('env_laser', at=(0, -120, 56), targetname='beam', texture='sprites/laserbeam.spr', damage='0', width='10')
    t.point('trigger_relay', targetname='kill', killtarget='beam')
    t.kv('player1', 'health', '100000')
    t.teleport('player1', (0, -200, 0), yaw=90)
    t.look('player1', 0, 90)
    t.wait(1.0)
    t.fire('tk', activator='player1')                              # StartControl
    t.wait(0.5)
    t.console('test_move %s 0 0 -1 +attack' % t.ref('player1'))
    t.wait(0.5)                                                    # fires with its laser
    t.mark('killed')
    t.fire('kill')
    t.wait(1.0)                                                    # keeps firing without it
    t.console('test_move %s 0 0 0' % t.ref('player1'))
    t.fire('tk', activator='player1', use='off')
    t.wait(0.2)
    t.expect.removed('beam', after='killed')
    t.expect.not_removed('tk')


# ----------------------------------------------------------------------------------- env_model / env_modeltrain box

@S.test('env_model that is not solid: its box (what the engine sends it by) is its sequence\'s box, not the point at '
        'its origin; a Solid one keeps its 20-unit box (Featureful 52d937c1)', covers=('env_model', 'env_model:4'))
def env_model_visibility_box(t):
    t.point('env_model', targetname='mdl', at=(0, 120, 0), model='models/scientist.mdl')
    t.point('env_model', targetname='solid', at=(120, 120, 0), model='models/scientist.mdl', spawnflags='4')
    t.wait(0.3)
    t.snap('s', 'mdl', 'origin', 'absmin', 'absmax')
    t.snap('s', 'solid', 'origin', 'absmin', 'absmax')
    z = t._abs((0, 120, 0))[2]
    t.expect.value('s', 'mdl', 'absmax.z', z + 60, op='>')             # scientist sequence 0: 71 units tall
    t.expect.value('s', 'solid', 'absmax.z', z + 20, op='<')


@S.test('env_modeltrain: its box is its sequence\'s box times its Model Scale, not the point at its origin '
        '(Featureful 90cc55b6)', covers=('env_modeltrain', 'env_modeltrain.scale'))
def env_modeltrain_visibility_box(t):
    t.point('env_modeltrain', targetname='mt', at=(0, 0, 64), model='models/scientist.mdl', scale='2')
    t.wait(0.3)
    t.snap('s', 'mt', 'origin', 'absmin', 'absmax')
    z = t._abs((0, 0, 64))[2]
    t.expect.value('s', 'mt', 'absmax.z', z + 120, op='>')            # 2 x 71


# ---------------------------------------------------------------------------------------------------- motion_manager

@S.test('motion_manager set position to a moving func_train that moves after it in the frame (a later entity): the '
        'target stays on the train, not a frame behind it (Featureful 1300585c)', size=(512, 512, 256),
        covers=('motion_manager', 'motion_manager.m_iszPosition', 'motion_manager.m_iPosMode=0'))
def motion_manager_mover_reference(t):
    t.point('info_target', targetname='spacer', at=(0, 200, 0))     # a lower slot for the motion thread
    t.point('path_corner', targetname='c1', at=(-200, 0, 64), target='c2')
    t.point('path_corner', targetname='c2', at=(200, 0, 64), target='c1')
    t.brush('func_train', size=(32, 32, 32), at=(-200, 0, 64), origin=True, targetname='tr', target='c1',
            speed='400')
    t.point('info_target', targetname='rider', at=(0, -100, 100))
    t.point('motion_manager', targetname='mm', target='rider', m_iszPosition='tr', m_iPosMode='0',
            names=('m_iszPosition',))
    t.point('trigger_relay', targetname='free', killtarget='spacer')
    t.fire('free')
    t.wait(1.0)                                                    # the engine reuses a slot freed 0.5 s ago
    t.fire('mm', use='on')                                         # its motion_thread takes the lower slot
    t.fire('tr', use='on')
    t.wait(0.4)
    t.snap('on', 'tr', 'origin', 'velocity')
    t.snap('on', 'rider', 'origin')
    t.expect.value('on', 'tr', 'velocity.x', 300, op='>')          # moving
    t.expect.distance('on', 'rider', 'tr', 0, 0.5, flat=False)


# ----------------------------------------------------------------------------------------------- trigger_changevalue

@S.test('trigger_changevalue Mod (12) is the remainder, not the quotient, on integer, float and engine keys: '
        '17 Mod 5 = 2 (Featureful a502b58f; SBO already had it right)',
        covers=('trigger_changevalue', 'trigger_changevalue.m_iszValueType=12'))
def changevalue_mod(t):
    t.point('info_target', targetname='vi', **{'$i_v': '17'})
    t.point('info_target', targetname='vf', **{'$f_v': '17.5'})
    t.brush('func_breakable', size=(32, 32, 32), at=(0, 100, 16), targetname='box', health='17')
    for name, target, key in (('ci', 'vi', '$i_v'), ('cf', 'vf', '$f_v'), ('cb', 'box', 'health')):
        t.point('trigger_changevalue', targetname=name, target=target, m_iszValueName=key, m_iszNewValue='5',
                m_iszValueType='12')
    t.wait(0.2)
    for name in ('ci', 'cf', 'cb'):
        t.fire(name)
    t.wait(0.1)
    t.snap('s', 'vi', 'kv:$i_v')
    t.snap('s', 'vf', 'kv:$f_v')
    t.snap('s', 'box', 'health')
    t.expect.value('s', 'vi', 'kv:$i_v', 2)
    t.expect.value('s', 'vf', 'kv:$f_v', 2, tol=0.001)                 # of the whole parts
    t.expect.value('s', 'box', 'health', 2, tol=0.001)


# ------------------------------------------------------------------------------------------- trigger_entity_iterator

@S.test('trigger_entity_iterator with both Filter by name and Filter by class name: only the entities that match both '
        '(Featureful 7e6b9a36: the name key also fell through to the base keys; SBO already had it right)',
        covers=('trigger_entity_iterator', 'trigger_entity_iterator.name_filter',
                'trigger_entity_iterator.classname_filter'))
def iterator_name_and_class(t):
    t.point('info_teleport_destination', targetname='thing')
    t.point('info_target', targetname='thing')                     # right name, wrong class
    t.point('info_teleport_destination', targetname='other')       # right class, wrong name
    t.point('info_target', targetname='hit')
    t.point('trigger_entity_iterator', targetname='it', name_filter='thing',
            classname_filter='info_teleport_destination', target='hit', triggerstate='2')
    t.wait(0.2)
    t.fire('it')
    t.wait(0.1)
    t.expect.used('hit', caller='it', count=1)


# --------------------------------------------------------------------------------------------------------- walk key

@S.test('Walk key: the move the client now sends while +speed is held (Half-Life 400 x cl_movespeedkey 0.3 = 120) '
        'walks at 120, below the 220 under which pm_shared plays no footsteps; the running move (cl_forwardspeed 2000, '
        'clipped to maxspeed) runs above it. Before, +speed sent 2000 x 0.3 = 600, clipped to the same speed as running', players=1,
        size=(512, 512, 256))
def walk_key_speed(t):
    t.teleport('player1', (-220, 0, 0), yaw=0)
    t.wait(1.0)
    t.mark('walk')
    t.console('test_move %s 120 0 -1' % t.ref('player1'))        # walking: what CL_CreateMove sends now
    t.wait(0.6)
    t.snap('walk', 'player1', 'velocity')
    t.console('test_move %s 0 0 0' % t.ref('player1'))
    t.teleport('player1', (-220, 0, 0), yaw=0)
    t.wait(1.0)
    t.mark('run')
    t.console('test_move %s 2000 0 -1' % t.ref('player1'))       # running (and 1.38's / develop's +speed: 600)
    t.wait(0.6)
    t.snap('run', 'player1', 'velocity', 'maxspeed')
    t.console('test_move %s 0 0 0' % t.ref('player1'))
    t.expect.value('walk', 'player1', 'velocity.x', 121, op='<')
    t.expect.value('walk', 'player1', 'velocity.x', 110, op='>')
    # PM_PlayStepSound returns at a horizontal speed <= 220 (off a ladder). Footsteps are played by the engine's
    # pmove sound call, which the trace does not see, so the test checks the speed that silences them (walk < 121 above)
    t.expect.value('run', 'player1', 'velocity.x', 220, op='>')


# Walk key vs every slowdown: SBO slows a player through his max speed (SetClientMaxspeed: zoom 80, broken legs
# 100 / 110, low level -40 caps, heavy loadouts, player_speed), which caps any move, or by scaling the move in
# pm_shared (crouch x 0.333). Walking sends a smaller move, so it is never faster. player_speed absolute sets the max
# speed the same way the game's slowdowns do.
# The player keeps a player_speed max speed into the next test, so the cases without one run first
WALK_CASES = (('normal', None, ()), ('crouch', None, ('+duck',)), ('zoom_80', '80', ()),
              ('broken_legs_100', '100', ()), ('low_level_130', '130', ()))


def walk_case(name, maxspeed, buttons):
    def body(t):
        if maxspeed:
            t.point('player_speed', targetname='slow', maxspeed=maxspeed, value_notion='1')
        t.wait(0.3)
        if maxspeed:
            t.fire('slow', activator='player1')
        for label, fwd in (('run', 2000), ('walk', 120)):
            t.teleport('player1', (-220, 0, 0), yaw=0)
            if buttons:                                                # fully ducked before moving (0.4 s)
                t.console('test_move %s 0 0 -1 %s' % (t.ref('player1'), ' '.join(buttons)))
            t.wait(0.5)
            t.console('test_move %s %d 0 -1 %s' % (t.ref('player1'), fwd, ' '.join(buttons)))
            t.wait(0.6)
            t.snap(label, 'player1', 'velocity', 'maxspeed')
            t.console('test_move %s 0 0 0' % t.ref('player1'))
            t.wait(0.3)
        cap = float(maxspeed) if maxspeed else None
        if cap:
            t.expect.value('run', 'player1', 'velocity.x', cap + 1, op='<=')
            t.expect.value('run', 'player1', 'velocity.x', cap - 5, op='>=')
            t.expect.value('walk', 'player1', 'velocity.x', min(cap, 120) + 1, op='<=')
        elif buttons:
            t.expect.value('walk', 'player1', 'velocity.x', 41, op='<=')       # 120 x 0.333
            t.expect.value('run', 'player1', 'velocity.x', 60, op='>=')        # maxspeed / 3
        else:
            t.expect.value('walk', 'player1', 'velocity.x', 121, op='<=')
            t.expect.value('run', 'player1', 'velocity.x', 220, op='>=')
    body.__name__ = 'walk_vs_' + name
    S.test('Walk key with %s: walking (move 120) is never faster than running (move 2000)' % name.replace('_', ' '),
           players=1, size=(512, 512, 256))(body)


for _n, _m, _b in WALK_CASES:
    walk_case(_n, _m, _b)


@S.test('Crouch-walk settles at stock Half-Life speed: a ducked player moving 120 (the walk move, as Half-Life\'s '
        '400 x 0.3) settles at sv_accelerate x 40 x frametime (4 at 10 ms frames, 6.4 at 16 ms, never above 40), '
        'because ground friction below sv_stopspeed (100 x 4) takes back what acceleration toward 40 adds each '
        'frame; ducked running (2000) settles at maxspeed x 0.333. The same pm_shared math as stock Half-Life',
        players=1, size=(512, 512, 256))
def walk_crouch_settled(t):
    t.point('player_speed', targetname='norm', maxspeed='260', value_notion='1')    # the walk_vs_ cases' speed stays
    t.wait(0.3)
    t.fire('norm', activator='player1')
    for label, fwd in (('run', 2000), ('walk', 120)):
        t.teleport('player1', (-220, 0, 0), yaw=0)
        t.console('test_move %s 0 0 -1 +duck' % t.ref('player1'))
        t.wait(0.6)
        t.console('test_move %s %d 0 -1 +duck' % (t.ref('player1'), fwd))
        t.wait(2.0)
        t.snap(label + '2', 'player1', 'velocity', 'maxspeed')
        t.wait(1.0)
        t.snap(label + '3', 'player1', 'velocity', 'maxspeed')
        t.console('test_move %s 0 0 0' % t.ref('player1'))
        t.wait(0.5)
    for s in ('2', '3'):
        t.expect.value('run' + s, 'player1', 'velocity.x', 85, op='>=')
        t.expect.value('run' + s, 'player1', 'velocity.x', 87.5, op='<=')
        t.expect.value('walk' + s, 'player1', 'velocity.x', 1, op='>=')
        t.expect.value('walk' + s, 'player1', 'velocity.x', 40, op='<=')     # the server's frame time varies
