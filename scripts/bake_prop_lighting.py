#!/usr/bin/env python3
"""Bake per-vertex lighting for a map's env_static props (docs/ENV_STATIC.md "Baked light").

  python3 scripts/bake_prop_lighting.py <map.bsp> --gamedir <dir> [--gamedir <dir> ...] [-o maps/<map>.vlt]

Reads the compiled BSP (entity lump, node tree, faces, lightmaps) and every env_static's studio model, and computes
the light at each vertex the way ReSDHLT's hlrad lights a lightmap sample: point lights, spot lights and the sun /
sky of light_environment and texture lights (the compiler's lights.rad / <map>.rad / -lights / info_texlights /
light_surface list; --lights, --toolsdir, --waddir, --texlight-*), with shadow rays through the world's node tree,
plus one bounce from the world's lightmaps. The result goes through hlrad's final scale and gamma, so a vertex gets
the value a wall's lightmap would have at the same spot. Writes <map>.vlt next to the BSP (format in write_vlt; the client reads it in
src/cl_dll/static_props_light.cpp). Standard library only.
"""
import argparse
import math
import os
import struct
import sys
import time
import zlib

CONTENTS_EMPTY, CONTENTS_SOLID, CONTENTS_SKY = -1, -2, -6
TEX_SPECIAL = 1
# hlrad defaults (qrad.h): lightscale 2, gamma 0.55, fade 1, indirect sun 1, texreflectscale 0.7
LIGHTSCALE, GAMMA, TEXREFLECT, ALBEDO = 2.0, 0.55, 0.7, 0.5
# vertex shading: the share of a vertex's light level a face turned away from every light keeps (the engine's
# model lighting: ambient 128 of 128 + 192), how far N.L wraps past 90 degrees, and the bounce's reflectivity
AMBIENT, WRAP, BOUNCE = 0.35, 0.3, 0.15
BOGUS_RANGE = 131072.0


# ---------------------------------------------------------------------------------------------------------- vectors
def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def norm(a):
    length = math.sqrt(dot(a, a))
    return (a[0] / length, a[1] / length, a[2] / length) if length > 0 else (0.0, 0.0, 1.0)


def angle_matrix(angles):
    """mathlib AngleMatrix: 3x3 (rows) from pitch yaw roll in degrees."""
    yaw, pitch, roll = (math.radians(angles[1]), math.radians(angles[0]), math.radians(angles[2]))
    sy, cy, sp, cp, sr, cr = math.sin(yaw), math.cos(yaw), math.sin(pitch), math.cos(pitch), math.sin(roll), math.cos(roll)
    return [[cp * cy, sr * sp * cy + cr * -sy, cr * sp * cy + -sr * -sy],
            [cp * sy, sr * sp * sy + cr * cy, cr * sp * sy + -sr * cy],
            [-sp, sr * cp, cr * cp]]


def quat_from_angles(a):
    """mathlib AngleQuaternion (studio bone angles, radians)."""
    angle = a[2] * 0.5
    sy, cy = math.sin(angle), math.cos(angle)
    angle = a[1] * 0.5
    sp, cp = math.sin(angle), math.cos(angle)
    angle = a[0] * 0.5
    sr, cr = math.sin(angle), math.cos(angle)
    return (sr * cp * cy - cr * sp * sy, cr * sp * cy + sr * cp * sy, cr * cp * sy - sr * sp * cy, cr * cp * cy + sr * sp * sy)


def quat_matrix(q, pos):
    x, y, z, w = q
    return [[1.0 - 2.0 * y * y - 2.0 * z * z, 2.0 * x * y - 2.0 * w * z, 2.0 * x * z + 2.0 * w * y, pos[0]],
            [2.0 * x * y + 2.0 * w * z, 1.0 - 2.0 * x * x - 2.0 * z * z, 2.0 * y * z - 2.0 * w * x, pos[1]],
            [2.0 * x * z - 2.0 * w * y, 2.0 * y * z + 2.0 * w * x, 1.0 - 2.0 * x * x - 2.0 * y * y, pos[2]]]


def concat(a, b):
    """ConcatTransforms: 3x4 a * 3x4 b."""
    out = [[0.0] * 4 for _ in range(3)]
    for i in range(3):
        for j in range(4):
            out[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j] + (a[i][3] if j == 3 else 0.0)
    return out


def xform(m, v):
    return (m[0][0] * v[0] + m[0][1] * v[1] + m[0][2] * v[2] + m[0][3],
            m[1][0] * v[0] + m[1][1] * v[1] + m[1][2] * v[2] + m[1][3],
            m[2][0] * v[0] + m[2][1] * v[1] + m[2][2] * v[2] + m[2][3])


def rotate(m, v):
    return (m[0][0] * v[0] + m[0][1] * v[1] + m[0][2] * v[2],
            m[1][0] * v[0] + m[1][1] * v[1] + m[1][2] * v[2],
            m[2][0] * v[0] + m[2][1] * v[1] + m[2][2] * v[2])


def sphere_dirs(n):
    """n directions spread evenly over the sphere (Fibonacci), equal weights."""
    out = []
    golden = math.pi * (3.0 - math.sqrt(5.0))
    for i in range(n):
        z = 1.0 - 2.0 * (i + 0.5) / n
        r = math.sqrt(max(0.0, 1.0 - z * z))
        out.append((math.cos(golden * i) * r, math.sin(golden * i) * r, z))
    return out


def hemisphere_dirs(normal, n):
    """n cosine-weighted directions around normal (stratified, fixed pattern: the bake is repeatable)."""
    up = (0.0, 0.0, 1.0) if abs(normal[2]) < 0.9 else (1.0, 0.0, 0.0)
    t = norm((up[1] * normal[2] - up[2] * normal[1], up[2] * normal[0] - up[0] * normal[2], up[0] * normal[1] - up[1] * normal[0]))
    b = (normal[1] * t[2] - normal[2] * t[1], normal[2] * t[0] - normal[0] * t[2], normal[0] * t[1] - normal[1] * t[0])
    golden = math.pi * (3.0 - math.sqrt(5.0))
    out = []
    for i in range(n):
        r = math.sqrt((i + 0.5) / n)
        phi = golden * i
        x, y = r * math.cos(phi), r * math.sin(phi)
        z = math.sqrt(max(0.0, 1.0 - r * r))
        out.append((t[0] * x + b[0] * y + normal[0] * z, t[1] * x + b[1] * y + normal[1] * z, t[2] * x + b[2] * y + normal[2] * z))
    return out


