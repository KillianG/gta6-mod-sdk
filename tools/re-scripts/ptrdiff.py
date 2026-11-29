"""Compare two struct snapshots qword by qword; report fields that became/changed pointers.
Usage: ptrdiff.py BEFORE AFTER"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc  # noqa: E402
from mem_tool import load  # noqa: E402


def heap(v):
    return 0x10000 < v < 0x7FF000000000 and v % 8 == 0


def main():
    addr, a = load(sys.argv[1])
    _, b = load(sys.argv[2])
    p = Proc()
    for off in range(0, min(len(a), len(b)) - 7, 8):
        qa = struct.unpack_from("<Q", a, off)[0]
        qb = struct.unpack_from("<Q", b, off)[0]
        if qa == qb:
            continue
        if heap(qb) or heap(qa):
            vt = p.u64(qb) if heap(qb) else None
            tag = f" -> vtable image+{vt - p.base:X}" if vt and p.base <= vt < p.base + p.size else ""
            print(f"+{off:04X}: {qa:016X} -> {qb:016X}{tag}")


if __name__ == "__main__":
    main()
