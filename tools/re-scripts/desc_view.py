"""Annotate a dumped vehicle creation descriptor: nonzero qwords, floats, matrices and model fields."""
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

path = sys.argv[1]
raw = open(path, "rb").read()
base = struct.unpack_from("<Q", raw, 0)[0]
d = raw[8:]
print(f"descriptor at {base:X}, {len(d):#x} bytes")
print(f"model +630 = {struct.unpack_from('<I', d, 0x630)[0]}  type +634 = {struct.unpack_from('<I', d, 0x634)[0]}  "
      f"+638 = {struct.unpack_from('<I', d, 0x638)[0]:#x}  +644 = {struct.unpack_from('<H', d, 0x644)[0]:#x}")
# rotation-matrix candidates: three consecutive unit rows (16-byte stride)
for off in range(0, len(d) - 0x40, 16):
    rows = [struct.unpack_from("<3f", d, off + i * 16) for i in range(3)]
    if all(0.98 < math.sqrt(sum(t * t for t in r)) < 1.02 for r in rows):
        x, y, z = struct.unpack_from("<3f", d, off + 0x30)
        sx, sy = struct.unpack_from("<2h", d, off + 0x3C)
        print(f"matrix @+{off:X}: rows {[tuple(round(t, 2) for t in r) for r in rows]} pos ({x:.2f},{y:.2f},{z:.2f}) "
              f"sector ({sx},{sy}) -> world ({x + sx * 32:.1f},{y + sy * 32:.1f})")
print("nonzero qwords:")
for off in range(0, len(d), 8):
    q = struct.unpack_from("<Q", d, off)[0]
    if q:
        f0, f1 = struct.unpack_from("<2f", d, off)
        ff = " ".join(f"{v:.3f}" if 1e-3 < abs(v) < 1e6 else "." for v in (f0, f1))
        print(f"  +{off:03X} {q:016X}  [{ff}]")
