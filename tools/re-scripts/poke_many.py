"""Write-test: offset several float3 positions at once, then sample them.
Usage: poke_many.py DX DY DZ ADDR [ADDR ...]"""
import ctypes
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc, k32  # noqa: E402
import poke_pos  # noqa: E402,F401  (sets WriteProcessMemory argtypes)


def main():
    dx, dy, dz = (float(v) for v in sys.argv[1:4])
    addrs = [int(a, 16) for a in sys.argv[4:]]
    p = Proc()
    wh = k32.OpenProcess(0x0020 | 0x0008, False, p.pid)
    before = {a: struct.unpack("<fff", p.read(a, 12)) for a in addrs}
    written = ctypes.c_size_t()
    for a, (x, y, z) in before.items():
        k32.WriteProcessMemory(wh, ctypes.c_void_p(a), struct.pack("<fff", x + dx, y + dy, z + dz), 12,
                               ctypes.byref(written))
    print("wrote", len(addrs), "copies")
    for t in (0.05, 0.3, 1.0, 2.5):
        time.sleep(t)
        vals = [struct.unpack("<fff", p.read(a, 12)) for a in addrs]
        moved = sum(1 for (x, _, _), a in zip(vals, addrs) if abs(x - before[a][0] - dx) < 0.5)
        print(f"+{t:.2f}s {moved}/{len(addrs)} still at the new X; transform x={vals[0][0]:.2f}")


if __name__ == "__main__":
    main()
