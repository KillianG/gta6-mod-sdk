"""Find stationary (parked) low cars (type 0, height <= MAX_H) with full physics, nearest first."""
import math
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc  # noqa: E402
from vehicles import matrix_world  # noqa: E402

MODEL_VT, FULL_CLASS = 0x063E5DE0, 0x06510AC0
MAX_H = float(sys.argv[1]) if len(sys.argv) > 1 else 1.40


def snapshot(p, items):
    out = {}
    for i in range(700):
        e = items + i * 0x100
        v = p.u64(e)
        if v != p.base + FULL_CLASS:
            continue
        mi = p.u64(e + 0x20)
        if not mi or p.u64(mi) != p.base + MODEL_VT or p.u32(mi + 0x1DC) != 0:
            continue
        mn = struct.unpack("<3f", p.read(mi + 0x30, 12))
        mx = struct.unpack("<3f", p.read(mi + 0x40, 12))
        h = mx[2] - mn[2]
        w = matrix_world(p, e)
        if w and h <= MAX_H:
            out[i] = (w, p.u32(mi + 0x58) & 0x3FFFFF, (mx[0] - mn[0], mx[1] - mn[1], h))
    return out


def main():
    p = Proc()
    items = p.u64(p.u64(p.base + 0x0ABBE7D0))
    px, py, _ = matrix_world(p, p.u64(p.base + 0x0AB56E38))
    a = snapshot(p, items)
    time.sleep(1.0)
    b = snapshot(p, items)
    rows = []
    for i, (w, model, dims) in b.items():
        if i in a and math.dist(a[i][0][:2], w[:2]) < 0.05:
            rows.append((math.dist(w[:2], (px, py)), i, model, dims))
    rows.sort()
    print(f"{len(rows)} parked low cars (<= {MAX_H} m):")
    for d, i, model, dims in rows[:12]:
        print(f"  {d:6.0f} m  slot {i:3d}  model {model}  {dims[0]:.2f} x {dims[1]:.2f} x {dims[2]:.2f}")


if __name__ == "__main__":
    main()
