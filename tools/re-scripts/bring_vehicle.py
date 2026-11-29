"""Bring a vehicle from the vehicle pool in front of the player (test). Usage: bring_vehicle.py SLOT [DISTANCE]"""
import ctypes
import math
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc, k32  # noqa: E402
import poke_pos  # noqa: E402,F401

SECTOR = 32.0


def matrix(p, a):
    m = p.read(a, 0x40)
    rows = [struct.unpack_from("<3f", m, i * 16) for i in range(3)]
    for r in rows:
        n = math.sqrt(sum(t * t for t in r))
        if not 0.9 < n < 1.1:
            sys.exit(f"matrix at {a:X} invalid (row norm {n:.3f})")
    x, y, z = struct.unpack_from("<3f", m, 0x30)
    sx, sy = struct.unpack_from("<2h", m, 0x3C)
    return rows, (x + sx * SECTOR, y + sy * SECTOR, z)


def main():
    slot = int(sys.argv[1])
    distance = float(sys.argv[2]) if len(sys.argv) > 2 else 7.0
    p = Proc()
    b = p.base
    pool = p.u64(b + 0x0ABBE7D0)
    items = p.u64(pool)
    v = items + slot * 0x100
    ctl = p.u64(v + 0x38)
    me = p.u64(b + 0x0AB56E38)
    prow, ppos = matrix(p, me + 0x40)
    vrow, vpos = matrix(p, v + 0x40)
    _, cpos = matrix(p, ctl + 0x50)
    com = struct.unpack("<3f", p.read(ctl + 0x90, 12))
    extra = struct.unpack("<3f", p.read(ctl + 0x160, 12))
    print(f"player ({ppos[0]:.1f},{ppos[1]:.1f},{ppos[2]:.1f}) forward {tuple(round(t, 2) for t in prow[1])}")
    print(f"vehicle slot {slot} {v:X} at ({vpos[0]:.1f},{vpos[1]:.1f},{vpos[2]:.1f}); ctl {ctl:X} com {com} extra {extra}")
    if math.dist(vpos[:2], cpos[:2]) > 1.0 or math.dist(vpos[:2], com[:2]) > 4.0:
        sys.exit("vehicle physics component not at the vehicle; refusing")
    fx, fy = prow[1][0], prow[1][1]
    norm = math.hypot(fx, fy) or 1.0
    tx, ty, tz = ppos[0] + fx / norm * distance, ppos[1] + fy / norm * distance, ppos[2] + 0.5
    sx, sy = round(tx / SECTOR), round(ty / SECTOR)
    row = struct.pack("<3f2h", tx - sx * SECTOR, ty - sy * SECTOR, tz, sx, sy)
    dx, dy, dz = tx - vpos[0], ty - vpos[1], tz - vpos[2]
    wh = k32.OpenProcess(0x0028, False, p.pid)
    k32.WriteProcessMemory(wh, ctypes.c_void_p(v + 0x70), row, 16, None)
    k32.WriteProcessMemory(wh, ctypes.c_void_p(ctl + 0x80), row, 16, None)
    k32.WriteProcessMemory(wh, ctypes.c_void_p(ctl + 0x90), struct.pack("<3f", com[0] + dx, com[1] + dy, com[2] + dz), 12, None)
    if math.dist(extra[:2], vpos[:2]) < 1.0:
        k32.WriteProcessMemory(wh, ctypes.c_void_p(ctl + 0x160), struct.pack("<3f", tx, ty, tz), 12, None)
    k32.CloseHandle(wh)
    print(f"moved vehicle to ({tx:.1f},{ty:.1f},{tz:.1f})")
    for t in (0.2, 1.0, 2.0, 4.0):
        time.sleep(t if t < 1 else 1.0)
        _, now = matrix(p, v + 0x40)
        print(f"+{t:.1f}s vehicle ({now[0]:.1f},{now[1]:.1f},{now[2]:.2f})  {math.dist(now[:2], (tx, ty)):.2f} m from target")


if __name__ == "__main__":
    main()
