"""Show hash hits close to known text-table strings, with surrounding bytes."""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc  # noqa: E402

REC = struct.Struct("<QB3d")
HITS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "scan", "bensonhash.bin")


def main():
    p = Proc()
    data = open(HITS, "rb").read()
    hits = sorted(REC.unpack_from(data, o)[0] for o in range(0, len(data), REC.size))
    for s in (0x540036B6F, 0x540A4C81F, 0x1C2A916B6F):
        near = [a for a in hits if abs(a - s) < (96 << 20)]
        print(f"string {s:X}: {len(near)} hash hits within 96 MB")
        for a in near[:12]:
            ctx = p.read(a - 16, 48)
            sign = "+" if a > s else "-"
            print(f"   {a:X} (string {sign}{abs(a - s):X}): {ctx.hex(' ') if ctx else None}")


if __name__ == "__main__":
    main()
