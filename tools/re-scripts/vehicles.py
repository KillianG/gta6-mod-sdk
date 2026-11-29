"""List vehicles in the title's vehicle pool (image+0xABBE7D0), nearest to the player first."""
import collections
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
        if not 0.9 < n < 1.1:
            return None
    x, y, z = struct.unpack_from("<3f", m, 0x30)
    sx, sy = struct.unpack_from("<2h", m, 0x3C)
    return x + sx * 32, y + sy * 32, z


def main():
    p = Proc()
    b = p.base
    pool = p.u64(b + 0x0ABBE7D0)
    items = p.u64(pool)
    size, cap = struct.unpack("<II", p.read(pool + 8, 8))
    meta = p.u64(pool + 0x28)
    flags = p.read(meta, cap) or b""
    me = p.u64(b + 0x0AB56E38)
    px, py, pz = matrix_world(p, me)
    rows = []
    vts = collections.Counter()
    for i in range(cap):
        e = items + i * size
        v = p.u64(e)
        if not v or not (b <= v < b + p.size):
            continue
        w = matrix_world(p, e)
        if not w:
            continue
        vts[v - b] += 1
        rows.append((math.dist((w[0], w[1]), (px, py)), i, e, v - b, w, flags[i] if i < len(flags) else None,
                     p.u32(e + 0x9C)))
    rows.sort()
    print(f"player ({px:.1f},{py:.1f},{pz:.1f}); vehicle pool {pool:X} items {items:X} size {size:#x} cap {cap}; "
          f"{len(rows)} live vehicles")
    print("vtables:", {f"image+{k:X}": n for k, n in vts.most_common()})
    for dist, i, e, vt, w, fl, h in rows[:15]:
        print(f"  {dist:7.1f} m  slot {i:3d}  {e:X}  vtable image+{vt:X}  flag {fl}  handle {h:08X}  "
              f"({w[0]:.1f},{w[1]:.1f},{w[2]:.1f})")


if __name__ == "__main__":
    main()
