"""Find the cheat menu's descriptor template / spawn buffers inside CheatMenuMod.dll and show key fields."""
import ctypes
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc, k32, MODULEENTRY32W, TH32CS_SNAPMODULE, TH32CS_SNAPMODULE32  # noqa: E402


def module(pid, name):
    snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid)
    e = MODULEENTRY32W()
    e.dwSize = ctypes.sizeof(e)
    ok = k32.Module32FirstW(snap, ctypes.byref(e))
    found = None
    while ok:
        if e.szModule.lower() == name.lower():
            found = (e.modBaseAddr, e.modBaseSize)
        ok = k32.Module32NextW(snap, ctypes.byref(e))
    k32.CloseHandle(snap)
    return found


def main():
    p = Proc()
    base, size = module(p.pid, "CheatMenuMod.dll")
    print(f"CheatMenuMod.dll {base:X} size {size:X}")
    image = bytearray()
    for off in range(0, size, 0x1000):
        chunk = p.read(base + off, 0x1000)
        image += chunk if chunk else b"\0" * 0x1000
    hits = 0
    for off in range(0, len(image) - 0x800, 16):
        mid = struct.unpack_from("<I", image, off + 0x630)[0]
        if (mid >> 24) != 0x0B or (mid & 0x3FFFFF) < 18000:
            continue
        typ, f638 = struct.unpack_from("<II", image, off + 0x634)
        w644 = struct.unpack_from("<H", image, off + 0x644)[0]
        b6e0 = image[off + 0x6E0]
        rows = [struct.unpack_from("<4f", image, off + 0x650 + i * 16) for i in range(4)]
        if typ > 64 or not all(abs(v) < 20000 for v in rows[3][:3]) or rows[3][0] == 0:
            continue
        print(f"  block @{base + off:X} (+{off:X}): model {mid & 0x3FFFFF} type {typ} +638 {f638:#x} +644 {w644:#x} "
              f"+6E0 {b6e0:#x} pos ({rows[3][0]:.1f},{rows[3][1]:.1f},{rows[3][2]:.1f}) w {rows[3][3]:.2f}")
        hits += 1
        if hits > 20:
            break


if __name__ == "__main__":
    main()
