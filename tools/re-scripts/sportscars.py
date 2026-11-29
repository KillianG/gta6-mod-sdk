"""List loaded vehicle models with bounding-box dimensions, lowest first, plus nearby instances of each."""
import collections
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc  # noqa: E402
from vehicles import matrix_world  # noqa: E402

MODEL_VT = 0x063E5DE0


def main():
    p = Proc()
    b = p.base
    pool = p.u64(b + 0x0ABBE7D0)
    items = p.u64(pool)
    me = p.u64(b + 0x0AB56E38)
    px, py, pz = matrix_world(p, me)
    by_model = collections.defaultdict(list)
    for i in range(700):
        e = items + i * 0x100
        v = p.u64(e)
        if not v or not (b <= v < b + p.size):
            continue
        mi = p.u64(e + 0x20)
        if not mi or p.u64(mi) != b + MODEL_VT:
            continue
        w = matrix_world(p, e)
        if w:
            by_model[mi].append((math.dist(w[:2], (px, py)), i, e, v - b, w))
    rows = []
    for mi, inst in by_model.items():
        mn = struct.unpack("<3f", p.read(mi + 0x30, 12))
        mx = struct.unpack("<3f", p.read(mi + 0x40, 12))
        dims = (mx[0] - mn[0], mx[1] - mn[1], mx[2] - mn[2])
        mid = p.u32(mi + 0x58)
        vtype = p.u32(mi + 0x1DC)
        rows.append((dims[2], dims, mid, vtype, sorted(inst)))
    rows.sort()
    print(f"player ({px:.0f},{py:.0f}); {len(rows)} loaded vehicle models (width x length x height):")
    for h, dims, mid, vtype, inst in rows:
        near = inst[0]
        print(f"  model {mid & 0x3FFFFF:6d} type {vtype:2d}  {dims[0]:.2f} x {dims[1]:.2f} x {dims[2]:.2f} m  "
              f"{len(inst)} in world, nearest {near[0]:.0f} m (slot {near[1]}, class image+{near[3]:X})")


if __name__ == "__main__":
    main()
