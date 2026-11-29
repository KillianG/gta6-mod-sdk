"""Model registry helpers (build 6AF783D4).

  models.py field         -> find which vehicle-entity dword is the model index (consistent across vehicles)
  models.py list          -> count registered model infos by vehicle type (+0x1DC) and vtable
"""
import collections
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc  # noqa: E402

BITMAP, TABLE, STRIDE = 0x076D5CC0, 0x076D5C98, 0x076D5CA0


class Registry:
    def __init__(self, p):
        self.p = p
        self.bitmap = p.u64(p.base + BITMAP)
        self.table = p.u64(p.base + TABLE)
        self.stride = p.u32(p.base + STRIDE)

    def lookup(self, idx):
        idx &= 0x3FFFFF
        if idx == 0x3FFFFF:
            return None
        byte = self.p.read(self.bitmap + (idx >> 3), 1)
        if not byte or not (byte[0] >> (idx & 7)) & 1:
            return None
        return self.p.u64(self.table + idx * self.stride)


def vehicles(p):
    pool = p.u64(p.base + 0x0ABBE7D0)
    items = p.u64(pool)
    out = []
    for i in range(700):
        e = items + i * 0x100
        v = p.u64(e)
        if v and p.base <= v < p.base + p.size:
            out.append((i, e, v - p.base))
    return out


def main():
    p = Proc()
    reg = Registry(p)
    print(f"registry bitmap {reg.bitmap:X} table {reg.table:X} stride {reg.stride:#x}")
    vs = vehicles(p)
    if sys.argv[1] == "field":
        scores = collections.Counter()
        for _, e, _ in vs[:120]:
            blob = p.read(e, 0x100)
            for off in range(0, 0x100, 4):
                d = struct.unpack_from("<I", blob, off)[0]
                mi = reg.lookup(d) if d & 0x3FFFFF else None
                if mi:
                    vt = p.read(mi + 0x1DC, 4)
                    if vt and struct.unpack("<I", vt)[0] <= 14:
                        scores[off] += 1
        print("entity offsets whose dword resolves to a vehicle model info:", scores.most_common(6))
    elif sys.argv[1] == "list":
        off = int(sys.argv[2], 16)
        seen = collections.Counter()
        for _, e, cls in vs:
            idx = p.u32(e + off) & 0x3FFFFF
            seen[(idx, cls)] += 1
        print(f"{len(seen)} distinct (model, class) in the world:")
        for (idx, cls), n in seen.most_common(40):
            mi = reg.lookup(idx)
            vtype = p.u32(mi + 0x1DC) if mi else None
            print(f"  model {idx:6d}  class image+{cls:X}  type {vtype}  x{n}  info {mi:X}" if mi else f"  {idx} ?")


if __name__ == "__main__":
    main()