# ---------------------------------------------------------------------------------------------------------- BSP
class Bsp:
    def __init__(self, path):
        with open(path, 'rb') as f:
            self.data = data = f.read()
        version = struct.unpack_from('<i', data, 0)[0]
        if version != 30:
            raise SystemExit('%s: BSP version %d, expected 30' % (path, version))
        lumps = [struct.unpack_from('<ii', data, 4 + 8 * i) for i in range(15)]

        def lump(i):
            ofs, n = lumps[i]
            return data[ofs:ofs + n]

        self.entities = parse_entities(lump(0).rstrip(b'\0').decode('latin-1'))
        self.planes = [struct.unpack_from('<4fi', lump(1), o) for o in range(0, len(lump(1)), 20)]
        self.vertices = [struct.unpack_from('<3f', lump(3), o) for o in range(0, len(lump(3)), 12)]
        self.nodes = [struct.unpack_from('<i2h6hHH', lump(5), o) for o in range(0, len(lump(5)), 24)]
        self.texinfo = [struct.unpack_from('<8f2i', lump(6), o) for o in range(0, len(lump(6)), 40)]
        self.faces = [struct.unpack_from('<HhihhBBBBi', lump(7), o) for o in range(0, len(lump(7)), 20)]
        self.lighting = lump(8)
        self.leafs = [struct.unpack_from('<ii6hHH4B', lump(10), o)[0] for o in range(0, len(lump(10)), 28)]
        self.edges = [struct.unpack_from('<2H', lump(12), o) for o in range(0, len(lump(12)), 4)]
        self.surfedges = [struct.unpack_from('<i', lump(13), o)[0] for o in range(0, len(lump(13)), 4)]
        self.headnode = struct.unpack_from('<6f3f4i', lump(14), 0)[9]
        # brush models (firstface = [14], numfaces = [15]) and the texture lump (miptex names, texlight colors)
        self.models = [struct.unpack_from('<6f3f4i3i', lump(14), o) for o in range(0, len(lump(14)), 64)]
        self.texdata = lump(2)
        self.crc = zlib.crc32(data) & 0xffffffff
        self.size = len(data)
        self._face_info = {}

    # the node tree's leaf contents along a segment: the first SOLID or SKY leaf, CONTENTS_EMPTY if none
    def trace(self, p1, p2, node=None):
        if node is None:
            node = self.headnode
        planes, nodes, leafs = self.planes, self.nodes, self.leafs
        while node >= 0:
            nd = nodes[node]
            nx, ny, nz, dist, ptype = planes[nd[0]]
            if ptype < 3:
                d1, d2 = p1[ptype] - dist, p2[ptype] - dist
            else:
                d1 = nx * p1[0] + ny * p1[1] + nz * p1[2] - dist
                d2 = nx * p2[0] + ny * p2[1] + nz * p2[2] - dist
            if d1 >= 0 and d2 >= 0:
                node = nd[1]
                continue
            if d1 < 0 and d2 < 0:
                node = nd[2]
                continue
            side = 1 if d1 < 0 else 0
            frac = d1 / (d1 - d2)
            mid = (p1[0] + (p2[0] - p1[0]) * frac, p1[1] + (p2[1] - p1[1]) * frac, p1[2] + (p2[2] - p1[2]) * frac)
            r = self.trace(p1, mid, nd[1 + side])
            if r != CONTENTS_EMPTY:
                return r
            return self.trace(mid, p2, nd[2 - side])
        c = leafs[-node - 1]
        return c if c in (CONTENTS_SOLID, CONTENTS_SKY) else CONTENTS_EMPTY

    def point_contents(self, p):
        node = self.headnode
        while node >= 0:
            nd = self.nodes[node]
            nx, ny, nz, dist, ptype = self.planes[nd[0]]
            d = (p[ptype] if ptype < 3 else nx * p[0] + ny * p[1] + nz * p[2]) - dist
            node = nd[1] if d >= 0 else nd[2]
        return self.leafs[-node - 1]

    def face_info(self, fi):
        info = self._face_info.get(fi)
        if info is None:
            f = self.faces[fi]
            tex = self.texinfo[f[4]]
            mins, maxs = [1e30, 1e30], [-1e30, -1e30]
            for e in range(f[3]):
                se = self.surfedges[f[2] + e]
                v = self.vertices[self.edges[se][0] if se >= 0 else self.edges[-se][1]]
                for k in range(2):
                    val = v[0] * tex[k * 4] + v[1] * tex[k * 4 + 1] + v[2] * tex[k * 4 + 2] + tex[k * 4 + 3]
                    mins[k], maxs[k] = min(mins[k], val), max(maxs[k], val)
            bmins = [math.floor(mins[k] / 16) for k in range(2)]
            bmaxs = [math.ceil(maxs[k] / 16) for k in range(2)]
            info = (tex, [b * 16 for b in bmins], [(bmaxs[k] - bmins[k]) * 16 for k in range(2)], f[9], f[5], tex[9])
            self._face_info[fi] = info
        return info

    def light_at(self, p1, p2, node=None):
        """The engine's RecursiveLightPoint along any segment: the lightmap color (style 0) of the first face hit,
        None if nothing is hit."""
        if node is None:
            node = self.headnode
        if node < 0:
            return None
        nd = self.nodes[node]
        nx, ny, nz, dist, ptype = self.planes[nd[0]]
        front = nx * p1[0] + ny * p1[1] + nz * p1[2] - dist
        back = nx * p2[0] + ny * p2[1] + nz * p2[2] - dist
        side = 1 if front < 0 else 0
        if (back < 0) == (front < 0):
            return self.light_at(p1, p2, nd[1 + side])
        frac = front / (front - back)
        mid = (p1[0] + (p2[0] - p1[0]) * frac, p1[1] + (p2[1] - p1[1]) * frac, p1[2] + (p2[2] - p1[2]) * frac)
        r = self.light_at(p1, mid, nd[1 + side])
        if r is not None:
            return r
        for fi in range(nd[9], nd[9] + nd[10]):
            tex, tmins, extents, lightofs, style0, flags = self.face_info(fi)
            if flags & TEX_SPECIAL:
                continue
            s = mid[0] * tex[0] + mid[1] * tex[1] + mid[2] * tex[2] + tex[3]
            t = mid[0] * tex[4] + mid[1] * tex[5] + mid[2] * tex[6] + tex[7]
            if s < tmins[0] or t < tmins[1]:
                continue
            ds, dt = int(s - tmins[0]), int(t - tmins[1])
            if ds > extents[0] or dt > extents[1]:
                continue
            if lightofs < 0 or style0 == 255:
                return (0, 0, 0)
            smax = (extents[0] >> 4) + 1
            o = lightofs + 3 * ((dt >> 4) * smax + (ds >> 4))
            if o + 3 > len(self.lighting):
                return (0, 0, 0)
            return tuple(self.lighting[o:o + 3])
        return self.light_at(mid, p2, nd[2 - side])


def parse_entities(text):
    ents, cur, i, n = [], None, 0, len(text)
    tokens = []
    while i < n:
        c = text[i]
        if c == '"':
            j = text.find('"', i + 1)
            if j < 0:
                break
            tokens.append(text[i + 1:j])
            i = j + 1
        elif c in '{}':
            tokens.append(c)
            i += 1
        else:
            i += 1
    k = 0
    while k < len(tokens):
        t = tokens[k]
        if t == '{':
            cur = {}
        elif t == '}':
            if cur is not None:
                ents.append(cur)
            cur = None
        elif cur is not None and k + 1 < len(tokens):
            cur[t.lower()] = tokens[k + 1]
            k += 1
        k += 1
    return ents


def vec(s, default=(0.0, 0.0, 0.0)):
    try:
        v = [float(x) for x in s.split()]
        return tuple(v[:3]) if len(v) >= 3 else default
    except (ValueError, AttributeError):
        return default


