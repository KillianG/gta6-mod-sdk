"""Which vehicle models pass the title's spawn asset check (0x144E91330 for flags&7 == 1)?"""
import collections
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc  # noqa: E402
from vehicles import matrix_world  # noqa: E402

MODEL_VT = 0x063E5DE0
TABLES = {1: 0x0A92E8A0, 2: 0x0A92E7D0}


def resident(p, mi):
    flags = p.read(mi + 0x84, 1)[0]
    kind = flags & 7
    if kind not in TABLES:
        return None, flags
    t = p.base + TABLES[kind]
    idx = p.u32(mi + 0x58) & 0x3FFFFF
    bitmap = p.u64(t + 0x60)
    bit = p.read(bitmap + (idx >> 3), 1)
    if not bit or not (bit[0] >> (idx & 7)) & 1:
        return False, flags
    entry = p.u64(t + 0x38) + idx * p.u32(t + 0x40)
    ptr = p.u64(entry)
    if not ptr:
        return False, flags
    if kind == 1:
        return bool(p.u64(ptr + 0x18)), flags
    return True, flags


def main():
    p = Proc()
    b = p.base
    items = p.u64(p.u64(b + 0x0ABBE7D0))
    px, py, _ = matrix_world(p, p.u64(b + 0x0AB56E38))
    near = collections.defaultdict(lambda: 1e9)
    full = collections.Counter()
    for i in range(700):
        e = items + i * 0x100
        v = p.u64(e)
        if not v or not (b <= v < b + p.size):
            continue
        mi = p.u64(e + 0x20)
        if mi and p.u64(mi) == b + MODEL_VT:
            w = matrix_world(p, e)
            if w:
                near[mi] = min(near[mi], math.dist(w[:2], (px, py)))
            if v - b != 0x066C7160:
                full[mi] += 1
    ok, bad = [], 0
    for mi, d in near.items():
        res, flags = resident(p, mi)
        if res:
            mn = struct.unpack("<3f", p.read(mi + 0x30, 12))
            mx = struct.unpack("<3f", p.read(mi + 0x40, 12))
            ok.append((d, p.u32(mi + 0x58) & 0x3FFFFF, p.u32(mi + 0x1DC), full[mi],
                       (mx[0] - mn[0], mx[1] - mn[1], mx[2] - mn[2])))
        else:
            bad += 1
    ok.sort()
    print(f"{len(ok)} spawnable (resident) models, {bad} refused:")
    for d, idx, vtype, nfull, dims in ok:
        print(f"  model {idx:6d} type {vtype:2d}  {dims[0]:.2f} x {dims[1]:.2f} x {dims[2]:.2f} m  "
              f"nearest {d:.0f} m  full-detail instances {nfull}")


if __name__ == "__main__":
    main()
