"""Read the title's entity pool table (image+0xABBE7C0, 32 slots) and dump the vehicle pool header."""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc  # noqa: E402

TABLE = 0x0ABBE7C0


def main():
    p = Proc()
    b = p.base
    for i in range(32):
        ptr = p.u64(b + TABLE + i * 8)
        if not ptr:
            continue
        h = p.read(ptr, 64)
        if not h:
            continue
        items, = struct.unpack_from("<Q", h, 0)
        isz, cap = struct.unpack_from("<II", h, 8)
        meta, = struct.unpack_from("<Q", h, 40)
        mask, = struct.unpack_from("<I", h, 48)
        print(f"[{i:2d}] RVA {TABLE + i * 8:08X} pool {ptr:X} items {items:X} itemsize {isz:#x} cap {cap} "
              f"meta {meta:X} mask {mask:#x} type {h[56]}")
    vp = p.u64(b + 0x0ABBE7D0)
    d = p.read(vp, 0x60)
    print("vehicle pool header:")
    for o in range(0, 0x60, 8):
        print(f"  +{o:02X} {struct.unpack_from('<Q', d, o)[0]:016X}")


if __name__ == "__main__":
    main()
