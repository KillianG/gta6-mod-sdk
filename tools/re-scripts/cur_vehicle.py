"""Find where the title keeps the local player's current vehicle (build 6AF783D4). Read-only.

Usage: cur_vehicle.py [DEPTH]   (sit in a vehicle first; DEPTH default 1)

Takes the vehicle-pool entity nearest the player (must be within 4 m, i.e. the one we sit in) and
lists every place reachable from the player objects (info entity, ped from its handle, controller)
within DEPTH pointer hops that holds the vehicle's pointer (u64) or its handle (u32 at +0x9C).
Run it again on foot: fields that stop matching are the current-vehicle link.
"""
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc  # noqa: E402

SPAN = 0x2000
VEHICLE_POOL_RVA = 0x0ABBE7D0
LOCAL_PLAYER_RVA = 0x0AB56E38


def matrix_world(p, a):
    m = p.read(a + 0x40, 0x40)
    if not m:
        return None
    for i in range(3):
        r = struct.unpack_from("<3f", m, i * 16)
        if not 0.9 < math.sqrt(sum(t * t for t in r)) < 1.1:
            return None
    x, y, z = struct.unpack_from("<3f", m, 0x30)
    sx, sy = struct.unpack_from("<2h", m, 0x3C)
    return x + sx * 32, y + sy * 32, z


def nearest_vehicle(p, me):
    pool = p.u64(p.base + VEHICLE_POOL_RVA)
    items = p.u64(pool)
    size, cap = struct.unpack("<II", p.read(pool + 8, 8))
    here = matrix_world(p, me)
    best = None
    for i in range(cap):
        e = items + i * size
        v = p.u64(e)
        if not v or not (p.base <= v < p.base + p.size):
            continue
        w = matrix_world(p, e)
        if not w:
            continue
        d = math.dist(w, here)
        if best is None or d < best[0]:
            best = (d, e, p.u32(e + 0x9C))
    return best


def heap_like(p, v):
    return 0x10000 < v < 0x7FF000000000 and v % 8 == 0 and not (p.base <= v < p.base + p.size)


def main():
    depth = int(sys.argv[1]) if len(sys.argv) > 1 else 1
    p = Proc()
    info = p.u64(p.base + LOCAL_PLAYER_RVA)
    ped, _ = p.entity_from_handle(p.u32(info + 0x9C))
    ctrl = p.u64(info + 0x38)
    dist, veh, vh = nearest_vehicle(p, info)
    print(f"info {info:X}  ped {ped or 0:X}  controller {ctrl or 0:X}")
    print(f"nearest vehicle {veh:X} handle {vh:08X} at {dist:.1f} m")
    if dist > 4.0:
        sys.exit("not in a vehicle (nearest is more than 4 m away)")
    want_ptr = struct.pack("<Q", veh)
    want_h = struct.pack("<I", vh)
    seen = set()
    frontier = [(info, "info"), (ped, "ped"), (ctrl, "ctrl")]
    hits = 0
    for level in range(depth + 1):
        nxt = []
        for obj, path in frontier:
            if not obj or obj in seen or obj == veh:
                continue
            seen.add(obj)
            blob = None
            for size in (SPAN, 0x800, 0x200, 0x80):
                blob = p.read(obj, size)
                if blob:
                    break
            if not blob:
                continue
            for want, kind in ((want_ptr, "ptr"), (want_h, "handle")):
                i = blob.find(want)
                while i != -1:
                    if i % 4 == 0:
                        print(f"  {kind:6s} {path}+{i:X}   ({obj + i:X})")
                        hits += 1
                    i = blob.find(want, i + 1)
            if level < depth:
                for off in range(0, len(blob) - 7, 8):
                    v = struct.unpack_from("<Q", blob, off)[0]
                    if heap_like(p, v):
                        nxt.append((v, f"{path}+{off:X}>"))
        frontier = nxt
    print(f"{hits} hits in {len(seen)} objects")


if __name__ == "__main__":
    main()
