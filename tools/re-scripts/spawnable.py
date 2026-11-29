"""Show the spawn pre-check fields for every vehicle model present in the pool:
load state [mi+0x99]&7 (5 = loaded), flags [mi+0x84], dimensions, nearest distance."""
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
    items = p.u64(p.u64(b + 0x0ABBE7D0))
    px, py, _ = matrix_world(p, p.u64(b + 0x0AB56E38))
    models = collections.defaultdict(list)
    for i in range(700):
        e = items + i * 0x100
        v = p.u64(e)
        if not v or not (b <= v < b + p.size):
            continue
        mi = p.u64(e + 0x20)
        if mi and p.u64(mi) == b + MODEL_VT:
            w = matrix_world(p, e)
            models[mi].append(math.dist(w[:2], (px, py)) if w else 1e9)
    states = collections.Counter()
    rows = []
    for mi, dists in models.items():
        state = p.read(mi + 0x99, 1)[0] & 7
        flags = p.read(mi + 0x84, 1)[0]
        mn = struct.unpack("<3f", p.read(mi + 0x30, 12))
        mx = struct.unpack("<3f", p.read(mi + 0x40, 12))
        states[state] += 1
        rows.append((state != 5, min(dists), p.u32(mi + 0x58) & 0x3FFFFF, p.u32(mi + 0x1DC), state, flags,
                     (mx[0] - mn[0], mx[1] - mn[1], mx[2] - mn[2])))
    rows.sort()
    print(f"load states among {len(rows)} models in the world: {dict(states)}")
    for _, d, idx, vtype, state, flags, dims in rows[:40]:
        print(f"  model {idx:6d} type {vtype:2d} state {state} flags {flags:#04x} traffic-ok {bool(flags & 8)} "
              f"{dims[0]:.2f}x{dims[1]:.2f}x{dims[2]:.2f}  nearest {d:.0f} m")


if __name__ == "__main__":
    main()
