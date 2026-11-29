"""Teleport test: write entity matrix position, controller matrix position and capsule world position at once.

  tp3.py waypoint      -> target the map waypoint (ground Z + 1)
  tp3.py move DX DY DZ -> relative move
Validates every structure before writing; samples the result for 4 seconds.
"""
import ctypes
import math
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc, k32  # noqa: E402
import poke_pos  # noqa: E402,F401

LOCAL_PLAYER_RVA, WAYPOINT_RVA = 0x0AB56E38, 0x076CFCE0
SECTOR = 32.0


def matrix_world(p, a):
    b = p.read(a, 0x40)
    for i in range(3):
        r = struct.unpack_from("<3f", b, i * 16)
        n = math.sqrt(sum(v * v for v in r))
        if not 0.95 < n < 1.05:
            sys.exit(f"matrix at {a:X}: row {i} norm {n:.3f}; refusing")
    x, y, z = struct.unpack_from("<3f", b, 0x30)
    sx, sy = struct.unpack_from("<2h", b, 0x3C)
    return x + sx * SECTOR, y + sy * SECTOR, z


def state(p, e, c):
    ew = matrix_world(p, e + 0x40)
    cw = matrix_world(p, c + 0x50)
    cap = struct.unpack("<3f", p.read(c + 0x90, 12))
    return ew, cw, cap


def main():
    p = Proc()
    e = p.u64(p.base + LOCAL_PLAYER_RVA)
    c = p.u64(e + 0x38)
    ew, cw, cap = state(p, e, c)
    print(f"entity {ew[0]:.2f},{ew[1]:.2f},{ew[2]:.2f} | controller {cw[0]:.2f},{cw[1]:.2f},{cw[2]:.2f} | capsule {cap[0]:.2f},{cap[1]:.2f},{cap[2]:.2f}")
    if math.dist(ew[:2], cw[:2]) > 1.0 or math.dist(ew[:2], cap[:2]) > 1.0:
        sys.exit("controller/capsule not at the entity; refusing")
    if sys.argv[1] == "waypoint":
        wx, wy, wz = struct.unpack("<3f", p.read(p.base + WAYPOINT_RVA, 12))
        if wx == 0 and wy == 0:
            sys.exit("no waypoint")
        target = (wx, wy, wz + 1.0)
    else:
        dx, dy, dz = (float(v) for v in sys.argv[2:5])
        target = (ew[0] + dx, ew[1] + dy, ew[2] + dz)
    tx, ty, tz = target
    sx, sy = round(tx / SECTOR), round(ty / SECTOR)
    row = struct.pack("<3f2h", tx - sx * SECTOR, ty - sy * SECTOR, tz, sx, sy)
    cap_z = tz + (cap[2] - ew[2])
    wh = k32.OpenProcess(0x0020 | 0x0008, False, p.pid)
    k32.WriteProcessMemory(wh, ctypes.c_void_p(e + 0x70), row, 16, None)
    k32.WriteProcessMemory(wh, ctypes.c_void_p(c + 0x80), row, 16, None)
    k32.WriteProcessMemory(wh, ctypes.c_void_p(c + 0x90), struct.pack("<3f", tx, ty, cap_z), 12, None)
    k32.CloseHandle(wh)
    print(f"wrote target ({tx:.2f},{ty:.2f},{tz:.2f}) to entity, controller and capsule")
    for t in (0.1, 0.5, 1.0, 2.0, 4.0):
        time.sleep(t if t < 1 else 1.0)
        ew, cw, cap = state(p, e, c)
        print(f"+{t:.1f}s entity {ew[0]:.2f},{ew[1]:.2f} | controller {cw[0]:.2f},{cw[1]:.2f} | capsule {cap[0]:.2f},{cap[1]:.2f},{cap[2]:.2f}")


if __name__ == "__main__":
    main()
