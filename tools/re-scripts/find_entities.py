"""From root objects, follow pointers (depth N) and report entity-like objects: valid sector-encoded
matrix at +0x40 within R metres of the player. Usage: find_entities.py DEPTH RADIUS ROOT [ROOT...]"""
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc  # noqa: E402


def matrix_world(p, a):
    m = p.read(a + 0x40, 0x40)
    if not m:
        return None
    for i in range(3):
        r = struct.unpack_from("<3f", m, i * 16)
        n = math.sqrt(sum(t * t for t in r))
        if not 0.95 < n < 1.05:
            return None
    x, y, z = struct.unpack_from("<3f", m, 0x30)
    sx, sy = struct.unpack_from("<2h", m, 0x3C)
    if not (abs(x) < 64 and abs(y) < 64):
        return None
    return x + sx * 32, y + sy * 32, z


def main():
    depth, radius = int(sys.argv[1]), float(sys.argv[2])
    roots = [int(a, 16) for a in sys.argv[3:]]
    p = Proc()
    me = p.u64(p.base + 0x0AB56E38)
    px, py, pz = matrix_world(p, me)
    print(f"player at ({px:.1f},{py:.1f},{pz:.1f})")
    seen = set()
    frontier = [(r, f"{r:X}") for r in roots]
    for level in range(depth + 1):
        nxt = []
        for obj, path in frontier:
            if obj in seen or obj == me:
                continue
            seen.add(obj)
            w = matrix_world(p, obj)
            if w and math.dist(w[:2], (px, py)) < radius:
                vt = p.u64(obj)
                tag = f"image+{vt - p.base:X}" if vt and p.base <= vt < p.base + p.size else f"{vt:X}"
                print(f"ENTITY {obj:X} vtable {tag} at ({w[0]:.1f},{w[1]:.1f},{w[2]:.1f}) handle {p.u32(obj + 0x9C):08X}  via {path}")
            if level == depth:
                continue
            blob = p.read(obj, 0x200) or p.read(obj, 0x80)
            if not blob:
                continue
            for off in range(0, len(blob) - 7, 8):
                q = struct.unpack_from("<Q", blob, off)[0]
                if 0x10000 < q < 0x7FF000000000 and q % 16 == 0:
                    nxt.append((q, f"{path}+{off:X}"))
        frontier = nxt


if __name__ == "__main__":
    main()
