"""Find float health/max-health candidates reachable from the local player objects.
Usage: health_scan.py [MAX] [DEPTH]   (MAX default 170.0)
Prints every 4-byte-aligned float == MAX in objects reachable within DEPTH pointer hops from the
player info and player ped, with the floats around it."""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc  # noqa: E402

SPAN = 0x1800


def main():
    target = float(sys.argv[1]) if len(sys.argv) > 1 else 170.0
    depth = int(sys.argv[2]) if len(sys.argv) > 2 else 2
    p = Proc()
    info = p.u64(p.base + 0x0AB56E38)
    ped, _ = p.entity_from_handle(p.u32(info + 0x9C))
    print(f"info {info:X} ped {ped:X}")
    want = struct.pack("<f", target)
    seen = set()
    frontier = [(info, "info"), (ped, "ped")]
    for level in range(depth + 1):
        nxt = []
        for obj, path in frontier:
            if obj in seen:
                continue
            seen.add(obj)
            blob = None
            for size in (SPAN, 0x800, 0x200, 0x80):
                blob = p.read(obj, size)
                if blob:
                    break
            if not blob:
                continue
            i = blob.find(want)
            while i != -1:
                if i % 4 == 0:
                    lo = max(0, i - 16)
                    around = [struct.unpack_from("<f", blob, o)[0] for o in range(lo, min(len(blob) - 3, i + 20), 4)]
                    txt = " ".join(f"{v:.6g}" for v in around)
                    print(f"{path}+{i:X} @ {obj + i:X}: [{txt}]")
                i = blob.find(want, i + 1)
            if level == depth:
                continue
            for off in range(0, min(len(blob), 0x400) - 7, 8):
                q = struct.unpack_from("<Q", blob, off)[0]
                if 0x10000 < q < 0x7FF000000000 and q % 8 == 0 and not (p.base <= q < p.base + p.size):
                    nxt.append((q, f"{path}+{off:X}"))
        frontier = nxt
    print(f"{len(seen)} objects searched")


if __name__ == "__main__":
    main()
