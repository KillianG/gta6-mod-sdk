"""Write-test: offset a float3 position in the running title, then sample it and related copies.
Usage: poke_pos.py ADDR DX DY DZ [WATCH_ADDR ...]"""
import ctypes
import ctypes.wintypes as wt
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc, k32  # noqa: E402

PROCESS_VM_WRITE = 0x0020
PROCESS_VM_OPERATION = 0x0008
k32.WriteProcessMemory.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t,
                                   ctypes.POINTER(ctypes.c_size_t)]


def f3(p, a):
    b = p.read(a, 12)
    return struct.unpack("<fff", b) if b else None


def main():
    addr = int(sys.argv[1], 16)
    dx, dy, dz = (float(v) for v in sys.argv[2:5])
    watch = [int(a, 16) for a in sys.argv[5:]]
    p = Proc()
    wh = k32.OpenProcess(PROCESS_VM_WRITE | PROCESS_VM_OPERATION, False, p.pid)
    x, y, z = f3(p, addr)
    new = struct.pack("<fff", x + dx, y + dy, z + dz)
    written = ctypes.c_size_t()
    ok = k32.WriteProcessMemory(wh, ctypes.c_void_p(addr), new, 12, ctypes.byref(written))
    print(f"write {addr:X}: ({x:.2f},{y:.2f},{z:.2f}) -> ({x + dx:.2f},{y + dy:.2f},{z + dz:.2f}) ok={ok}")
    for t in (0.05, 0.3, 1.0, 2.5):
        time.sleep(t)
        line = " ".join(f"{a:X}=({v[0]:.2f},{v[1]:.2f},{v[2]:.2f})" for a in [addr] + watch if (v := f3(p, a)))
        print(f"+{t:.2f}s {line}")


if __name__ == "__main__":
    main()
