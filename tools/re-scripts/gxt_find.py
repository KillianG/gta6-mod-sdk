"""Locate the text table entry for a label hash, given addresses where its string lives.
Usage: gxt_find.py HITS_FILE STRING_ADDR [STRING_ADDR...]"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc  # noqa: E402

REC = struct.Struct("<QB3d")


def main():
    data = open(sys.argv[1], "rb").read()
    strings = [int(a, 16) for a in sys.argv[2:]]
    p = Proc()
    for off in range(0, len(data), REC.size):
        a = REC.unpack_from(data, off)[0]
        nxt = p.read(a + 4, 4)
        if not nxt:
            continue
        v = struct.unpack("<I", nxt)[0]
        for s in strings:
            base = s - v
            if base <= a < s and s - base < (64 << 20):
                head = p.read(base, 16) or b""
                prev = p.read(a - 8, 8) or b""
                ph, po = struct.unpack("<II", prev) if len(prev) == 8 else (0, 0)
                print(f"entry {a:X}: hash 7A61B330 offset {v:#x} -> table base {base:X} (string {s:X}); "
                      f"header {head.hex(' ')}; previous entry hash {ph:08X} offset {po:#x}")


if __name__ == "__main__":
    main()
