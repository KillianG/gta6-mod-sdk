"""Snapshot/diff the floats of the player's current vehicle to find its health. Read-only.

  veh_snap.py snap OUT [DEPTH]   floats in 1..100000 in objects reachable from the vehicle the player
                                 sits in (nearest pool entity), skipping the shared model info (+0x20)
  veh_snap.py diff IN            re-read them; print the ones that went down (damage the car between)
"""
import math
import os
import pickle
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc  # noqa: E402
from cur_vehicle import nearest_vehicle  # noqa: E402

SPAN = 0x2000


def heap_like(p, v):
    return 0x10000 < v < 0x7FF000000000 and v % 8 == 0 and not (p.base <= v < p.base + p.size)


def snap(p, out, depth):
    info = p.u64(p.base + 0x0AB56E38)
    dist, veh, handle = nearest_vehicle(p, info)
    if dist > 4.0:
        sys.exit(f"not in a vehicle (nearest {dist:.1f} m)")
    print(f"vehicle {veh:X} handle {handle:08X}")
    skip = {p.u64(veh + 0x20)}  # model info: per-model constants
    seen = set()
    frontier = [(veh, "veh", 0x100)]
    values = {}
    for level in range(depth + 1):
        nxt = []
        for obj, path, span in frontier:
            if obj in seen or obj in skip:
                continue
            seen.add(obj)
            blob = None
            for size in (span, 0x800, 0x200, 0x80):
                blob = p.read(obj, size)
                if blob:
                    break
            if not blob:
                continue
            for off in range(0, len(blob) - 3, 4):
                f = struct.unpack_from("<f", blob, off)[0]
                if 1.0 <= f <= 100000.0 and obj + off not in values:
                    values[obj + off] = (f, f"{path}+{off:X}")
            if level < depth:
                for off in range(0, len(blob) - 7, 8):
                    v = struct.unpack_from("<Q", blob, off)[0]
                    if heap_like(p, v):
                        nxt.append((v, f"{path}+{off:X}>", SPAN))
        frontier = nxt
    with open(out, "wb") as fh:
        pickle.dump({"veh": veh, "values": values}, fh)
    print(f"{len(values)} floats in {len(seen)} objects -> {out}")


def diff(p, src):
    with open(src, "rb") as fh:
        data = pickle.load(fh)
    rows = []
    for addr, (before, path) in data["values"].items():
        b = p.read(addr, 4)
        if not b:
            continue
        now = struct.unpack("<f", b)[0]
        if math.isfinite(now) and 0.0 <= now < before - 0.01:
            rows.append((before - now, addr, before, now, path))
    rows.sort(key=lambda r: (r[4].count(">"), r[1]))
    for drop, addr, before, now, path in rows[:120]:
        print(f"  {path:28s} {addr:X}  {before:10.2f} -> {now:10.2f}")
    print(f"{len(rows)} decreased")


def main():
    p = Proc()
    if sys.argv[1] == "snap":
        snap(p, sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 2)
    else:
        diff(p, sys.argv[2])


if __name__ == "__main__":
    main()
