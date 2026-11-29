"""Player entity position, sector-encoded (build 6AF783D4). Resolves the entity itself; no raw addresses.

  player_pos.py get                 -> world position
  player_pos.py move DX DY DZ       -> offset the player by a world delta (validated write), then sample
  player_pos.py set X Y Z           -> place the player at a world position (validated write), then sample

Entity = *(image + 0x0AB56E38). Matrix at +0x40 (rows of 16 bytes); position row at +0x70:
float local x, y, z at +0x70/+0x74/+0x78, int16 sector x/y at +0x7C/+0x7E; world = local + sector * 32.
"""
import ctypes
import math
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc, k32  # noqa: E402
import poke_pos  # noqa: E402,F401  (WriteProcessMemory argtypes)

LOCAL_PLAYER_RVA = 0x0AB56E38
MATRIX = 0x40
POSITION = 0x70
SECTOR = 32.0


def entity(p):
    e = p.u64(p.base + LOCAL_PLAYER_RVA)
    if not e:
        sys.exit("no local player entity (not in game?)")
    return e


def read_state(p, e):
    blob = p.read(e + MATRIX, 0x40)
    rows = [struct.unpack_from("<3f", blob, i * 16) for i in range(3)]
    for r in rows:
        n = math.sqrt(sum(v * v for v in r))
        if not 0.95 < n < 1.05:
            sys.exit(f"rotation row not unit length ({n:.3f}); refusing to touch this object")
    x, y, z = struct.unpack_from("<3f", blob, 0x30)
    sx, sy = struct.unpack_from("<2h", blob, 0x3C)
    return (x, y, z, sx, sy)


def world(state):
    x, y, z, sx, sy = state
    return (x + sx * SECTOR, y + sy * SECTOR, z)


def write_world(p, e, wx, wy, wz):
    sx, sy = round(wx / SECTOR), round(wy / SECTOR)
    lx, ly = wx - sx * SECTOR, wy - sy * SECTOR
    wh = k32.OpenProcess(0x0020 | 0x0008, False, p.pid)
    payload = struct.pack("<3f2h", lx, ly, wz, sx, sy)
    ok = k32.WriteProcessMemory(wh, ctypes.c_void_p(e + POSITION), payload, len(payload), None)
    k32.CloseHandle(wh)
    print(f"wrote entity+0x70: local ({lx:.2f},{ly:.2f},{wz:.2f}) sector ({sx},{sy}) ok={ok}")


def read_entity_quiet(p):
    return entity(p)


def write_world_quiet(p, e, wx, wy, wz):
    sx, sy = round(wx / SECTOR), round(wy / SECTOR)
    payload = struct.pack("<3f2h", wx - sx * SECTOR, wy - sy * SECTOR, wz, sx, sy)
    wh = k32.OpenProcess(0x0020 | 0x0008, False, p.pid)
    k32.WriteProcessMemory(wh, ctypes.c_void_p(e + POSITION), payload, len(payload), None)
    k32.CloseHandle(wh)


def main():
    p = Proc()
    e = entity(p)
    s = read_state(p, e)
    wx, wy, wz = world(s)
    print(f"entity {e:X} world ({wx:.2f}, {wy:.2f}, {wz:.2f})  local ({s[0]:.2f},{s[1]:.2f},{s[2]:.2f}) sector ({s[3]},{s[4]})")
    cmd = sys.argv[1] if len(sys.argv) > 1 else "get"
    if cmd == "get":
        return
    if cmd == "waypoint":
        bx, by, bz = struct.unpack("<3f", p.read(p.base + 0x076CFCE0, 12))
        print(f"waypoint ({bx:.2f}, {by:.2f}, {bz:.2f})")
        if bx == 0.0 and by == 0.0:
            sys.exit("no waypoint set")
        target = (bx, by, bz + 1.0)
        hold = float(sys.argv[2]) if len(sys.argv) > 2 else 3.0
        end = time.time() + hold
        while time.time() < end:  # pin the player while collision streams in
            write_world(p, read_entity_quiet(p), *target) if False else write_world_quiet(p, e, *target)
            time.sleep(0.05)
        print(f"held {hold:.1f}s at target")
    else:
        a, b, c = (float(v) for v in sys.argv[2:5])
        target = (wx + a, wy + b, wz + c) if cmd == "move" else (a, b, c)
        write_world(p, e, *target)
    for t in (0.05, 0.3, 1.0, 2.5):
        time.sleep(t)
        cx, cy, cz = world(read_state(p, e))
        print(f"+{t:.2f}s world ({cx:.2f}, {cy:.2f}, {cz:.2f})")


if __name__ == "__main__":
    main()
