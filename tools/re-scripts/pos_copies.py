"""Find copies of an entity's position reachable by pointers (depth N): sector-encoded rows with the same
sector tag, or world-space float triplets. Usage: pos_copies.py ENTITY DEPTH [SPAN]"""
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc  # noqa: E402


def main():
    root = int(sys.argv[1], 16)
    depth = int(sys.argv[2])
    span = int(sys.argv[3], 0) if len(sys.argv) > 3 else 0x200
    p = Proc()
    m = p.read(root + 0x70, 16)
    lx, ly, lz = struct.unpack_from("<3f", m)
    tag = m[12:16]
    sx, sy = struct.unpack_from("<2h", m, 12)
    wx, wy = lx + sx * 32, ly + sy * 32
    print(f"root {root:X} world ({wx:.2f},{wy:.2f},{lz:.2f}) sector ({sx},{sy})")
    seen = set()
    frontier = [(root, "e")]
    for level in range(depth + 1):
        nxt = []
        for obj, path in frontier:
            if obj in seen:
                continue
            seen.add(obj)
            blob = p.read(obj, span) or p.read(obj, 0x80)
            if not blob:
                continue
            for off in range(0, len(blob) - 15, 4):
                if blob[off + 12:off + 16] == tag:
                    x, y, z = struct.unpack_from("<3f", blob, off)
                    if math.dist((x, y), (lx, ly)) < 1.0 and (obj, off) != (root, 0x70):
                        print(f"  SECTOR {path}+{off:X} @{obj + off:X}  local ({x:.2f},{y:.2f},{z:.2f})")
                x, y, z = struct.unpack_from("<3f", blob, off)
                if math.dist((x, y), (wx, wy)) < 1.0 and abs(z - lz) < 5:
                    print(f"  WORLD  {path}+{off:X} @{obj + off:X}  ({x:.2f},{y:.2f},{z:.2f})")
            if level == depth:
                continue
            for off in range(0, len(blob) - 7, 8):
                q = struct.unpack_from("<Q", blob, off)[0]
                if 0x10000 < q < 0x7FF000000000 and q % 8 == 0 and not (p.base <= q < p.base + p.size):
                    nxt.append((q, f"{path}+{off:X}->"))
        frontier = nxt


if __name__ == "__main__":
    main()