def parse_light_value(s):
    try:
        v = [float(x) for x in s.split()]
    except ValueError:
        return None
    if len(v) == 1:
        return (v[0], v[0], v[0])
    if len(v) == 3:
        return tuple(v)
    if len(v) >= 4:
        return (v[0] / 255 * v[3], v[1] / 255 * v[3], v[2] / 255 * v[3])
    return None


# ---------------------------------------------------------------------------------------------------------- lights
class Light:
    pass


def read_lights(bsp):
    by_name = {e.get('targetname'): e for e in bsp.entities if e.get('targetname')}
    lights, sun = [], None
    for e in bsp.entities:
        cls = e.get('classname', '')
        if cls not in ('light', 'light_spot', 'light_environment'):
            continue
        if e.get('targetname') and int(float(e.get('spawnflags', '0') or 0)) & 1:
            continue        # switchable and starts off
        inten = parse_light_value(e.get('_light', ''))
        if inten is None:
            continue
        lt = Light()
        lt.origin = vec(e.get('origin', ''))
        lt.fade = float(e.get('_fade', '0') or 0) or 1.0
        lt.intensity = inten
        target = e.get('target', '')
        if cls in ('light_spot', 'light_environment') or target:
            lt.type = 'spot'
            cone = float(e.get('_cone', '0') or 0) or 10.0
            cone2 = max(float(e.get('_cone2', '0') or 0) or cone, cone)
            lt.stopdot, lt.stopdot2 = math.cos(math.radians(cone)), math.cos(math.radians(cone2))
            if target and target in by_name:
                lt.normal = norm(tuple(a - b for a, b in zip(vec(by_name[target].get('origin', '')), lt.origin)))
            else:
                ang = vec(e.get('angles', ''))
                yaw = float(e.get('angle', '0') or 0)
                if yaw == -1:
                    n = [0.0, 0.0, 1.0]
                elif yaw == -2:
                    n = [0.0, 0.0, -1.0]
                else:
                    if not yaw:
                        yaw = ang[1]
                    n = [math.cos(math.radians(yaw)), math.sin(math.radians(yaw)), 0.0]
                pitch = float(e.get('pitch', '0') or 0) or ang[0]
                n[2] = math.sin(math.radians(pitch))
                n[0] *= math.cos(math.radians(pitch))
                n[1] *= math.cos(math.radians(pitch))
                lt.normal = tuple(n)
            if cls == 'light_environment' or float(e.get('_sky', '0') or 0):
                lt.type = 'sky'
                diff = parse_light_value(e.get('_diffuse_light', '')) or lt.intensity
                diff2 = parse_light_value(e.get('_diffuse_light2', '')) or diff
                lt.diffuse, lt.diffuse2 = diff, diff2
                if sun is None:     # hlrad without -noskyfix: one light_environment counts
                    sun = lt
                continue
        else:
            lt.type = 'point'
        l1 = max(lt.intensity)
        l1 = l1 * l1 / 10
        lt.intensity = tuple(c * l1 for c in lt.intensity)
        lights.append(lt)
    return lights, sun


def to_final(raw):
    """hlrad FinalLightFace: lightscale, gamma, clip at 255 by the largest channel."""
    lb = [max(0.0, c) * LIGHTSCALE for c in raw]
    lb = [256.0 * math.pow(c / 256.0, GAMMA) if c > 0 else 0.0 for c in lb]
    mx = max(lb)
    if mx > 255.0:
        lb = [c * 255.0 / mx for c in lb]
    return tuple(int(math.floor(c + 0.5)) for c in lb)


def from_final(c):
    """the inverse of to_final for one channel (a lightmap byte back to raw light)."""
    return math.pow(c / 256.0, 1.0 / GAMMA) * 256.0 / LIGHTSCALE if c > 0 else 0.0


# ---------------------------------------------------------------------------------------------------------- texlights
# Texture lights as ReSDHLT's sdHLRAD makes them (src/sdhlt/sdHLRAD/qrad.cpp ReadLightFile, LoadRadFiles,
# ReadInfoTexAndMinlights, FindTexlightEntity, BaseLightForFace, MakePatchForFace; lightmap.cpp CreateDirectLights and
# GatherSampleLight, emit_surface; loadtextures.cpp texture reflectivity). A face whose texture is in the list emits
# light from its front side: intensity per unit area = light x texture reflectivity / pi, at a receiver
# intensity x area x dot2 / dist^2 (dot2: the emitter normal against the direction), with hlrad's cap of 0.4 on
# ratio x area. The tool splits each face into chunks (hlrad's texchop patches) and each chunk into fine samples; a
# receiver further than 4 x a chunk's radius (hlrad's emitter range) takes the chunk as one emitter, a nearer one
# takes its samples (hlrad integrates the patch's solid angle there). Not used: -texlightgap / _texlightgap (it needs
# the receiving face's texture axes; a vertex has none); a texture light in a light style is baked as on.
TEXREFLECTGAMMA = 1.76      # qrad.h DEFAULT_TEXREFLECTGAMMA
EMITTER_RANGE = 4.0         # qrad.h ACCURATEBOUNCE_THRESHOLD


def read_light_file(path, table):
    """qrad.cpp ReadLightFile: per line '<texture> r g b [intensity]' or '<texture> v'; // starts a comment; a
    later entry of the same name replaces the earlier one. Returns the number of entries read."""
    n = 0
    with open(path, 'r', encoding='latin-1') as f:
        for line in f:
            c = line.find('//')
            if c >= 0:
                line = line[:c]
            parts = line.split()
            if not parts:
                continue
            vals = []
            for p in parts[1:5]:
                try:
                    vals.append(float(p))
                except ValueError:
                    break
            if len(vals) == 1:
                r = g = b = vals[0]
            elif len(vals) == 4:
                r, g, b = (v * vals[3] / 255.0 for v in vals[:3])
            elif len(vals) == 3:
                r, g, b = vals
            else:
                if len(line.strip()) > 3:
                    print('  ignoring bad texlight %r in %s' % (line.strip(), path))
                continue
            table.pop(parts[0].lower(), None)
            table[parts[0].lower()] = (r, g, b)
            n += 1
    print('  %d texlights from %s' % (n, path))
    return n


def load_rad_files(bsp_path, bsp, toolsdirs, user_rad):
    """qrad.cpp LoadRadFiles (names compared without case, as LightForTexture): lights.rad from the map's folder, else from the tools folder (-toolsdir here, the
    folder sdHLRAD runs from), else the current folder; then <map>.rad next to the map; then -lights <file> (as given,
    with .rad, in the map's folder, the tools folder, the current folder); then every info_texlights entity."""
    table = {}
    mapdir = os.path.dirname(os.path.abspath(bsp_path))
    for d in [mapdir] + list(toolsdirs) + [os.getcwd()]:
        p = os.path.join(d, 'lights.rad')
        if os.path.isfile(p):
            read_light_file(p, table)
            break
    p = os.path.splitext(os.path.abspath(bsp_path))[0] + '.rad'
    if os.path.isfile(p):
        read_light_file(p, table)
    if user_rad:
        base = os.path.basename(user_rad)
        withext = base if os.path.splitext(base)[1] else base + '.rad'
        cands = [user_rad, user_rad if os.path.splitext(user_rad)[1] else user_rad + '.rad',
                 os.path.join(mapdir, withext)] + [os.path.join(d, withext) for d in toolsdirs] + [withext]
        for p in cands:
            if os.path.isfile(p):
                read_light_file(p, table)
                break
        else:
            print('  -lights %s: not found' % user_rad)
    for e in bsp.entities:
        if e.get('classname') != 'info_texlights':
            continue
        for k, v in e.items():
            if k in ('classname', 'origin'):
                continue
            try:
                vals = [float(x) for x in v.split()][:4]
            except ValueError:
                vals = []
            if len(vals) == 1:
                rgb = (vals[0],) * 3
            elif len(vals) == 4:
                rgb = tuple(c * vals[3] / 255.0 for c in vals[:3])
            elif len(vals) == 3:
                rgb = tuple(vals)
            else:
                print('  ignoring bad texlight %r in info_texlights' % k)
                continue
            # appended without replacing (LightForTexture takes the first match): an earlier entry wins
            table.setdefault(k.lower(), rgb)
    return table


