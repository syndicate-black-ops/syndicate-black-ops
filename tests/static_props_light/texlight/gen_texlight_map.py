#!/usr/bin/env python3
"""Writes the texlight test map for tests/static_props_light (bake_prop_lighting.py texture lights):
co_texlight_test.map (Valve 220), texlight_test.wad (two 16x16 textures) and co_texlight_test.rad.

Room A (y 0..256) has one emitting panel (~TLNEON, 64 x 64, on the dividing wall, facing -y) and no other light;
room B (y 272..528) is behind that wall, with no light at all. Compile (ReSDHLT, from this folder's copy in a build
folder): sdHLCSG -wadinclude texlight_test, sdHLBSP, sdHLVIS -fast, sdHLRAD -bounce 0 -extra.

  python3 gen_texlight_map.py <out dir>
"""
import os
import struct
import sys

NEON_RGB = (64, 224, 255)
WALL_RGB = (128, 128, 128)


def miptex(name, rgb):
    w = h = 16
    head = name.encode('ascii').ljust(16, b'\0') + struct.pack('<2I', w, h)
    o0 = 40
    o1 = o0 + w * h
    o2 = o1 + (w // 2) * (h // 2)
    o3 = o2 + (w // 4) * (h // 4)
    end = o3 + (w // 8) * (h // 8)
    body = bytes(end - o0)                       # every pixel palette index 0
    pal = bytes(rgb) + bytes(765)
    return head + struct.pack('<4I', o0, o1, o2, o3) + body + struct.pack('<h', 256) + pal + b'\0\0'


def wad(path, textures):
    lumps = [miptex(n, c) for n, c in textures]
    out = bytearray(b'WAD3' + struct.pack('<ii', len(lumps), 0))
    dirs = []
    for (n, _), l in zip(textures, lumps):
        dirs.append((len(out), len(l), n))
        out += l
    struct.pack_into('<i', out, 8, len(out))
    for pos, size, n in dirs:
        out += struct.pack('<iiibbh', pos, size, size, 67, 0, 0) + n.encode('ascii').ljust(16, b'\0')
    with open(path, 'wb') as f:
        f.write(out)


def box(mins, maxs, tex, front=None):
    """an axis-aligned brush; front: texture of its -y face"""
    x0, y0, z0 = mins
    x1, y1, z1 = maxs
    t = lambda face: front if (front and face == 'ymin') else tex
    xa, ya, za = '[ 0 1 0 0 ] [ 0 0 -1 0 ] 0 1 1', '[ 1 0 0 0 ] [ 0 0 -1 0 ] 0 1 1', '[ 1 0 0 0 ] [ 0 -1 0 0 ] 0 1 1'
    faces = [
        ((x0, y0, z0), (x0, y0 + 1, z0), (x0, y0, z0 + 1), 'xmin', xa),
        ((x1, y1, z1), (x1, y1, z1 + 1), (x1, y1 + 1, z1), 'xmax', xa),
        ((x0, y0, z0), (x0, y0, z0 + 1), (x0 + 1, y0, z0), 'ymin', ya),
        ((x1, y1, z1), (x1 + 1, y1, z1), (x1, y1, z1 + 1), 'ymax', ya),
        ((x0, y0, z0), (x0 + 1, y0, z0), (x0, y0 + 1, z0), 'zmin', za),
        ((x1, y1, z1), (x1, y1 + 1, z1), (x1 + 1, y1, z1), 'zmax', za),
    ]
    s = '{\n'
    for p1, p2, p3, name, axes in faces:
        s += '( %g %g %g ) ( %g %g %g ) ( %g %g %g ) %s %s\n' % (p1 + p2 + p3 + (t(name), axes))
    return s + '}\n'


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else '.'
    os.makedirs(out, exist_ok=True)
    wad(os.path.join(out, 'texlight_test.wad'), [('TLWALL', WALL_RGB), ('~TLNEON', NEON_RGB)])
    with open(os.path.join(out, 'co_texlight_test.rad'), 'w') as f:
        f.write('// texlight test: the panel\n~TLNEON %d %d %d 2000\n' % NEON_RGB)
    W = 'TLWALL'
    brushes = [
        box((-16, -16, -16), (272, 544, 0), W),      # floor
        box((-16, -16, 128), (272, 544, 144), W),    # ceiling
        box((-16, -16, 0), (0, 544, 128), W),        # west
        box((256, -16, 0), (272, 544, 128), W),      # east
        box((0, -16, 0), (256, 0, 128), W),          # south
        box((0, 528, 0), (256, 544, 128), W),        # north
        box((0, 256, 0), (256, 272, 128), W),        # the dividing wall
        box((96, 252, 32), (160, 256, 96), W, front='~TLNEON'),     # the panel, facing room A
    ]
    m = '{\n"classname" "worldspawn"\n"mapversion" "220"\n"wad" "texlight_test.wad"\n"MaxRange" "100000"\n'
    m += ''.join(brushes) + '}\n'
    m += '{\n"classname" "info_player_start"\n"origin" "128 64 36"\n}\n'
    m += '{\n"classname" "info_player_deathmatch"\n"origin" "128 400 36"\n}\n'     # keeps room B (else filled)
    # two props (SBO's models/apache.mdl, small): one in front of the panel, one behind the wall
    for origin in ('128 200 40', '128 400 40'):
        m += '{\n"classname" "env_static"\n"model" "models/apache.mdl"\n"scale" "0.25"\n"origin" "%s"\n}\n' % origin
    with open(os.path.join(out, 'co_texlight_test.map'), 'w') as f:
        f.write(m)


if __name__ == '__main__':
    main()
