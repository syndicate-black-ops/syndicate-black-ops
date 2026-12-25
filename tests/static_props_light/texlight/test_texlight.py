#!/usr/bin/env python3
"""Texture lights in scripts/bake_prop_lighting.py (docs/ENV_STATIC.md "Baked light").

co_texlight_test.bsp (gen_texlight_map.py, compiled with ReSDHLT: sdHLRAD -bounce 0 -extra) has one emitting panel
(~TLNEON, from co_texlight_test.rad next to it) in room A and nothing that lights room B behind the wall. Checks:
the texlight list is read as sdHLRAD reads it; a point on room A's floor gets the light the floor's lightmap has
there; nothing behind the wall is lit; with a gamedir that has models/apache.mdl, the full bake lights the prop in
front of the panel and leaves the one behind the wall black.

  python3 test_texlight.py [<gamedir with models/apache.mdl>]
"""
import os
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
import bake_prop_lighting as b  # noqa: E402

BSP = os.path.join(HERE, 'co_texlight_test.bsp')
failures = []


def check(ok, what):
    print('  %s  %s' % ('pass' if ok else 'FAIL', what))
    if not ok:
        failures.append(what)


def rad_parsing():
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, 'x.rad')
        with open(p, 'w') as f:
            f.write('// comment\nGREY 100\nRGB 10 20 30\nSCALED 255 128 0 510 // note\nBAD 1 2\n'
                    '//OFF 1 1 1\nRGB 1 2 3\n')
        t = {}
        b.read_light_file(p, t)
    check(t.get('grey') == (100.0, 100.0, 100.0), 'one value: r = g = b')
    check(t.get('scaled') == (510.0, 256.0, 0.0), 'four values: r g b x intensity / 255')
    check(t.get('rgb') == (1.0, 2.0, 3.0), 'a later line of the same texture replaces the earlier one')
    check('bad' not in t and 'off' not in t, 'two values and commented lines are ignored')


def lighting():
    bsp = b.Bsp(BSP)
    chunks, nface, nsamp, nrad = b.read_texlights(bsp, BSP, [], None, [], 32.0, 8.0, 4096)
    check(nface == 1 and nrad == 1, 'one texlight name (co_texlight_test.rad), one emitting face (got %d, %d)'
          % (nrad, nface))
    baker = b.Baker(bsp, 0, 0, chunks)

    def floor(x, y):
        lv = [0.0, 0.0, 0.0]
        for ch in chunks:
            r = baker.texchunk(ch, (x, y, 1.0))
            if r:
                nl = max(0.0, r[1][2])
                for k in range(3):
                    lv[k] += r[0][k] * nl
        return b.to_final(lv)
    for x, y in ((128, 220), (128, 160), (64, 200), (128, 40)):
        tool = floor(x, y)
        lm = bsp.light_at((x, y, 8), (x, y, -8))
        ok = lm is not None and all(abs(tool[k] - lm[k]) <= max(4, 0.12 * lm[k]) for k in range(3))
        check(ok, 'floor at %d %d: tool %s vs the floor lightmap %s (12%%)' % (x, y, tool, lm))
    front = baker.light((128, 236, 64), (0.0, 1.0, 0.0))
    check(front[1] > 100, 'a vertex facing the panel 16 units in front of it is lit: %s' % (front,))
    for p in ((128, 280, 64), (128, 300, 64), (128, 400, 64)):
        got = baker.light(p, (0.0, -1.0, 0.0))
        check(got == (0, 0, 0), 'behind the wall at %s: no light (%s)' % (p, got))
    side = baker.light((128, 248, 110), (0.0, 0.0, 1.0))
    check(side != (0, 0, 0), 'a vertex in front of the panel facing away still gets the shading floor: %s' % (side,))


def full_bake(gamedir):
    with tempfile.TemporaryDirectory() as d:
        out = os.path.join(d, 'out.vlt')
        subprocess.run([sys.executable, os.path.join(ROOT, 'scripts', 'bake_prop_lighting.py'), BSP,
                        '--gamedir', gamedir, '-o', out], check=True, stdout=subprocess.DEVNULL, timeout=600)
        with open(out, 'rb') as f:
            data = f.read()
    count = struct.unpack_from('<i', data, 16)[0]
    o, means = 20, []
    for _ in range(count):
        n = data[o + 2]
        o += 3 + n + 12 + 2
        entries = struct.unpack_from('<i', data, o)[0]
        o += 4
        rgb = data[o:o + entries * 3]
        o += entries * 3
        means.append(sum(rgb) / max(1, len(rgb)))
    check(count == 2, 'two props baked (got %d)' % count)
    if count == 2:
        check(means[0] > 40, 'the prop in front of the panel is lit (mean %.1f)' % means[0])
        check(means[1] == 0, 'the prop behind the wall is black (mean %.1f)' % means[1])


def main():
    print('texlight parsing')
    rad_parsing()
    print('texlight lighting (%s)' % os.path.basename(BSP))
    lighting()
    if len(sys.argv) > 1:
        print('texlight full bake (%s)' % sys.argv[1])
        full_bake(sys.argv[1])
    if failures:
        print('texlight: %d failed' % len(failures))
        return 1
    print('texlight: all passed')
    return 0


if __name__ == '__main__':
    sys.exit(main())
