"""Vehicle model infos: class vtables, the player's car model, and every registered vehicle model."""
import collections
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc  # noqa: E402
from models import BITMAP, TABLE, STRIDE, vehicles  # noqa: E402


def main():
    p = Proc()
    b = p.base
    vs = vehicles(p)
    vt_models = collections.Counter()
    for _, e, _ in vs:
        mi = p.u64(e + 0x20)
        vt_models[p.u64(mi) - b] += 1
    print("vehicle model-info vtables in the world:", [(f"image+{k:X}", n) for k, n in vt_models.most_common()])
    car = p.u64(p.u64(b + 0x0ABBE7D0)) + 410 * 0x100
    mi = p.u64(car + 0x20)
    print(f"player car {car:X} model info {mi:X}")
    blob = p.read(mi, 0x240)
    for off in range(0, 0x240, 8):
        q = struct.unpack_from("<Q", blob, off)[0]
        lo, hi = struct.unpack_from("<II", blob, off)
        tag = f"image+{q - b:X}" if b <= q < b + p.size else ""
        print(f"  +{off:03X} {q:016X}  u32 {lo:08X} {hi:08X} {tag}")
    # all registered models with a vehicle model-info vtable
    vehicle_vts = set(vt_models)
    bitmap = p.read(p.u64(b + BITMAP), (1 << 20) // 8)
    table = p.u64(b + TABLE)
    stride = p.u32(b + STRIDE)
    found = []
    data = p.read(table, (1 << 20) * stride) or b""
    for idx in range(min(len(data) // stride, 1 << 20)):
        if not (bitmap[idx // 8] >> (idx & 7)) & 1:
            continue
        ptr = struct.unpack_from("<Q", data, idx * stride)[0]
        if ptr and (p.u64(ptr) or 0) - b in vehicle_vts:
            found.append((idx, ptr))
    print(f"{len(found)} registered vehicle models; first: {[(i, hex(x)) for i, x in found[:8]]}")
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "vehicle_models.txt"), "w") as f:
        for idx, ptr in found:
            f.write(f"{idx} {ptr:X} {p.u32(ptr + 0x1DC)}\n")


if __name__ == "__main__":
    main()
