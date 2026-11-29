"""Bulk-read the model registry, then find where vehicle entities reference their model info."""
import collections
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc  # noqa: E402
from models import BITMAP, TABLE, STRIDE, vehicles  # noqa: E402

MAX_INDEX = 1 << 20


def main():
    p = Proc()
    bitmap = p.read(p.u64(p.base + BITMAP), MAX_INDEX // 8)
    table_base = p.u64(p.base + TABLE)
    stride = p.u32(p.base + STRIDE)
    infos = {}
    chunk = 1 << 16
    for start in range(0, MAX_INDEX, chunk):
        data = p.read(table_base + start * stride, chunk * stride)
        if not data:
            break
        for i in range(chunk):
            idx = start + i
            if bitmap and idx // 8 < len(bitmap) and (bitmap[idx // 8] >> (idx & 7)) & 1:
                ptr = struct.unpack_from("<Q", data, i * stride)[0]
                if ptr:
                    infos[ptr] = idx
    print(f"{len(infos)} registered model infos")
    vs = vehicles(p)
    direct = collections.Counter()
    indirect = collections.Counter()
    for _, e, _ in vs[:150]:
        blob = p.read(e, 0x100)
        for off in range(0, 0x100, 8):
            q = struct.unpack_from("<Q", blob, off)[0]
            if q in infos:
                direct[off] += 1
            elif 0x10000 < q < 0x7FF000000000 and q % 8 == 0:
                sub = p.read(q, 0x80)
                if sub:
                    for so in range(0, 0x80, 8):
                        if struct.unpack_from("<Q", sub, so)[0] in infos:
                            indirect[(off, so)] += 1
    print("direct model-info pointers at entity offsets:", direct.most_common(5))
    print("one hop (entity off -> sub off):", indirect.most_common(5))
    vt_count = collections.Counter()
    for ptr, idx in list(infos.items()):
        vt = p.u64(ptr)
        if vt:
            vt_count[vt - p.base] += 1
    print("model info vtables:", [(f"image+{k:X}", n) for k, n in vt_count.most_common(12)])


if __name__ == "__main__":
    main()