def miptex_names(bsp):
    d = bsp.texdata
    if len(d) < 4:
        return [], []
    n = struct.unpack_from('<i', d, 0)[0]
    names, offs = [], []
    for i in range(n):
        o = struct.unpack_from('<i', d, 4 + 4 * i)[0]
        if o < 0 or o + 40 > len(d):
            names.append('')
            offs.append(-1)
            continue
        names.append(d[o:o + 16].split(b'\0')[0].decode('latin-1'))
        offs.append(o)
    return names, offs


def miptex_reflectivity(data, o, name):
    """loadtextures.cpp: the mean over the full-size image of (palette / 255) ^ texreflectgamma x texreflectscale;
    in a '{' texture, palette index 255 counts as 0."""
    w, h = struct.unpack_from('<2I', data, o + 16)
    offs = struct.unpack_from('<4I', data, o + 24)
    if not offs[0] or w <= 0 or h <= 0 or w > 4096 or h > 4096:
        return None
    pix = data[o + offs[0]:o + offs[0] + w * h]
    pal_o = o + offs[3] + (w // 8) * (h // 8) + 2
    pal = data[pal_o:pal_o + 768]
    if len(pix) < w * h or len(pal) < 768:
        return None
    counts = [0] * 256
    for i in range(256):
        counts[i] = pix.count(bytes((i,)))
    total = [0.0, 0.0, 0.0]
    for i, c in enumerate(counts):
        if not c or (name.startswith('{') and i == 255):
            continue
        for k in range(3):
            total[k] += c * math.pow(pal[i * 3 + k] / 255.0, TEXREFLECTGAMMA) * TEXREFLECT
    return tuple(t / (w * h) for t in total)


def wad_textures(path):
    """name (lower case) -> (data, offset) of every miptex in a WAD3."""
    with open(path, 'rb') as f:
        data = f.read()
    if data[:4] not in (b'WAD3', b'WAD2'):
        return {}
    n, dirofs = struct.unpack_from('<ii', data, 4)
    out = {}
    for i in range(n):
        filepos, disksize, size, typ, comp = struct.unpack_from('<iiibb', data, dirofs + 32 * i)
        name = data[dirofs + 32 * i + 16:dirofs + 32 * i + 32].split(b'\0')[0].decode('latin-1').lower()
        if typ == 67 and comp == 0:
            out[name] = (data, filepos)
    return out


def texture_reflectivity(bsp, bsp_path, names, offs, wanted, waddirs):
    """reflectivity per texture name in wanted: from the BSP's own copy, else from the WADs of worldspawn's wad key
    (looked up by file name in waddirs, as hlrad's -waddir), else hlrad's DefaultTexture (grey 128)."""
    out, missing = {}, []
    for name, o in zip(names, offs):
        if name.lower() in wanted and o >= 0 and struct.unpack_from('<I', bsp.texdata, o + 24)[0]:
            r = miptex_reflectivity(bsp.texdata, o, name)
            if r:
                out[name.lower()] = r
    need = [n for n in wanted if n not in out]
    if need:
        world = bsp.entities[0] if bsp.entities else {}
        for wpath in (world.get('wad', '') or '').split(';'):
            wpath = wpath.strip()
            if not wpath or not need:
                continue
            base = os.path.basename(wpath.replace('\\', '/'))
            if not os.path.splitext(base)[1]:
                base += '.wad'
            for d in waddirs:
                p = os.path.join(d, base)
                if os.path.isfile(p):
                    tex = wad_textures(p)
                    for n in list(need):
                        if n in tex:
                            r = miptex_reflectivity(tex[n][0], tex[n][1], n)
                            if r:
                                out[n] = r
                                need.remove(n)
                    break
    grey = math.pow(128 / 255.0, TEXREFLECTGAMMA) * TEXREFLECT
    for n in need:
        missing.append(n)
        out[n] = (grey, grey, grey)
    return out, missing


def face_winding(bsp, fi, offset):
    f = bsp.faces[fi]
    pts = []
    for e in range(f[3]):
        se = bsp.surfedges[f[2] + e]
        v = bsp.vertices[bsp.edges[se][0] if se >= 0 else bsp.edges[-se][1]]
        pts.append((v[0] + offset[0], v[1] + offset[1], v[2] + offset[2]))
    p = bsp.planes[f[0]]
    n = (p[0], p[1], p[2]) if not f[1] else (-p[0], -p[1], -p[2])
    return pts, n


def clip_rect(poly, x0, x1, y0, y1):
    """Sutherland-Hodgman: a convex 2D polygon clipped to a rectangle."""
    def clip(pts, inside, cross):
        out = []
        for i in range(len(pts)):
            a, b = pts[i - 1], pts[i]
            ia, ib = inside(a), inside(b)
            if ib:
                if not ia:
                    out.append(cross(a, b))
                out.append(b)
            elif ia:
                out.append(cross(a, b))
        return out

    def cx(x):
        return lambda a, b: (x, a[1] + (b[1] - a[1]) * (x - a[0]) / (b[0] - a[0]))

    def cy(y):
        return lambda a, b: (a[0] + (b[0] - a[0]) * (y - a[1]) / (b[1] - a[1]), y)
    for inside, cross in ((lambda p: p[0] >= x0, cx(x0)), (lambda p: p[0] <= x1, cx(x1)),
                          (lambda p: p[1] >= y0, cy(y0)), (lambda p: p[1] <= y1, cy(y1))):
        if not poly:
            break
        poly = clip(poly, inside, cross)
    return poly


def poly_area_centroid(poly):
    a = cx = cy = 0.0
    for i in range(len(poly)):
        x0, y0 = poly[i - 1]
        x1, y1 = poly[i]
        c = x0 * y1 - x1 * y0
        a += c
        cx += (x0 + x1) * c
        cy += (y0 + y1) * c
    if abs(a) < 1e-9:
        return 0.0, None
    return abs(a) / 2, (cx / (3 * a), cy / (3 * a))


def grid_cells(poly, step):
    """the pieces of a 2D polygon cut by a square grid: (area, centroid, piece)."""
    xs = [p[0] for p in poly]
    ys = [p[1] for p in poly]
    out = []
    x = math.floor(min(xs) / step) * step
    while x < max(xs):
        y = math.floor(min(ys) / step) * step
        while y < max(ys):
            piece = clip_rect(poly, x, x + step, y, y + step)
            if len(piece) >= 3:
                a, c = poly_area_centroid(piece)
                if a > 1e-3:
                    out.append((a, c, piece))
            y += step
        x += step
    return out


class TexChunk:
    pass


def light_surface_for(bsp, ents, face_ent, center, normal, texname):
    """qrad.cpp FindTexlightEntity: the nearest light_surface with _tex = the face's texture that passes its _frange,
    _fdist, _fclass and _fname filters."""
    best, bestdist = None, -1.0
    for e in ents:
        if e.get('_tex', '').lower() != texname.lower():
            continue
        o = vec(e.get('origin', ''))
        delta = (o[0] - center[0], o[1] - center[1], o[2] - center[2])
        dist = math.sqrt(dot(delta, delta))
        if e.get('_frange') and dist > float(e['_frange']):
            continue
        if e.get('_fdist') and abs(dot(delta, normal)) > float(e['_fdist']):
            continue
        if e.get('_fclass') and face_ent.get('classname', '') != e['_fclass']:
            continue
        if e.get('_fname') and face_ent.get('targetname', '') != e['_fname']:
            continue
        if bestdist >= 0 and dist > bestdist:
            continue
        best, bestdist = e, dist
    return best


def read_texlights(bsp, bsp_path, toolsdirs, user_rad, waddirs, chop, spacing, max_samples):
    """every emitting face as chunks: (center, normal, area, radius, rgb per unit area, fine samples, cone)."""
    table = load_rad_files(bsp_path, bsp, toolsdirs, user_rad)
    surfaces = [e for e in bsp.entities if e.get('classname') == 'light_surface']
    names, offs = miptex_names(bsp)
    model_ent = {0: bsp.entities[0] if bsp.entities else {}}
    for e in bsp.entities:
        m = e.get('model', '')
        if m.startswith('*'):
            try:
                model_ent[int(m[1:])] = e
            except ValueError:
                pass
    faces = []      # (fi, entity, offset, texname, light_surface entity or None)
    for mi, m in enumerate(bsp.models):
        ent = model_ent.get(mi)
        if ent is None:
            continue
        offset = vec(ent.get('origin', '')) if mi else (0.0, 0.0, 0.0)
        for fi in range(m[14], m[14] + m[15]):
            tinfo = bsp.texinfo[bsp.faces[fi][4]]
            if tinfo[9] & TEX_SPECIAL:
                continue
            mt = tinfo[8]
            tn = names[mt] if 0 <= mt < len(names) else ''
            ls = None
            if surfaces:
                pts, n = face_winding(bsp, fi, offset)
                c = tuple(sum(p[k] for p in pts) / len(pts) for k in range(3))
                ls = light_surface_for(bsp, surfaces, ent, c, n, tn)
            if ls is None and tn.lower() not in table:
                continue
            faces.append((fi, ent, offset, tn, ls, mi))
    refl, missing = texture_reflectivity(bsp, bsp_path, names, offs, {f[3].lower() for f in faces}, waddirs)
    if missing:
        print('  texlight textures not found in the BSP or a WAD (grey 128 used, as hlrad): %s' % ' '.join(sorted(missing)))
    chunks, nfaces, nsamples = [], 0, 0
    for fi, ent, offset, tn, ls, mi in faces:
        rgb = table.get(tn.lower(), (0.0, 0.0, 0.0))
        r = refl[tn.lower()]
        stopdot = stopdot2 = 0.0
        if ls is not None:
            lv = (ls.get('_light', '') or '').split()
            try:
                v = [float(x) for x in lv][:4]
            except ValueError:
                v = []
            if len(v) in (0, 2):
                rgb = (0.0, 0.0, 0.0)      # BaseLightForFace: no value, or a bad one
            elif len(v) == 1:
                rgb = (v[0],) * 3
            elif len(v) == 3:
                rgb = tuple(v)
            else:
                rgb = tuple(c * v[3] / 255.0 for c in v[:3])
            rgb = tuple(max(0.0, c) for c in rgb)
            if ls.get('_scale'):
                sc = float(ls['_scale'])
                if sc <= 0:
                    continue
                rgb = tuple(c * sc for c in rgb)
            if ls.get('_texcolor'):
                tc = [math.floor(float(x) + 0.001) for x in ls['_texcolor'].split()[:3]]
                if len(tc) == 3:
                    r = tuple(math.pow(c / 255.0, TEXREFLECTGAMMA) * TEXREFLECT for c in tc)
            if ls.get('_cone'):
                c1 = float(ls['_cone'])
                stopdot = 0.0 if c1 >= 90 else math.cos(math.radians(c1))
            if ls.get('_cone2'):
                c2 = float(ls['_cone2'])
                stopdot2 = 0.0 if c2 >= 90 else math.cos(math.radians(c2))
            stopdot2 = min(stopdot2, stopdot)
        emit = tuple(rgb[k] * r[k] / math.pi for k in range(3))
        if (emit[0] + emit[1] + emit[2]) / 3 <= 0.0:
            continue
        pts, n = face_winding(bsp, fi, offset)
        if len(pts) < 3:
            continue
        # a plane basis: u along the first edge, v = n x u
        u = norm(tuple(pts[1][k] - pts[0][k] for k in range(3)))
        v = (n[1] * u[2] - n[2] * u[1], n[2] * u[0] - n[0] * u[2], n[0] * u[1] - n[1] * u[0])
        o = pts[0]
        poly = [(dot(tuple(p[k] - o[k] for k in range(3)), u), dot(tuple(p[k] - o[k] for k in range(3)), v)) for p in pts]
        area, _ = poly_area_centroid(poly)
        if area <= 0:
            continue
        step, fine = chop, spacing
        if area / (fine * fine) > max_samples:     # the sample cap: coarser on a big face
            fine = math.sqrt(area / max_samples)
            step = max(step, fine)

        def to3(p):
            return (o[0] + u[0] * p[0] + v[0] * p[1], o[1] + u[1] * p[0] + v[1] * p[1], o[2] + u[2] * p[0] + v[2] * p[1])
        # hlrad: a "!" (liquid) face of a brush entity also emits from its back
        sides = [n]
        if mi != 0 and tn.startswith('!'):
            sides.append((-n[0], -n[1], -n[2]))
        nfaces += 1
        for a, c, piece in grid_cells(poly, step):
            samples = [(to3(sc), sa) for sa, sc, _ in grid_cells(piece, fine)]
            if not samples:
                continue
            center = to3(c)
            rad = max(math.sqrt((center[0] - q[0]) ** 2 + (center[1] - q[1]) ** 2 + (center[2] - q[2]) ** 2)
                      for q in (to3(pp) for pp in piece))
            for sn in sides:
                ch = TexChunk()
                ch.center, ch.normal, ch.area, ch.radius = center, sn, a, rad
                ch.emit, ch.samples = emit, samples
                ch.maxemit = max(emit) * a
                ch.stopdot, ch.stopdot2 = stopdot, stopdot2
                chunks.append(ch)
                nsamples += len(samples)
    return chunks, nfaces, nsamples, len(table)


class Baker:
    def __init__(self, bsp, sky_rays, bounce_rays, texchunks=()):
        self.bsp = bsp
        self.lights, self.sun = read_lights(bsp)
        self.texchunks = list(texchunks)
        self.sky_dirs = sphere_dirs(sky_rays) if sky_rays > 0 else []
        self.bounce_rays = bounce_rays
        self.rays = 0

    def texchunk(self, ch, pos):
        """A texlight chunk's light at pos (hlrad GatherSampleLight, emit_surface, without the receiver's N.L, as the
        other lights here) and the direction it comes from; None: none (behind it, too far, in shadow)."""
        cn = ch.normal
        dc = (ch.center[0] - pos[0], ch.center[1] - pos[1], ch.center[2] - pos[2])
        if dot(dc, cn) >= 0.01:
            return None         # behind the emitting side (the chunk's plane)
        dd = math.sqrt(dot(dc, dc))
        reach = max(dd - ch.radius, 1.0)
        if ch.maxemit / (reach * reach) < 0.5:
            return None         # too weak to show, as the point lights' cut
        if dd >= EMITTER_RANGE * ch.radius:
            pts = ((ch.center, ch.area),)
        else:
            pts = ch.samples
        got = [0.0, 0.0, 0.0]
        wdir = [0.0, 0.0, 0.0]
        bsp = self.bsp
        for sp, sa in pts:
            delta = (sp[0] - pos[0], sp[1] - pos[1], sp[2] - pos[2])
            dist = math.sqrt(dot(delta, delta))
            if dist <= 0:
                continue
            d = (delta[0] / dist, delta[1] / dist, delta[2] / dist)
            dot2 = -dot(d, cn)
            if dot2 * dist <= 0.04:
                continue        # MINIMUM_PATCH_DISTANCE (ON_EPSILON)
            dist = max(dist, 1.0)
            if ch.stopdot > 0.0:
                if dot2 <= ch.stopdot2:
                    continue
                if dot2 <= ch.stopdot:
                    ratio = dot2 * (dot2 - ch.stopdot2) / (dist * dist * (ch.stopdot - ch.stopdot2))
                else:
                    ratio = dot2 / (dist * dist)
            else:
                ratio = dot2 / (dist * dist)
            if ratio * sa > 0.4:
                ratio = 0.4 / sa    # hlrad: no bright spot next to a patch
            f = ratio * sa
            if max(ch.emit) * f < 0.05:
                continue
            self.rays += 1
            if bsp.trace(pos, (sp[0] + cn[0], sp[1] + cn[1], sp[2] + cn[2])) != CONTENTS_EMPTY:
                continue
            for k in range(3):
                got[k] += ch.emit[k] * f
                wdir[k] += d[k] * f
        if got[0] + got[1] + got[2] <= 0:
            return None
        return got, norm(tuple(wdir))

    def select_chunks(self, center, radius):
        """the texture light chunks that can reach some point of a sphere (in front of them, not too weak there)."""
        out = []
        for ch in self.texchunks:
            dc = (ch.center[0] - center[0], ch.center[1] - center[1], ch.center[2] - center[2])
            if dot(dc, ch.normal) >= radius + 0.01:
                continue
            reach = max(math.sqrt(dot(dc, dc)) - ch.radius - radius, 1.0)
            if ch.maxemit / (reach * reach) < 0.5:
                continue
            out.append(ch)
        return out

    def light(self, pos, n, texchunks=None):
        """The baked color of a vertex at pos with normal n.

        A lightmap sample gets every light times N.L and saturates at 255; done that way, every face of a model that
        sees the sun comes out 255 and the model looks flat. A vertex is lit the way the engine lights a model
        instead, but with everything measured at the vertex: a light level (what arrives there from every light,
        sun and sky direction it can see, with falloff and shadows, plus a low bounce from the world's lightmaps,
        through hlrad's scale and gamma) times a shading factor from the vertex normal against each light's
        direction (AMBIENT + (1 - AMBIENT) x the wrapped N.L, weighted by each light's share)."""
        bsp = self.bsp
        level = [0.0, 0.0, 0.0]     # raw light arriving at the point, whatever the normal
        wsum = shade = 0.0          # sum of the lights' weights, and of weight x wrapped N.L

        def add(rgb, nl):
            nonlocal wsum, shade
            for k in range(3):
                level[k] += rgb[k]
            w = rgb[0] + rgb[1] + rgb[2]
            wsum += w
            shade += w * min(1.0, max(0.0, (nl + WRAP) / (1.0 + WRAP)))

        for lt in self.lights:
            delta = (lt.origin[0] - pos[0], lt.origin[1] - pos[1], lt.origin[2] - pos[2])
            dist = math.sqrt(dot(delta, delta))
            if dist <= 0:
                continue
            d = (delta[0] / dist, delta[1] / dist, delta[2] / dist)
            dist = max(dist, 1.0)
            ratio = 1.0 / (dist * dist * lt.fade)
            if lt.type == 'spot':
                dot2 = -dot(d, lt.normal)
                if dot2 <= lt.stopdot2:
                    continue
                ratio *= dot2
                if dot2 <= lt.stopdot:
                    ratio *= (dot2 - lt.stopdot2) / (lt.stopdot - lt.stopdot2)
            a = [c * ratio for c in lt.intensity]
            if max(a) < 0.5:
                continue
            self.rays += 1
            if bsp.trace(pos, lt.origin) != CONTENTS_EMPTY:
                continue
            add(a, dot(d, n))
        for ch in (self.texchunks if texchunks is None else texchunks):
            c = self.texchunk(ch, pos)
            if c is not None:
                add(c[0], dot(c[1], n))
        sun = self.sun
        if sun is not None:
            end = (pos[0] - sun.normal[0] * BOGUS_RANGE, pos[1] - sun.normal[1] * BOGUS_RANGE, pos[2] - sun.normal[2] * BOGUS_RANGE)
            self.rays += 1
            if bsp.trace(pos, end) == CONTENTS_SKY:
                add(sun.intensity, -dot(n, sun.normal))
            w = 1.0 / len(self.sky_dirs) if self.sky_dirs else 0.0
            for sd in self.sky_dirs:
                if sd[2] > 0.0:
                    continue        # the sky is above: a direction from below never reaches it
                end = (pos[0] - sd[0] * BOGUS_RANGE, pos[1] - sd[1] * BOGUS_RANGE, pos[2] - sd[2] * BOGUS_RANGE)
                self.rays += 1
                if bsp.trace(pos, end) != CONTENTS_SKY:
                    continue
                f = min(max(0.0, (1 - dot(sun.normal, sd)) / 2), 1.0)
                add([(sun.diffuse[k] * (1 - f) + sun.diffuse2[k] * f) * w for k in range(3)], -dot(n, sd))
        if self.bounce_rays > 0:
            got = [0.0, 0.0, 0.0]
            for bd in hemisphere_dirs(n, self.bounce_rays):
                end = (pos[0] + bd[0] * 4096, pos[1] + bd[1] * 4096, pos[2] + bd[2] * 4096)
                self.rays += 1
                c = bsp.light_at(pos, end)
                if c is None:
                    continue
                for k in range(3):
                    got[k] += from_final(c[k])
            for k in range(3):
                level[k] += got[k] * BOUNCE / self.bounce_rays
        lv = to_final(level)
        f = AMBIENT + (1.0 - AMBIENT) * (shade / wsum if wsum > 0 else 0.5)
        return tuple(int(c * f + 0.5) for c in lv)


# ---------------------------------------------------------------------------------------------------------- model
class Studio:
    def __init__(self, path):
        with open(path, 'rb') as f:
            self.data = d = f.read()
        if d[:4] != b'IDST' or struct.unpack_from('<i', d, 4)[0] != 10:
            raise ValueError('not a studio model v10')
        (self.numbones, self.boneindex) = struct.unpack_from('<2i', d, 140)
        (self.numseq, self.seqindex) = struct.unpack_from('<2i', d, 164)
        (self.numtextures, self.textureindex) = struct.unpack_from('<2i', d, 180)
        (self.numbodyparts, self.bodypartindex) = struct.unpack_from('<2i', d, 204)
        self.bones = []
        for i in range(self.numbones):
            o = self.boneindex + i * 112
            parent = struct.unpack_from('<i', d, o + 32)[0]
            value = struct.unpack_from('<6f', d, o + 64)
            scale = struct.unpack_from('<6f', d, o + 88)
            self.bones.append((parent, value, scale))

    def anim_value(self, o, frame):
        """the engine's anim value walk (StudioCalcBoneQuaterion / Position) at an integer frame."""
        d = self.data
        k = frame
        valid, total = d[o], d[o + 1]
        while total <= k:
            k -= total
            o += (valid + 1) * 2
            valid, total = d[o], d[o + 1]
            if total == 0:
                return 0
        if valid > k:
            return struct.unpack_from('<h', d, o + (k + 1) * 2)[0]
        return struct.unpack_from('<h', d, o + valid * 2)[0]

    def bone_transforms(self, sequence):
        d = self.data
        seq = sequence if 0 <= sequence < self.numseq else 0
        so = self.seqindex + seq * 176
        motiontype, motionbone = struct.unpack_from('<2i', d, so + 68)
        animindex = struct.unpack_from('<i', d, so + 124)[0]
        seqgroup = struct.unpack_from('<i', d, so + 156)[0]
        out = []
        for i, (parent, value, scale) in enumerate(self.bones):
            vals = list(value)
            if seqgroup == 0 and self.numseq > 0:
                ao = animindex + i * 12
                offsets = struct.unpack_from('<6H', d, ao)
                for j in range(6):
                    if offsets[j]:
                        vals[j] = value[j] + self.anim_value(ao + offsets[j], 0) * scale[j]
            pos = vals[0:3]
            if i == motionbone:
                if motiontype & 1:
                    pos[0] = 0.0
                if motiontype & 2:
                    pos[1] = 0.0
                if motiontype & 4:
                    pos[2] = 0.0
            m = quat_matrix(quat_from_angles(vals[3:6]), pos)
            out.append(m if parent < 0 else concat(out[parent], m))
        return out

    def submodels(self, body):
        d = self.data
        for b in range(self.numbodyparts):
            o = self.bodypartindex + b * 76
            nummodels, base, modelindex = struct.unpack_from('<3i', d, o + 64)
            if nummodels <= 0:
                continue
            idx = (body // max(base, 1)) % nummodels
            yield modelindex + idx * 112

    def walk(self, body):
        """Every triangle-command vertex entry of the body's submodels, in draw order: (vert pos, its bone,
        normal, its bone, vertindex, normindex, submodel offset)."""
        d = self.data
        for mo in self.submodels(body):
            nummesh, meshindex, numverts, vertinfoindex, vertindex, numnorms, norminfoindex, normindex = \
                struct.unpack_from('<8i', d, mo + 72)
            for m in range(nummesh):
                tri = struct.unpack_from('<i', d, meshindex + m * 20 + 4)[0]
                o = tri
                while True:
                    cnt = struct.unpack_from('<h', d, o)[0]
                    o += 2
                    if cnt == 0:
                        break
                    for _ in range(abs(cnt)):
                        vi, ni, _s, _t = struct.unpack_from('<4h', d, o)
                        o += 8
                        yield (mo, vi, ni, numverts, numnorms, vertinfoindex, vertindex, norminfoindex, normindex)


# ---------------------------------------------------------------------------------------------------------- props
def find_file(gamedirs, rel):
    rel = rel.replace('\\', '/')
    for g in gamedirs:
        for cand in (os.path.join(g, rel), os.path.join(g, rel.lower())):
            if os.path.isfile(cand):
                return cand
    return None


def usable_props(bsp, gamedirs):
    """the env_statics the server keeps, in its table order (env_static.cpp Spawn)."""
    out = []
    bad = {}
    for e in bsp.entities:
        if e.get('classname') != 'env_static':
            continue
        model = e.get('model', '')
        if not model or model.lower().startswith('models/editor/') or not model.lower().endswith('.mdl'):
            continue
        if model.lower() not in bad:
            path = find_file(gamedirs, model)
            ok = False
            if path:
                with open(path, 'rb') as f:
                    head = f.read(8)
                ok = head[:4] == b'IDST' and struct.unpack_from('<i', head, 4)[0] == 10
            bad[model.lower()] = None if not ok else path
        if bad[model.lower()] is None:
            continue
        out.append((len(out), e, bad[model.lower()]))
    return out[:1024]


def open_point(bsp, pos, n, anchor):
    """where a vertex is lit from: just off its face along the normal (2 units, as hlrad's sample offset), further out
    when that is inside a brush (up to 64), else the first open point on the line from the vertex to the prop's
    anchor (its info_light_origin, or its origin), else None. A vertex inside a wall or outside the world then
    gets the light of the nearest open space it faces instead of none."""
    for d in (2.0, 4.0, 8.0, 16.0, 32.0, 64.0):
        q = (pos[0] + n[0] * d, pos[1] + n[1] * d, pos[2] + n[2] * d)
        if bsp.point_contents(q) not in (CONTENTS_SOLID, CONTENTS_SKY):
            return q
    if anchor is None:
        return None
    to = (anchor[0] - pos[0], anchor[1] - pos[1], anchor[2] - pos[2])
    length = math.sqrt(dot(to, to))
    steps = int(length // 16.0)
    for i in range(1, steps + 1):
        f = i * 16.0 / length
        q = (pos[0] + to[0] * f, pos[1] + to[1] * f, pos[2] + to[2] * f)
        if bsp.point_contents(q) not in (CONTENTS_SOLID, CONTENTS_SKY):
            return q
    return None


def prop_anchor(bsp, e, origin):
    """the open point a prop's buried vertices fall back to: its info_light_origin ("lightorigin" names it), else
    its origin; None when that is inside a brush too."""
    name = e.get('lightorigin', '')
    if name:
        for t in bsp.entities:
            if t.get('targetname') == name and t.get('classname') == 'info_light_origin':
                p = vec(t.get('origin', ''))
                if bsp.point_contents(p) not in (CONTENTS_SOLID, CONTENTS_SKY):
                    return p
                break
    return origin if bsp.point_contents(origin) not in (CONTENTS_SOLID, CONTENTS_SKY) else None


def bake_prop(baker, e, path, cache):
    st = cache.get(path)
    if st is None:
        st = cache[path] = Studio(path)
    origin = vec(e.get('origin', ''))
    angles = list(vec(e.get('angles', '')))
    if 'angles' not in e and 'angle' in e:
        angles[1] = float(e['angle'])
    angles[0] = -angles[0]                      # StudioSetUpTransform: the pitch is turned around
    scale = float(e.get('scale', '0') or 0)
    if scale <= 0:
        scale = 1.0
    body = int(float(e.get('body', '0') or 0))
    seq = int(float(e.get('sequence', '0') or 0))
    rot = angle_matrix(angles)
    ent = [[rot[i][0] * scale, rot[i][1] * scale, rot[i][2] * scale, origin[i]] for i in range(3)]
    bones = [concat(ent, b) for b in st.bone_transforms(seq)]
    d = st.data
    # every vertex's world position and normal first: the texture lights that can reach the prop are picked once,
    # from its bounding sphere
    keys, points = [], {}
    for (mo, vi, ni, numverts, numnorms, vinfo, vidx, ninfo, nidx) in st.walk(body):
        key = (mo, vi, ni)
        keys.append(key)
        if key in points:
            continue
        if not (0 <= vi < numverts and 0 <= ni < numnorms):
            points[key] = None
            continue
        vb = d[vinfo + vi]
        nb = d[ninfo + ni]
        v = struct.unpack_from('<3f', d, vidx + vi * 12)
        nv = struct.unpack_from('<3f', d, nidx + ni * 12)
        pos = xform(bones[vb], v)
        n = norm(rotate(bones[nb], nv))
        points[key] = (pos, n)
    ps = [(pn[0][0] + pn[1][0] * 2.0, pn[0][1] + pn[1][1] * 2.0, pn[0][2] + pn[1][2] * 2.0)
          for pn in points.values() if pn]
    # a prop with no vertex inside the world (a sky dome around the map) gets no light at any vertex: it gets no
    # record, and the engine lights it from its origin as it does without a .vlt
    if ps and all(baker.bsp.point_contents(p) == CONTENTS_SOLID for p in ps):
        return None, len(points), 0
    anchor = prop_anchor(baker.bsp, e, origin)
    unlit = []
    for key, pn in points.items():
        if pn is None:
            continue
        q = open_point(baker.bsp, pn[0], pn[1], anchor)
        if q is None:
            unlit.append(key)
        points[key] = (q, pn[1])
    chunks = []
    if ps and baker.texchunks:
        center = tuple((min(p[k] for p in ps) + max(p[k] for p in ps)) / 2 for k in range(3))
        radius = max(math.sqrt(sum((p[k] - center[k]) ** 2 for k in range(3))) for p in ps)
        chunks = baker.select_chunks(center, radius)
    done = {}
    for key, pn in points.items():
        if pn is None:
            done[key] = (128, 128, 128)
        elif pn[0] is not None:
            done[key] = baker.light(pn[0], pn[1], chunks)
    # a vertex with no open point anywhere near: the prop's average
    lit = [done[k] for k in done]
    avg = tuple(sum(c[i] for c in lit) // len(lit) for i in range(3)) if lit else (128, 128, 128)
    for key in unlit:
        done[key] = avg
    colors = bytearray()
    for key in keys:
        colors += bytes(done[key])
    return colors, len(done), len(chunks)


def write_vlt(path, bsp, records):
    """SVLT v1, little endian:
      char[4] "SVLT", int version 1, uint bsp crc32 (zlib), int bsp size, int count, then per prop:
      short prop index, byte name length, name, 3 float origin, short body, int entries, entries x 3 bytes RGB."""
    out = bytearray(b'SVLT')
    out += struct.pack('<iIii', 1, bsp.crc, bsp.size, len(records))
    for idx, model, origin, body, colors in records:
        name = model.encode('latin-1')[:63]
        out += struct.pack('<hB', idx, len(name)) + name
        out += struct.pack('<3fhi', origin[0], origin[1], origin[2], body, len(colors) // 3)
        out += colors
    with open(path, 'wb') as f:
        f.write(out)
    return len(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('bsp')
    ap.add_argument('--gamedir', action='append', required=True, help='where models are looked up (repeatable)')
    ap.add_argument('-o', '--out')
    ap.add_argument('--sky-rays', type=int, default=64)
    ap.add_argument('--bounce-rays', type=int, default=16)
    ap.add_argument('--lights', help='an extra texlight file, as sdHLRAD -lights')
    ap.add_argument('--toolsdir', action='append', default=[],
                    help='the folder sdHLRAD runs from (its lights.rad; repeatable)')
    ap.add_argument('--waddir', action='append', default=[],
                    help='where the WADs of worldspawn\'s wad key are (texlight texture colors; repeatable; '
                         'the BSP folder and the gamedirs are searched too)')
    ap.add_argument('--texlight-chop', type=float, default=32.0,
                    help='texlight chunk size in units (sdHLRAD -texchop, 32)')
    ap.add_argument('--texlight-spacing', type=float, default=8.0,
                    help='texlight sample spacing in units near a face (smaller: finer, slower)')
    ap.add_argument('--texlight-max-samples', type=int, default=4096,
                    help='samples per face at most (a bigger face gets a wider spacing)')
    a = ap.parse_args()
    sys.stdout.reconfigure(line_buffering=True)     # progress shows in a log file as it goes
    t0 = time.time()
    bsp = Bsp(a.bsp)
    waddirs = a.waddir + [os.path.dirname(os.path.abspath(a.bsp))] + a.gamedir + \
        [os.path.dirname(os.path.abspath(g)) for g in a.gamedir]
    chunks, nface, nsamp, nrad = read_texlights(bsp, a.bsp, a.toolsdir, a.lights, waddirs, a.texlight_chop,
                                                a.texlight_spacing, a.texlight_max_samples)
    print('texlights: %d names, %d emitting faces, %d chunks, %d samples (%.1f s)' % (
        nrad, nface, len(chunks), nsamp, time.time() - t0))
    baker = Baker(bsp, a.sky_rays, a.bounce_rays, chunks)
    props = usable_props(bsp, a.gamedir)
    print('%s: crc %08x, %d lights, %d texlight faces, sun %s, %d env_static' % (
        os.path.basename(a.bsp), bsp.crc, len(baker.lights), nface, 'yes' if baker.sun else 'no', len(props)))
    cache, records, verts = {}, [], 0
    for idx, e, path in props:
        colors, uniq, nch = bake_prop(baker, e, path, cache)
        if colors is None:
            print('  prop %d %s: every vertex is outside the world, not baked (the engine lights it)' % (
                idx, e.get('model')))
            continue
        verts += uniq
        records.append((idx, e.get('model', ''), vec(e.get('origin', '')), int(float(e.get('body', '0') or 0)), colors))
        print('  prop %d %s: %d entries, %d vertices%s' % (idx, e.get('model'), len(colors) // 3, uniq,
                                                           ', %d texlight chunks in reach' % nch if nch else ''))
    out = a.out or os.path.splitext(a.bsp)[0] + '.vlt'
    size = write_vlt(out, bsp, records)
    print('%s: %d bytes, %d props, %d vertices lit, %d rays, %.1f s' % (out, size, len(records), verts, baker.rays,
                                                                      time.time() - t0))


if __name__ == '__main__':
    sys.exit(main())
