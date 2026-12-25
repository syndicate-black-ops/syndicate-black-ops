#!/usr/bin/env python3
"""The baked record's entries (scripts/bake_prop_lighting.py Studio.walk) and the meshes as the client draws them
(src/cl_dll/static_props_studio.cpp SPS_NextMesh) are the same vertices in the same order, whatever the flags of the
meshes' textures.

  test_mesh_walk.py <static_props_studio_test> <temp folder> [model.mdl...]"""
import os
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))

import bake_prop_lighting as bake  # noqa: E402


def main():
    program, temp, models = sys.argv[1], sys.argv[2], sys.argv[3:]
    synthetic = os.path.join(temp, 'every_mesh.mdl')
    subprocess.run([program, '--model', synthetic], check=True, timeout=60)
    failed = 0
    for path in [synthetic] + models:
        for body in (0, 1, 2, 3):
            out = subprocess.run([program, '--walk', path, str(body)], check=True, timeout=120, capture_output=True,
                                 text=True).stdout.split('\n')[:-1]
            drawn = [tuple(int(v) for v in line.split()) for line in out]
            baked = [(k, e[1], e[2]) for k, e in enumerate(bake.Studio(path).walk(body))]
            if drawn != baked or not baked:
                failed += 1
                print('FAIL %s body %d: %d entries drawn, %d baked' % (path, body, len(drawn), len(baked)))
    print('mesh walk: %d FAILED' % failed if failed else 'mesh walk: %d models, all passed' % (1 + len(models)))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
