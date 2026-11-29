"""Collect name (+0x118) and maker (+0x11C) label hashes for every registered vehicle model."""
import json
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc  # noqa: E402
from models import BITMAP, TABLE, STRIDE  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
MODEL_VT = 0x063E5DE0


def main():
    p = Proc()
    b = p.base
    bitmap = p.read(p.u64(b + BITMAP), (1 << 20) // 8)
    table = p.u64(b + TABLE)
    stride = p.u32(b + STRIDE)
    data = p.read(table, (1 << 20) * stride)
    models = []
    for idx in range(len(data) // stride):
        if not (bitmap[idx // 8] >> (idx & 7)) & 1:
            continue
        mi = struct.unpack_from("<Q", data, idx * stride)[0]
        if not mi or p.u64(mi) != b + MODEL_VT:
            continue
        mn = struct.unpack("<3f", p.read(mi + 0x30, 12))
        mx = struct.unpack("<3f", p.read(mi + 0x40, 12))
        models.append({
            "index": idx,
            "id": p.u32(mi + 0x5C),
            "name_hash": p.u32(mi + 0x118),
            "maker_hash": p.u32(mi + 0x11C),
            "type": p.u32(mi + 0x1DC),
            "dims": [round(mx[i] - mn[i], 2) for i in range(3)],
        })
    with open(os.path.join(HERE, "vehicle_models.json"), "w") as f:
        json.dump(models, f, indent=1)
    hashes = sorted({m["name_hash"] for m in models} | {m["maker_hash"] for m in models} - {0})
    with open(os.path.join(HERE, "label_hashes.txt"), "w") as f:
        f.write("\n".join(f"{h:08X}" for h in hashes))
    print(f"{len(models)} vehicle models, {len(hashes)} distinct label hashes")


if __name__ == "__main__":
    main()
