"""Find adjacent world-range float pairs (x,y) that changed both when the waypoint was placed and moved.
Usage: wppairs.py NOISE_A NOISE_B PLACED MOVED"""
import os
import struct
import sys

SNAPS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "snaps")


def load(name):
    with open(os.path.join(SNAPS, name + ".bin"), "rb") as f:
        f.read(8)
        return f.read()


def world(v):
    return 30 < abs(v) < 15000


def main():
    a, b, c, d = (load(n) for n in sys.argv[1:5])
    hits = []
    for i in range(0, len(c) - 11, 4):
        if a[i:i + 8] != b[i:i + 8]:
            continue  # noisy before any waypoint action
        bx, by = struct.unpack_from("<2f", b, i)
        cx, cy = struct.unpack_from("<2f", c, i)
        dx, dy = struct.unpack_from("<2f", d, i)
        if not (world(cx) and world(cy) and world(dx) and world(dy)):
            continue
        if (cx, cy) == (bx, by) or (dx, dy) == (cx, cy):
            continue
        if abs(dx - cx) < 50 and abs(dy - cy) < 50:
            continue  # the waypoint was moved far
        hits.append((i, (bx, by), (cx, cy), (dx, dy), struct.unpack_from("<f", d, i + 8)[0]))
    print(f"{len(hits)} pairs")
    for i, before, placed, moved, z in hits[:60]:
        print(f"RVA {0x067E2000 + i:08X}  before ({before[0]:.1f},{before[1]:.1f})  placed ({placed[0]:.1f},{placed[1]:.1f})"
              f"  moved ({moved[0]:.1f},{moved[1]:.1f})  next={z:.2f}")


if __name__ == "__main__":
    main()
