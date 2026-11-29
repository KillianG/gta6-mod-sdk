"""Read-only structure inspection of the running title.

  mem_tool.py dump ADDR LEN            -> qwords with pointer / float32 pair interpretation
  mem_tool.py snap NAME ADDR LEN       -> save bytes to snaps/NAME.bin (+ address)
  mem_tool.py diff A B [floats]        -> list dwords that differ between two snaps
  mem_tool.py ptrscan ADDR LEN DEPTH   -> follow heap pointers, report float triplets that look like world coords
  mem_tool.py datasnap NAME            -> snapshot the title's .data section
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
SNAPS = os.path.join(HERE, "snaps")
DATA_RVA, DATA_SIZE = 0x067E2000, 0x043EC398


def is_heap_ptr(v):
    return 0x10000 < v < 0x7FF000000000 and v % 8 == 0


def fmt_float(f):
    return f"{f:12.3f}" if abs(f) < 1e7 and (f == 0 or abs(f) > 1e-4) else "           ."


def cmd_dump(p, addr, length):
    data = p.read(addr, length)
    if data is None:
        print("unreadable")
        return
    for off in range(0, len(data), 8):
        q = struct.unpack_from("<Q", data, off)[0]
        f0, f1 = struct.unpack_from("<ff", data, off)
        tag = ""
        if p.base <= q < p.base + p.size:
            tag = f"image+{q - p.base:X}"
        elif is_heap_ptr(q):
            tag = "ptr"
        print(f"+{off:04X}  {q:016X}  {fmt_float(f0)} {fmt_float(f1)}  {tag}")


def save(name, addr, data):
    os.makedirs(SNAPS, exist_ok=True)
    with open(os.path.join(SNAPS, name + ".bin"), "wb") as f:
        f.write(struct.pack("<Q", addr))
        f.write(data)


def load(name):
    with open(os.path.join(SNAPS, name + ".bin"), "rb") as f:
        addr = struct.unpack("<Q", f.read(8))[0]
        return addr, f.read()


def cmd_snap(p, name, addr, length):
    data = p.read(addr, length)
    if data is None:
        # read page by page, zero-fill holes
        out = bytearray()
        for off in range(0, length, 0x1000):
            chunk = p.read(addr + off, min(0x1000, length - off))
            out += chunk if chunk else b"\0" * min(0x1000, length - off)
        data = bytes(out)
    save(name, addr, data)
    print(f"saved {name}: {len(data):X} bytes at {addr:X}")


def cmd_diff(a, b, floats_only, limit=400):
    addr, da = load(a)
    _, db = load(b)
    shown = 0
    for off in range(0, min(len(da), len(db)) - 3, 4):
        va, vb = da[off:off + 4], db[off:off + 4]
        if va == vb:
            continue
        fa, fb = struct.unpack("<f", va)[0], struct.unpack("<f", vb)[0]
        if floats_only and not (1e-3 < abs(fb) < 1e5 and 1e-3 < abs(fa) < 1e5):
            continue
        ia, ib = struct.unpack("<i", va)[0], struct.unpack("<i", vb)[0]
        print(f"{addr + off:X} (+{off:X})  f {fa:12.3f} -> {fb:12.3f}   i {ia} -> {ib}")
        shown += 1
        if shown >= limit:
            print("...")
            break
    print(f"{shown} differences shown")


def cmd_ptrscan(p, addr, length, depth, seen=None, path=""):
    seen = seen if seen is not None else set()
    if addr in seen or depth < 0:
        return
    seen.add(addr)
    data = p.read(addr, length)
    if data is None:
        return
    for off in range(0, len(data) - 11, 4):
        x, y, z = struct.unpack_from("<fff", data, off)
        if all(abs(v) < 20000 for v in (x, y, z)) and abs(x) > 1.0 and abs(y) > 1.0 and abs(z) > 0.01 \
                and all(v == v for v in (x, y, z)):
            print(f"{path}+{off:X}  ({x:.2f}, {y:.2f}, {z:.2f})")
    if depth == 0:
        return
    for off in range(0, len(data) - 7, 8):
        q = struct.unpack_from("<Q", data, off)[0]
        if is_heap_ptr(q) and not (p.base <= q < p.base + p.size):
            cmd_ptrscan(p, q, length, depth - 1, seen, f"{path}+{off:X}->")


def main():
    cmd = sys.argv[1]
    if cmd == "diff":
        cmd_diff(sys.argv[2], sys.argv[3], len(sys.argv) > 4 and sys.argv[4] == "floats")
        return
    p = Proc()
    if cmd == "dump":
        cmd_dump(p, int(sys.argv[2], 16), int(sys.argv[3], 0))
    elif cmd == "snap":
        cmd_snap(p, sys.argv[2], int(sys.argv[3], 16), int(sys.argv[4], 0))
    elif cmd == "datasnap":
        cmd_snap(p, sys.argv[2], p.base + DATA_RVA, DATA_SIZE)
    elif cmd == "ptrscan":
        cmd_ptrscan(p, int(sys.argv[2], 16), int(sys.argv[3], 0), int(sys.argv[4]))


if __name__ == "__main__":
    main()
